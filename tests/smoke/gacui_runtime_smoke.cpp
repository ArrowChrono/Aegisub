#include "app_runtime.h"
#include "gacui_owned_io.h"
#include "gacui_window_capture.h"
#include "options.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/ui_services.h"
#include "ui_dispatch.h"
#include "ui_timer.h"

#include <libaegisub/log.h>
#include <libaegisub/path.h>
#include <libaegisub/scope_exit.h>

#include <GacUI.h>

#include <commdlg.h>
#include <commctrl.h>
#include <dlgs.h>
#include <UIAutomation.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

void Require(bool condition, std::string_view message) {
	if (!condition)
		throw std::runtime_error(std::string(message));
}

LRESULT DialogMessage(HWND target, UINT message, WPARAM wparam = 0, LPARAM lparam = 0) {
	DWORD_PTR result = 0;
	Require(SendMessageTimeoutW(target, message, wparam, lparam, SMTO_ABORTIFHUNG | SMTO_BLOCK, 500, &result) != 0,
		"A native file dialog control did not respond within its deadline");
	return static_cast<LRESULT>(result);
}

std::wstring NativeThreadDesktopName(DWORD thread) {
	std::array<wchar_t, 256> name{};
	DWORD needed = 0;
	if (!GetUserObjectInformationW(GetThreadDesktop(thread), UOI_NAME, name.data(), static_cast<DWORD>(sizeof(name)), &needed))
		return {};
	return name.data();
}

bool CheckNativeDialogDesktop(HWND dialog, HWND owner, std::ofstream& diagnostics) {
	auto const actual = NativeThreadDesktopName(GetWindowThreadProcessId(dialog, nullptr));
	auto const expected = NativeThreadDesktopName(GetWindowThreadProcessId(owner, nullptr));
	auto name = vl::wtou8(vl::WString(actual.c_str()));
	bool verified = !actual.empty() && actual == expected && actual == NativeThreadDesktopName(GetCurrentThreadId());
	diagnostics << "dialog-desktop\t" << dialog << '\t'
				<< std::string(reinterpret_cast<char const *>(name.Buffer()), static_cast<std::size_t>(name.Length()))
				<< "\towned-private-match\t" << verified << '\n'
				<< std::flush;
	return verified;
}

bool NativeFileDialogFolderMatches(HWND dialog, std::filesystem::path const& expected, std::ofstream& diagnostics) {
	std::array<wchar_t, 32768> folder{};
	auto result = DialogMessage(dialog, CDM_GETFOLDERPATH, folder.size(), reinterpret_cast<LPARAM>(folder.data()));
	diagnostics << "folder-api-result\t" << result << '\n';
	if (result > 0 && folder[0]) {
		std::error_code error;
		if (std::filesystem::equivalent(std::filesystem::path(folder.data()), expected, error) && !error) {
			diagnostics << "folder-evidence\tCDM_GETFOLDERPATH\tverified\n"
						<< std::flush;
			return true;
		}
	}
	std::vector<HWND> address_controls;
	EnumChildWindows(dialog, [](HWND child, LPARAM data) -> BOOL {
		std::array<wchar_t, 64> name{};
		GetClassNameW(child, name.data(), static_cast<int>(name.size()));
		if (std::wstring_view(name.data()) != L"Edit" && std::wstring_view(name.data()) != L"ComboBoxEx32" &&
			std::wstring_view(name.data()) != L"ToolbarWindow32")
			return TRUE;
		for (auto parent = GetParent(child); parent; parent = GetParent(parent)) {
			GetClassNameW(parent, name.data(), static_cast<int>(name.size()));
			if (std::wstring_view(name.data()) == L"Address Band Root") {
				reinterpret_cast<std::vector<HWND> *>(data)->push_back(child);
				break;
			}
		}
		return TRUE; }, reinterpret_cast<LPARAM>(&address_controls));
	auto const expected_text = std::filesystem::canonical(expected).native();
	bool verified = false;
	for (auto child : address_controls) {
		DWORD process = 0;
		GetWindowThreadProcessId(child, &process);
		Require(process == GetCurrentProcessId() && GetAncestor(child, GA_ROOT) == dialog && CheckNativeDialogDesktop(child, dialog, diagnostics),
				"Refusing to read a file dialog address control outside the owned private window");
		std::array<wchar_t, 32768> text{};
		DialogMessage(child, WM_GETTEXT, text.size(), reinterpret_cast<LPARAM>(text.data()));
		auto value = vl::wtou8(vl::WString(text.data()));
		diagnostics << "address-control-text\t" << child << "\tid\t" << GetDlgCtrlID(child) << '\t'
					<< std::string(reinterpret_cast<char const *>(value.Buffer()), static_cast<std::size_t>(value.Length())) << '\n';
		auto const length = std::wstring_view(text.data()).size();
		if (length >= expected_text.size()) {
			auto const offset = length - expected_text.size();
			if ((offset == 0 || text[offset - 1] == L' ' || text[offset - 1] == L':') &&
				_wcsicmp(text.data() + offset, expected_text.c_str()) == 0)
				verified = true;
		}
	}
	if (verified)
		diagnostics << "folder-evidence\tnative-address-control\tverified-exact-canonical-directory\n";
	diagnostics << std::flush;
	return verified;
}

HWND FindNativeFilenameEdit(HWND dialog, bool save) {
	struct Search {
		HWND dialog;
		bool save;
		HWND edit = nullptr;
	} search{.dialog = dialog, .save = save};
	auto container = save ? dialog : GetDlgItem(dialog, cmb13);
	if (!container)
		return nullptr;
	EnumChildWindows(container, [](HWND child, LPARAM data) -> BOOL {
		auto& search = *reinterpret_cast<Search *>(data);
		DWORD process = 0;
		GetWindowThreadProcessId(child, &process);
		if (process != GetCurrentProcessId() || GetAncestor(child, GA_ROOT) != search.dialog)
			return TRUE;
		auto has_class = [](HWND window, std::wstring_view expected) {
			std::array<wchar_t, 64> name{};
			GetClassNameW(window, name.data(), static_cast<int>(name.size()));
			return std::wstring_view(name.data()) == expected;
		};
		if (!has_class(child, L"Edit"))
			return TRUE;
		if (search.save) {
			auto combo = GetParent(child);
			auto sink = GetParent(combo);
			auto direct_ui = GetParent(sink);
			auto view = GetParent(direct_ui);
			if (GetDlgCtrlID(child) != 1001 || GetDlgCtrlID(combo) != 0 || GetDlgCtrlID(sink) != 0 ||
				!has_class(combo, L"ComboBox") || !has_class(sink, L"FloatNotifySink") ||
				!has_class(direct_ui, L"DirectUIHWND") || !has_class(view, L"DUIViewWndClassName") || GetParent(view) != search.dialog)
				return TRUE;
		}
		search.edit = child;
		return FALSE; }, reinterpret_cast<LPARAM>(&search));
	return search.edit;
}

HWND FindOwnedFileDialog(HWND owner, bool require_filename_control = true, bool save = false) {
	struct Search {
		HWND owner;
		HWND dialog = nullptr;
		bool require_filename_control;
		bool save;
	} search{.owner = owner, .require_filename_control = require_filename_control, .save = save};
	EnumDesktopWindows(GetThreadDesktop(GetCurrentThreadId()), [](HWND candidate, LPARAM data) -> BOOL {
		auto& search = *reinterpret_cast<Search *>(data);
		DWORD process = 0;
		GetWindowThreadProcessId(candidate, &process);
		std::array<wchar_t, 32> name{};
		GetClassNameW(candidate, name.data(), static_cast<int>(name.size()));
		if (process == GetCurrentProcessId() && GetWindow(candidate, GW_OWNER) == search.owner &&
			std::wstring_view(name.data()) == L"#32770" && IsWindowVisible(candidate) &&
			GetDlgItem(candidate, IDOK) && GetDlgItem(candidate, IDCANCEL) &&
			(!search.require_filename_control || FindNativeFilenameEdit(candidate, search.save))) {
			search.dialog = candidate;
			return FALSE;
		}
		return TRUE; }, reinterpret_cast<LPARAM>(&search));
	return search.dialog;
}

void CaptureNativeFileDialog(HWND dialog, std::filesystem::path const& path);

void RecordNativeDialogWindows(std::ofstream& output, HWND owner) {
	std::array<wchar_t, 256> desktop{};
	DWORD needed = 0;
	auto current = GetThreadDesktop(GetCurrentThreadId());
	GetUserObjectInformationW(current, UOI_NAME, desktop.data(), static_cast<DWORD>(sizeof(desktop)), &needed);
	auto desktop_name = vl::wtou8(vl::WString(desktop.data()));
	output << "desktop\t" << std::string(reinterpret_cast<char const *>(desktop_name.Buffer()), static_cast<std::size_t>(desktop_name.Length()))
		   << "\thelper-thread\t" << GetCurrentThreadId() << "\towner-thread\t" << GetWindowThreadProcessId(owner, nullptr) << '\n';
	EnumDesktopWindows(current, [](HWND candidate, LPARAM data) -> BOOL {
		DWORD process = 0;
		auto thread = GetWindowThreadProcessId(candidate, &process);
		if (process != GetCurrentProcessId())
			return TRUE;
		auto& output = *reinterpret_cast<std::ofstream *>(data);
		std::array<wchar_t, 128> name{};
		GetClassNameW(candidate, name.data(), static_cast<int>(name.size()));
		auto class_name = vl::wtou8(vl::WString(name.data()));
		auto desktop_name = vl::wtou8(vl::WString(NativeThreadDesktopName(thread).c_str()));
		if (std::wstring_view(name.data()) == L"#32770" && IsWindowVisible(candidate)) {
			try { CaptureNativeFileDialog(candidate, "native-modal-" + std::to_string(reinterpret_cast<std::uintptr_t>(candidate)) + ".bmp"); }
			catch (std::exception const& error) { output << "capture-error\t" << error.what() << '\n'; }
		}
		output << "window\t" << candidate << "\towner\t" << GetWindow(candidate, GW_OWNER) << "\tthread\t" << thread
			   << "\tdesktop\t" << std::string(reinterpret_cast<char const *>(desktop_name.Buffer()), static_cast<std::size_t>(desktop_name.Length()))
			   << "\tclass\t" << std::string(reinterpret_cast<char const *>(class_name.Buffer()), static_cast<std::size_t>(class_name.Length()))
			   << "\tvisible\t" << IsWindowVisible(candidate) << "\tenabled\t" << IsWindowEnabled(candidate) << '\n';
		EnumChildWindows(candidate, [](HWND child, LPARAM child_data) -> BOOL {
			auto& output = *reinterpret_cast<std::ofstream *>(child_data);
			std::array<wchar_t, 128> name{};
			GetClassNameW(child, name.data(), static_cast<int>(name.size()));
			auto class_name = vl::wtou8(vl::WString(name.data()));
			output << "control\t" << child << "\tparent\t" << GetParent(child) << "\tid\t" << GetDlgCtrlID(child)
				   << "\tclass\t" << std::string(reinterpret_cast<char const *>(class_name.Buffer()), static_cast<std::size_t>(class_name.Length())) << '\n';
			return TRUE;
		}, data);
		return TRUE; }, reinterpret_cast<LPARAM>(&output));
	output << std::flush;
}

bool TryCaptureNativeFileDialog(HWND dialog, std::filesystem::path const& path) {
	aegisub::gacui::smoke::RequireIsolatedKeyDesktop();
	DWORD process = 0;
	GetWindowThreadProcessId(dialog, &process);
	Require(process == GetCurrentProcessId() && GetAncestor(dialog, GA_ROOT) == dialog,
			"Refusing to capture a native dialog outside the owned process root window");
	Require(NativeThreadDesktopName(GetWindowThreadProcessId(dialog, nullptr)) == NativeThreadDesktopName(GetCurrentThreadId()),
			"Refusing to capture a native dialog outside the helper's private desktop");
	RECT bounds{};
	Require(GetClientRect(dialog, &bounds) != 0, "Could not measure the native file dialog client");
	auto width = bounds.right - bounds.left;
	auto height = bounds.bottom - bounds.top;
	Require(width > 0 && height > 0, "The native file dialog has no visible bounds");
	auto source = GetDC(dialog);
	Require(source != nullptr, "Could not read the native file dialog surface");
	auto release = agi::make_scope_exit([&] { ReleaseDC(dialog, source); });
	auto target = CreateCompatibleDC(source);
	Require(target != nullptr, "Could not create the native file dialog capture context");
	auto delete_target = agi::make_scope_exit([&] { DeleteDC(target); });
	BITMAPINFO info{};
	info.bmiHeader = {.biSize = sizeof(BITMAPINFOHEADER), .biWidth = width, .biHeight = -height, .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB};
	void *pixels = nullptr;
	auto bitmap = CreateDIBSection(source, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
	Require(bitmap && pixels, "Could not allocate the native file dialog capture");
	auto delete_bitmap = agi::make_scope_exit([&] { DeleteObject(bitmap); });
	auto previous = SelectObject(target, bitmap);
	auto restore = agi::make_scope_exit([&] { SelectObject(target, previous); });
	Require(PrintWindow(dialog, target, PW_CLIENTONLY | PW_RENDERFULLCONTENT) != 0,
			"PrintWindow could not capture the owned native file dialog client");
	GdiFlush();
	auto const *colors = static_cast<std::uint32_t const *>(pixels);
	if (!std::any_of(colors, colors + static_cast<std::size_t>(width) * height, [](auto color) { return (color & 0x00ffffff) != 0; }))
		return false;
	auto size = static_cast<DWORD>(width * height * 4);
	BITMAPFILEHEADER header{.bfType = 0x4d42, .bfSize = static_cast<DWORD>(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)) + size, .bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)};
	std::ofstream output(path, std::ios::binary);
	output.write(reinterpret_cast<char const *>(&header), sizeof(header));
	output.write(reinterpret_cast<char const *>(&info.bmiHeader), sizeof(info.bmiHeader));
	output.write(static_cast<char const *>(pixels), size);
	Require(static_cast<bool>(output), "Could not write the native file dialog capture");
	return true;
}

void CaptureNativeFileDialog(HWND dialog, std::filesystem::path const& path) {
	Require(TryCaptureNativeFileDialog(dialog, path), "PrintWindow returned a black native dialog capture before its content was ready");
}

std::string EscapeDiagnosticText(std::wstring const& value) {
	auto converted = vl::wtou8(vl::WString(value.c_str()));
	std::string result;
	for (auto character : std::string_view(reinterpret_cast<char const *>(converted.Buffer()), static_cast<std::size_t>(converted.Length()))) {
		switch (character) {
			case '\\': result += "\\\\"; break;
			case '\t': result += "\\t"; break;
			case '\r': result += "\\r"; break;
			case '\n': result += "\\n"; break;
			default: result += character; break;
		}
	}
	return result;
}

struct NativeOverwriteButtons {
	HWND yes = nullptr;
	HWND no = nullptr;
};

HWND FindOwnedOverwritePrompt(HWND save_dialog) {
	struct Search {
		HWND dialog;
		HWND prompt = nullptr;
	} search{.dialog = save_dialog};
	EnumDesktopWindows(GetThreadDesktop(GetCurrentThreadId()), [](HWND candidate, LPARAM data) -> BOOL {
		auto& search = *reinterpret_cast<Search *>(data);
		DWORD process = 0;
		GetWindowThreadProcessId(candidate, &process);
		std::array<wchar_t, 32> name{};
		GetClassNameW(candidate, name.data(), static_cast<int>(name.size()));
		if (process == GetCurrentProcessId() && GetWindow(candidate, GW_OWNER) == search.dialog &&
			std::wstring_view(name.data()) == L"#32770" && IsWindowVisible(candidate)) {
			search.prompt = candidate;
			return FALSE;
		}
		return TRUE; }, reinterpret_cast<LPARAM>(&search));
	return search.prompt;
}

std::string ReadNativeFixtureBytes(std::filesystem::path const& path) {
	std::ifstream input(path, std::ios::binary);
	Require(static_cast<bool>(input), "Could not read the native overwrite fixture");
	return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void VerifyNativeOverwriteButton(HWND button, HWND prompt, HWND owner, std::ofstream& diagnostics) {
	DWORD process = 0;
	GetWindowThreadProcessId(button, &process);
	std::array<wchar_t, 64> name{};
	GetClassNameW(button, name.data(), static_cast<int>(name.size()));
	Require(process == GetCurrentProcessId() && GetAncestor(button, GA_ROOT) == prompt && GetDlgCtrlID(button) == 0 &&
				std::wstring_view(name.data()) == L"Button" && IsWindowEnabled(button) && IsWindowVisible(button) && CheckNativeDialogDesktop(button, owner, diagnostics),
			"The semantic native overwrite button is not an enabled owned private control");
	auto sink = GetParent(button);
	GetClassNameW(sink, name.data(), static_cast<int>(name.size()));
	Require(std::wstring_view(name.data()) == L"CtrlNotifySink", "The native overwrite button lost its observed sink ancestry");
	auto direct_ui = GetParent(sink);
	GetClassNameW(direct_ui, name.data(), static_cast<int>(name.size()));
	Require(std::wstring_view(name.data()) == L"DirectUIHWND" && GetParent(direct_ui) == prompt, "The native overwrite button lost its observed prompt ancestry");
}

NativeOverwriteButtons ObserveNativePromptAutomation(HWND prompt, HWND save_dialog, HWND owner, std::wstring_view filename,
													 std::ofstream& diagnostics, std::chrono::steady_clock::time_point deadline) {
	using Microsoft::WRL::ComPtr;
	Require(CheckNativeDialogDesktop(prompt, owner, diagnostics), "Refusing UI Automation outside the owned private prompt");
	DWORD prompt_process = 0;
	GetWindowThreadProcessId(prompt, &prompt_process);
	Require(prompt_process == GetCurrentProcessId() && GetWindow(prompt, GW_OWNER) == save_dialog,
			"Refusing UI Automation outside the directly owned Save confirmation");
	auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	Require(SUCCEEDED(initialized), "Could not initialize COM for bounded native prompt observation");
	auto uninitialize = agi::make_scope_exit([] { CoUninitialize(); });
	ComPtr<IUIAutomation2> automation;
	Require(SUCCEEDED(CoCreateInstance(__uuidof(CUIAutomation8), nullptr, CLSCTX_INPROC_SERVER, __uuidof(IUIAutomation2), reinterpret_cast<void **>(automation.GetAddressOf()))),
			"UI Automation 2 is unavailable for native prompt observation");
	Require(SUCCEEDED(automation->put_ConnectionTimeout(500)) && SUCCEEDED(automation->put_TransactionTimeout(500)),
			"Could not bound native prompt UI Automation requests");
	ComPtr<IUIAutomationCacheRequest> cache;
	Require(SUCCEEDED(automation->CreateCacheRequest(&cache)) && SUCCEEDED(cache->put_TreeScope(TreeScope_Subtree)), "Could not create the native prompt metadata cache");
	for (auto property : {UIA_NamePropertyId, UIA_AutomationIdPropertyId, UIA_ClassNamePropertyId, UIA_ControlTypePropertyId, UIA_ProcessIdPropertyId,
						  UIA_NativeWindowHandlePropertyId, UIA_IsEnabledPropertyId, UIA_IsOffscreenPropertyId})
		Require(SUCCEEDED(cache->AddProperty(property)), "Could not request native prompt metadata");
	while (std::chrono::steady_clock::now() < deadline) {
		ComPtr<IUIAutomationElement> root;
		Require(SUCCEEDED(automation->ElementFromHandleBuildCache(prompt, cache.Get(), &root)), "Could not read the owned native prompt UI Automation tree");
		std::vector<ComPtr<IUIAutomationElement>> pending{root};
		int visited = 0;
		NativeOverwriteButtons buttons;
		bool body_ready = false;
		while (!pending.empty()) {
			Require(++visited <= 128 && std::chrono::steady_clock::now() < deadline, "Native prompt metadata exceeded its bounded tree or total deadline");
			auto element = std::move(pending.back());
			pending.pop_back();
			int process = 0;
			CONTROLTYPEID type = 0;
			UIA_HWND window = nullptr;
			BOOL enabled = FALSE;
			BOOL offscreen = TRUE;
			Require(SUCCEEDED(element->get_CachedProcessId(&process)) && std::cmp_equal(process, GetCurrentProcessId()), "Native prompt metadata belongs to a different process");
			Require(SUCCEEDED(element->get_CachedControlType(&type)) && SUCCEEDED(element->get_CachedNativeWindowHandle(&window)) &&
						SUCCEEDED(element->get_CachedIsEnabled(&enabled)) && SUCCEEDED(element->get_CachedIsOffscreen(&offscreen)),
					"Could not read cached native prompt state");
			auto read = [&](auto getter) {
				BSTR value = nullptr;
				Require(SUCCEEDED((element.Get()->*getter)(&value)), "Could not read cached native prompt text");
				auto release = agi::make_scope_exit([&] { SysFreeString(value); });
				return std::wstring(value ? value : L"");
			};
			auto const name = read(&IUIAutomationElement::get_CachedName);
			auto const id = read(&IUIAutomationElement::get_CachedAutomationId);
			auto const class_name = read(&IUIAutomationElement::get_CachedClassName);
			diagnostics << "overwrite-uia\ttype\t" << type << "\thwnd\t" << window << "\tautomation-id\t" << EscapeDiagnosticText(id)
						<< "\tclass\t" << EscapeDiagnosticText(class_name) << "\tenabled\t" << enabled << "\toffscreen\t" << offscreen << "\tname\t" << EscapeDiagnosticText(name) << '\n'
						<< std::flush;
			if (type == UIA_ButtonControlTypeId && class_name == L"CCPushButton" && enabled && !offscreen &&
				(id == L"CommandButton_6" || id == L"CommandButton_7")) {
				auto& selected = id == L"CommandButton_6" ? buttons.yes : buttons.no;
				Require(!selected && window, "The native overwrite prompt has ambiguous semantic button metadata");
				selected = static_cast<HWND>(window);
				VerifyNativeOverwriteButton(selected, prompt, owner, diagnostics);
			}
			if (type == UIA_TextControlTypeId && !offscreen && name.find(filename) != std::wstring::npos)
				body_ready = true;
			ComPtr<IUIAutomationElementArray> children;
			Require(SUCCEEDED(element->GetCachedChildren(&children)), "Could not read cached native prompt descendants");
			if (children) {
				int length = 0;
				Require(SUCCEEDED(children->get_Length(&length)) && length <= 128, "Native prompt child metadata exceeded its bound");
				for (int index = length - 1; index >= 0; --index) {
					ComPtr<IUIAutomationElement> child;
					Require(SUCCEEDED(children->GetElement(index, &child)), "Could not read a cached native prompt child");
					pending.push_back(std::move(child));
				}
			}
		}
		if (body_ready && buttons.yes && buttons.no) {
			diagnostics << "overwrite-uia-ready\tactual-filename-body-and-enabled-visible-buttons\n"
						<< std::flush;
			return buttons;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
	}
	throw std::runtime_error("Native overwrite prompt body and buttons were not ready within the total helper deadline");
}

class RuntimeSmoke {

	std::ofstream report{"runtime-result.txt"};
	std::filesystem::path profile = std::filesystem::current_path() / "profile";
	std::thread::id main_thread = std::this_thread::get_id();
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	aegisub::gacui::MainQueue queue{[this](std::exception_ptr const& error) { OnException(error); }};
	std::shared_ptr<UiTimerHost> timer_host = aegisub::gacui::CreateUiTimerHost(
		[this](std::exception_ptr const& error) { OnException(error); });
	AppRuntime runtime;
	agi::ui::UiActivationScope activation;
	agi::ui::Lifetime test_lifetime = agi::ui::MakeLifetime();
	std::unique_ptr<UiTimer> stopped_timer;
	std::unique_ptr<UiTimer> restarted_timer;
	std::unique_ptr<UiTimer> destroyed_timer;
	std::unique_ptr<UiTimer> once_timer;
	std::unique_ptr<UiTimer> repeating_timer;
	std::unique_ptr<UiTimer> throwing_timer;
	std::vector<int> queue_order;
	std::vector<std::string> exceptions;
	int stopped_calls = 0;
	int restarted_calls = 0;
	int destroyed_calls = 0;
	int once_calls = 0;
	int repeating_calls = 0;
	int rejected_successors = 0;
	bool worker_was_main = true;
	bool restart_boundary_reached = false;
	bool finishing = false;
	bool completed = false;
	bool cleaning_up = false;
	std::string failure;

	void Pass(char const *name) {
		report << "PASS " << name << '\n'
			   << std::flush;
	}

	void VerifyMainThread() const {
		Require(std::this_thread::get_id() == main_thread, "A host callback ran off the GUI thread");
		Require(agi::dispatch::IsMainThread(), "The installed dispatcher did not recognize the GUI thread");
	}

	[[nodiscard]] AppRuntimeInitOptions Options() const {
		AppRuntimeInitOptions options;
		options.shell_mode = RuntimeShellMode::Gui;
		options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
		options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
		options.path_overrides.allow_portable_config = false;
		options.main_queue_hooks = queue.Hooks();
		options.ui_timer_host = timer_host;
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		return options;
	}

	void VerifyReset() const {
		Require(!runtime.IsInitialized(), "Runtime remained initialized after cleanup");
		Require(GetRuntimeShellMode() == RuntimeShellMode::Unknown, "Runtime shell mode was not reset");
		Require(!config::opt && !config::mru, "Configuration objects survived runtime cleanup");
		Require(!config::global_scripts && !config::automation_debug_service, "Application services survived cleanup");
		Require(!GetUiTimerHost(), "The timer host remained globally installed");
		Require(!agi::log::log, "The process logger survived runtime cleanup");
		Require(!agi::dispatch::IsMainThread(), "The dispatcher retained its GUI-thread hook");
	}

	void InitializeRuntime() {
		std::filesystem::create_directories(profile / "user");
		std::filesystem::create_directories(profile / "local");
		{
			std::ofstream config_file(profile / "user" / "config.json");
			config_file << R"({"App":{"First Start":false,"Language":"en_US"},"Audio":{"Volume":37}})";
			Require(static_cast<bool>(config_file), "Could not seed the isolated configuration");
		}

		std::string error;
		for (bool request_commands : {true, false}) {
			auto missing_hook_options = Options();
			missing_hook_options.initialize_commands = request_commands;
			missing_hook_options.register_automation_script_factory = !request_commands;
			Require(!runtime.Initialize(std::move(missing_hook_options), error), "A requested capability was silently disabled instead of rejecting missing hooks");
			auto const expected = request_commands
									  ? "AppRuntime requested commands without initialization and cleanup host hooks."
									  : "AppRuntime requested an automation script factory without a host hook.";
			Require(error == expected, "Missing host capability failed for an unexpected reason: " + error);
			VerifyReset();
		}
		Pass("RuntimeRejectsRequestedCapabilitiesWithoutHostHooks");

		auto failing_options = Options();
		failing_options.install_png_handler = true;
		bool reached_late_hook = false;
		failing_options.optional_facility_host.install_png_image_handler = [&] {
			Require(config::opt && config::mru && agi::log::log, "Failure injection ran before configuration and logging existed");
			Require(GetUiTimerHost() == timer_host, "Failure injection ran before the timer host was installed");
			reached_late_hook = true;
			throw std::runtime_error("intentional late initialization failure");
		};
		Require(!runtime.Initialize(std::move(failing_options), error), "The injected startup failure was ignored");
		Require(reached_late_hook && error == "intentional late initialization failure", "Startup failed for an unexpected reason: " + error);
		VerifyReset();

		error.clear();
		auto initialized = runtime.Initialize(Options(), error);
		Require(initialized, "The same runtime could not initialize after rollback: " + error);
		Require(runtime.IsInitialized() && IsGuiRuntimeShell(), "The real GUI runtime did not initialize");
		Require(config::opt && config::mru && agi::log::log, "Real runtime services were not created");
		Require(GetUiTimerHost() == timer_host, "The real runtime did not install the GacUI timer host");
		Pass("RuntimeFailureRollsBackAndReinitializes");

		Require(config::path->Decode("?user") == profile / "user", "The runtime used a different user profile");
		Require(config::path->Decode("?local") == profile / "local", "The runtime used a different local profile");
		Require(OPT_GET("Audio/Volume")->GetInt() == 37, "The runtime did not read the isolated sentinel configuration");
		Pass("RuntimeUsesIsolatedProfile");

		auto *original_options = config::opt;
		auto duplicate_options = Options();
		duplicate_options.shell_mode = RuntimeShellMode::Headless;
		Require(!runtime.Initialize(std::move(duplicate_options), error), "Duplicate initialization was accepted");
		Require(error == "AppRuntime is already initialized", "Duplicate initialization failed for an unexpected reason");
		Require(runtime.IsInitialized() && IsGuiRuntimeShell() && config::opt == original_options,
				"Duplicate initialization changed the active runtime");
		runtime.Shutdown();
		VerifyReset();
		Require(runtime.Initialize(Options(), error), "A successfully shut-down runtime could not restart");
		Require(OPT_GET("Audio/Volume")->GetInt() == 37, "Restart did not retain the isolated configuration");
		Pass("RuntimeRejectsDuplicateInitializationAndRestartsAfterShutdown");
	}

	void OnException(std::exception_ptr const& error) {
		if (cleaning_up)
			return;
		try {
			std::rethrow_exception(error);
		}
		catch (std::exception const& exception) {
			std::string message = exception.what();
			if (finishing && message == "GacUI main queue is closed") {
				++rejected_successors;
				return;
			}
			if (message == "queue failure" || message == "timer failure") {
				exceptions.push_back(std::move(message));
				queue.Hooks().invoke_main([this] { TryFinish(); });
				return;
			}
			failure = std::move(message);
		}
		catch (...) {
			failure = "An unexpected non-standard callback exception reached the host";
		}
		window->Close();
	}

	void QueueCallbacks() {
		auto hooks = queue.Hooks();
		std::thread worker([&, hooks] {
			worker_was_main = hooks.is_main_thread();
			hooks.invoke_main([this] {
				VerifyMainThread();
				queue_order.push_back(1);
			});
			hooks.invoke_main([] { throw std::runtime_error("queue failure"); });
			hooks.invoke_main([this] {
				VerifyMainThread();
				queue_order.push_back(2);
			});
		});
		worker.join();
	}

	void CheckOwnedWindowTaskFlushDeadlines() {
		using namespace vl::presentation;
		using Clock = std::chrono::steady_clock;
		namespace smoke = aegisub::gacui::smoke;
		VerifyMainThread();
		auto *native = window->GetNativeWindow();
		auto *service = dynamic_cast<SharedAsyncService *>(windows::GetWindowsNativeController()->AsyncService());
		Require(native && service, "Owned-window flush test requires a native window and its async service");

		auto calls = std::make_shared<int>(0);
		auto queue_task = [&] {
			service->InvokeInMainThread(native, [calls] { ++*calls; });
		};
		queue_task();
		smoke::FlushOwnedWindowTasks(*window);
		Require(*calls == 1, "The successful flush returned before its queued work ran");

		auto expect_expired_flush_failure = [&](std::string_view message) {
			try {
				smoke::FlushOwnedWindowTasks(*window, smoke::RequireIsolatedKeyDesktop, Clock::now());
			}
			catch (std::runtime_error const& error) {
				Require(error.what() == message, error.what());
				return;
			}
			throw std::runtime_error("The expired flush reported success");
		};
		queue_task();
		expect_expired_flush_failure("Owned window task flush exceeded its deadline");
		Require(*calls == 2, "The expired flush reported failure before retiring its queued work");

		service->InvokeInMainThread(native, [] { throw std::runtime_error("queued task failure"); });
		queue_task();
		expect_expired_flush_failure("queued task failure");
		Require(*calls == 3, "The failing callback prevented the flush from retiring later queued work");
		Pass("OwnedWindowTaskFlushReportsDeadlineAndQueueFailuresAfterDraining");
	}

	void CheckTooltipRefit() {
		using namespace vl::presentation;
		using namespace vl::presentation::controls;
		struct TestTooltip : GuiTooltip {
			using GuiTooltip::GuiTooltip;
			using GuiTooltip::GlobalTimer;
		};
		GuiLabel long_label(theme::ThemeName::Label);
		GuiLabel short_label(theme::ThemeName::Label);
		long_label.SetText(L"WWWWWWWWWWWWWWWWWWWWWWWW");
		long_label.GetBoundsComposition()->SetPreferredMinSize(Size(0, 53));
		short_label.SetText(L"i");
		short_label.GetBoundsComposition()->SetPreferredMinSize(Size(0, 27));
		TestTooltip popup(theme::ThemeName::Tooltip);
		popup.SetPreferredContentWidth(35);
		popup.SetTemporaryContentControl(&long_label);
		popup.ShowPopup(NativePoint{});
		auto *native = popup.GetNativeWindow();
		HWND hwnd = windows::GetWindowsForm(native)->GetWindowHandle();
		Require(popup.GetOpening(), "Tooltip refit requires a visible native popup");
		std::ofstream measurements("tooltip-refit.tsv");
		measurements << "dpi\tmin_width\tmin_height\tclient_px_width\tclient_px_height\n";
		for (int dpi : {120, 144, 168}) {
			RECT bounds{};
			Require(GetWindowRect(hwnd, &bounds) != FALSE, "Could not read the tooltip bounds for the DPI change");
			SendMessageW(hwnd, WM_DPICHANGED, MAKELONG(dpi, dpi), reinterpret_cast<LPARAM>(&bounds));
			Require(native->Convert(Size(96, 96)) == NativeSize(dpi, dpi), "Tooltip did not adopt the requested DPI");
			auto fit = [&](GuiLabel& label) {
				popup.SetTemporaryContentControl(&label);
				popup.ForceCalculateSizeImmediately();
				popup.GlobalTimer();
				auto minimum = popup.GetBoundsComposition()->GetCachedMinSize();
				RECT client{};
				Require(GetClientRect(hwnd, &client) != FALSE, "Could not measure the native tooltip client");
				Size pixels(client.right - client.left, client.bottom - client.top);
				measurements << dpi << '\t' << minimum.x << '\t' << minimum.y << '\t' << pixels.x << '\t' << pixels.y << '\n';
				auto fits = [dpi](vl::vint device, vl::vint logical) {
					return (device - 1) * 96 < logical * dpi && logical * dpi <= device * 96;
				};
				Require(minimum.x >= popup.GetPreferredContentWidth() && minimum.y >= label.GetBoundsComposition()->GetPreferredMinSize().y,
						"Tooltip minimum lost its preferred width or the label's minimum height");
				Require(fits(pixels.x, minimum.x) && fits(pixels.y, minimum.y), "Native tooltip client did not fit its complete logical minimum");
				return pixels;
			};
			auto long_size = fit(long_label);
			auto short_size = fit(short_label);
			Require(short_size.x < long_size.x && short_size.y < long_size.y, "Replacing tooltip content did not shrink both axes");
			Require(fit(long_label) == long_size && fit(short_label) == short_size, "Repeated tooltip replacement drifted at fractional DPI");
		}
		measurements.close();
		Require(static_cast<bool>(measurements), "Could not write the tooltip measurements");
		Pass("NativeTooltipRefitsReplacedContentAtFractionalDpi");
	}

	void CheckNativeAsyncNestedDrains() {
		using vl::presentation::INativeDelay;
		using vl::presentation::SharedAsyncService;
		VerifyMainThread();
		{
			SharedAsyncService service;
			std::vector<int> order;
			int ordinary_calls = 0;
			int delayed_calls = 0;
			auto delayed = service.DelayExecuteInMainThread([&] {
				Require(++delayed_calls == 1, "A due timer was claimed more than once by nested drains");
				order.push_back(2);
			},
															0);
			service.InvokeInMainThread(nullptr, [&] {
				Require(++ordinary_calls == 1, "The ordinary callback reentered itself during a nested drain");
				order.push_back(1);
				Require(delayed->GetStatus() == INativeDelay::Pending, "Snapshotting a due timer prematurely claimed it before an ordinary callback");
				service.ExecuteAsyncTasks();
				Require(delayed_calls == 1, "An ordinary callback's nested drain could not execute an already-due timer");
				Require(delayed->GetStatus() == INativeDelay::Executed, "The nested drain left its completed timer pending or executing");
				order.push_back(3);
			});
			service.ExecuteAsyncTasks();
			Require(order == std::vector<int>({1, 2, 3}), "An already-due timer was postponed until after its nested ordinary caller returned");
			service.ExecuteAsyncTasks();
			Require(ordinary_calls == 1 && delayed_calls == 1 && order == std::vector<int>({1, 2, 3}),
					"An outer or later drain repeated work already completed by the nested drain");
		}
		{
			SharedAsyncService service;
			std::vector<int> order;
			int first_calls = 0;
			int second_calls = 0;
			auto first = service.DelayExecuteInMainThread([&] {
				Require(++first_calls == 1, "The first due timer ran more than once");
				order.push_back(2);
			},
														  0);
			vl::Ptr<INativeDelay> second;
			second = service.DelayExecuteInMainThread([&] {
				Require(++second_calls == 1, "A delayed callback's nested drain reentered the currently executing timer");
				order.push_back(1);
				Require(second->GetStatus() == INativeDelay::Executing, "A running delayed callback was not marked executing");
				Require(first->GetStatus() == INativeDelay::Pending, "Another due timer was removed before the current delayed callback could drain it");
				service.ExecuteAsyncTasks();
				Require(first_calls == 1 && first->GetStatus() == INativeDelay::Executed,
						"A delayed callback's nested drain could not claim another already-due timer");
				order.push_back(3);
			},
													  0);
			service.ExecuteAsyncTasks();
			Require(order == std::vector<int>({1, 2, 3}), "Due timers lost their reverse-registration order or nested execution order");
			Require(first->GetStatus() == INativeDelay::Executed && second->GetStatus() == INativeDelay::Executed,
					"Nested delayed callbacks did not both reach the executed state");
			service.ExecuteAsyncTasks();
			Require(first_calls == 1 && second_calls == 1 && order == std::vector<int>({1, 2, 3}),
					"A previously claimed due timer survived into a later drain");
		}
		Pass("NativeAsyncNestedDrainsExecuteDueTimersExactlyOnce");
	}

	void CheckNativeAsyncPendingDelays() {
		using vl::presentation::INativeDelay;
		using vl::presentation::SharedAsyncService;
		{
			SharedAsyncService service;
			int ordinary_calls = 0;
			int cancelled_calls = 0;
			int postponed_calls = 0;
			auto cancelled = service.DelayExecuteInMainThread([&] { ++cancelled_calls; }, 0);
			auto postponed = service.DelayExecuteInMainThread([&] { ++postponed_calls; }, 0);
			service.InvokeInMainThread(nullptr, [&] {
				++ordinary_calls;
				Require(cancelled->Cancel(), "An ordinary callback could not cancel a due timer before its actual claim");
				Require(postponed->Delay(60000), "An ordinary callback could not postpone a due timer before its actual claim");
			});
			service.ExecuteAsyncTasks();
			Require(ordinary_calls == 1 && cancelled_calls == 0 && postponed_calls == 0,
					"A cancelled or postponed timer still ran from the outer due snapshot");
			Require(cancelled->GetStatus() == INativeDelay::Canceled && postponed->GetStatus() == INativeDelay::Pending,
					"Cancellation or postponement did not preserve the correct timer status");
			service.ExecuteAsyncTasks();
			Require(cancelled_calls == 0 && postponed_calls == 0, "A later immediate drain ignored the new future deadline");
			Require(postponed->Cancel(), "The postponed pending timer could not be cancelled for cleanup");
			Require(postponed->GetStatus() == INativeDelay::Canceled, "The postponed timer remained pending after cancellation");
			service.ExecuteAsyncTasks();
			Require(cancelled_calls == 0 && postponed_calls == 0, "A cancelled timer was delivered during final cleanup");
		}
		// Cover successors posted from both ordinary and delayed callbacks. A
		// newly due timer belongs to the next entry snapshot unless the callback
		// explicitly enters a nested drain; no wall-clock waiting is required.
		for (bool ordinary_parent : {false, true}) {
			for (bool nested : {false, true}) {
				SharedAsyncService service;
				std::vector<int> order;
				int parent_calls = 0;
				int child_calls = 0;
				vl::Ptr<INativeDelay> child;
				auto create_child = [&] {
					Require(++parent_calls == 1, "A timer-producing callback reentered or repeated");
					order.push_back(1);
					child = service.DelayExecuteInMainThread([&] {
						Require(++child_calls == 1, "A newly-created due timer ran more than once");
						order.push_back(2);
					},
															 0);
					if (nested)
						service.ExecuteAsyncTasks();
					Require(child_calls == (nested ? 1 : 0), "A new due timer did not follow explicit nested-drain semantics");
					order.push_back(3);
				};
				vl::Ptr<INativeDelay> parent;
				if (ordinary_parent)
					service.InvokeInMainThread(nullptr, create_child);
				else
					parent = service.DelayExecuteInMainThread(create_child, 0);
				service.ExecuteAsyncTasks();
				Require(parent_calls == 1, "The timer-producing callback did not execute");
				Require(child_calls == (nested ? 1 : 0), "The outer drain chased a newly-created timer beyond its entry snapshot");
				Require(order == (nested ? std::vector<int>({1, 2, 3}) : std::vector<int>({1, 3})),
						"The new timer executed on the wrong side of its parent's return");
				Require(child->GetStatus() == (nested ? INativeDelay::Executed : INativeDelay::Pending),
						"The newly-created timer has an incorrect state after the outer drain");
				service.ExecuteAsyncTasks();
				Require(parent_calls == 1 && child_calls == 1 && child->GetStatus() == INativeDelay::Executed,
						"The next drain failed to execute the pending child exactly once");
				Require(order == (nested ? std::vector<int>({1, 2, 3}) : std::vector<int>({1, 3, 2})),
						"The next drain lost or repeated a new timer callback");
				service.ExecuteAsyncTasks();
				Require(parent_calls == 1 && child_calls == 1, "Completed successor work remained queued after two drains");
			}
		}
		Pass("NativeAsyncPendingDelaysRespectCancellationRescheduleAndEntrySnapshot");
	}

	void ScheduleTimers() {
		stopped_timer = timer_host->CreateTimer([this] { ++stopped_calls; });
		restarted_timer = timer_host->CreateTimer([this] {
			VerifyMainThread();
			Require(restart_boundary_reached, "The expired timer callback ran before the replacement generation reached a new event-loop turn");
			++restarted_calls;
			Require(!restarted_timer->IsRunning(), "A completed one-shot timer was still running");
			TryFinish();
		});
		destroyed_timer = timer_host->CreateTimer([this] { ++destroyed_calls; });
		stopped_timer->StartOnce(0);
		restarted_timer->StartOnce(0);
		destroyed_timer->StartOnce(0);

		// These zero-delay callbacks are already due when the main job cancels
		// them. Native pending-state checks and the host's generation/lifetime
		// guards must both prevent delivery of the old callbacks.
		queue.Hooks().invoke_main([this] {
			stopped_timer->Stop();
			Require(!stopped_timer->IsRunning(), "Stop did not disarm the timer");
			restarted_timer->StartOnce(25);
			Require(restarted_timer->IsRunning(), "Restart did not arm the replacement timer");
			destroyed_timer.reset();
			queue.Hooks().invoke_main([this] { restart_boundary_reached = true; });
		});

		once_timer = timer_host->CreateTimer([this] {
			VerifyMainThread();
			++once_calls;
			Require(!once_timer->IsRunning(), "One-shot callback observed a still-running timer");
			TryFinish();
		});
		once_timer->StartOnce(10);
		repeating_timer = timer_host->CreateTimer([this] {
			VerifyMainThread();
			Require(repeating_timer->IsRunning(), "A repeating timer disarmed before Stop");
			if (++repeating_calls == 3) {
				repeating_timer->Stop();
				Require(!repeating_timer->IsRunning(), "Repeating timer Stop did not disarm it");
			}
			TryFinish();
		});
		repeating_timer->StartRepeating(10);
		throwing_timer = timer_host->CreateTimer([] { throw std::runtime_error("timer failure"); });
		throwing_timer->StartOnce(10);
	}

	void TryFinish() {
		if (cleaning_up || !failure.empty() || finishing || restarted_calls == 0 || once_calls == 0 || repeating_calls < 3 || exceptions.size() < 2)
			return;
		finishing = true;
		VerifyMainThread();
		Require(!worker_was_main, "The host misidentified the worker as the GUI thread");
		Require(queue_order == std::vector<int>({1, 2}), "Main queue order or exception recovery was incorrect");
		Require(exceptions == std::vector<std::string>({"queue failure", "timer failure"}), "Host exceptions were lost, duplicated, or reordered");
		Pass("MainQueueDispatchesAndContainsExceptions");
		Require(once_calls == 1 && repeating_calls == 3, "One-shot or repeating callbacks ran an incorrect number of times");
		Pass("UiTimersRunOnMainThreadAndContainExceptions");
		Require(stopped_calls == 0 && destroyed_calls == 0 && restarted_calls == 1, "An invalidated native timer callback was delivered");
		Pass("UiTimerStopRestartAndDestructionRejectExpiredCallbacks");

		int inactive_calls = 0;
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [&] { ++inactive_calls; });
		activation.Deactivate();
		queue.Flush();
		Require(inactive_calls == 0, "A deactivated UI received a late callback");
		Pass("DeactivatedUiRejectsQueuedCallbacks");
		CheckInactiveDialogServices();

		stopped_timer.reset();
		restarted_timer.reset();
		once_timer.reset();
		repeating_timer.reset();
		throwing_timer.reset();
		OPT_SET("Audio/Volume")->SetInt(73);
		runtime.Shutdown();
		VerifyReset();
		agi::Options saved(profile / "user" / "config.json", R"({"Audio":{"Volume":0}})", agi::Options::FLUSH_SKIP);
		saved.ConfigUser();
		Require(saved.Get("Audio/Volume")->GetInt() == 73, "Shutdown did not persist the isolated configuration");
		Pass("RuntimeShutdownPersistsAndResets");

		int drained_calls = 0;
		int successor_calls = 0;
		auto hooks = queue.Hooks();
		hooks.invoke_main([&] { hooks.invoke_main([&] { ++successor_calls; }); });
		hooks.invoke_main([&] { ++drained_calls; });
		queue.Close();
		Require(drained_calls == 1, "Closing the queue did not drain already accepted work");
		Require(rejected_successors == 1 && successor_calls == 0, "Closing the queue accepted a successor or abandoned accepted work");
		queue.Close();
		bool rejected = false;
		try {
			hooks.invoke_main([] {});
		}
		catch (std::logic_error const&) {
			rejected = true;
		}
		Require(rejected, "The closed queue silently accepted a new callback");
		vl::presentation::controls::GetApplication()->InvokeInMainThread(window.get(), [this, lifetime = agi::ui::WeakLifetime(test_lifetime)] {
			if (lifetime.expired())
				return;
			// Previously queued native wakeups have now run against the closed
			// host, while the window and framework are still alive.
			Pass("ShutdownOrderDrainsThenClosesQueue");
			completed = true;
			window->Close();
		});
	}

	void CheckInactiveDialogServices() {
		CheckActiveFileDialogService(false);
		CheckActiveFileDialogService(true);
		CheckEditorSaveAsOverwrite();
		CheckActiveMultiOpen();
		CheckActiveDirectoryPicker();
		agi::ui::UiActivationScope lifetime;
		auto owner = std::make_unique<vl::presentation::controls::GuiWindow>(vl::presentation::theme::ThemeName::Window);
		auto notifications = aegisub::gacui::CreateNotificationSink(*owner, lifetime.GetLifetime());
		auto interactions = aegisub::gacui::CreateInteractionSink(*owner, lifetime.GetLifetime());
		auto files = aegisub::gacui::CreateFileDialogService(*owner, lifetime.GetLifetime());
		lifetime.Deactivate();
		owner.reset();
		auto const original_directory = std::filesystem::current_path();
		OPT_SET("Path/Last/Video")->SetString("unchanged-dialog-directory");
		notifications->ShowInfo("Inactive", "Do not display");
		notifications->ShowWarning("Inactive", "Do not display");
		notifications->ShowError("Inactive", "Do not display");
		for (auto const& [buttons, expected] : {
				 std::pair{agi::InteractionButtons::Ok, agi::InteractionResult::Ok},
				 std::pair{agi::InteractionButtons::OkCancel, agi::InteractionResult::Cancel},
				 std::pair{agi::InteractionButtons::YesNo, agi::InteractionResult::No},
				 std::pair{agi::InteractionButtons::YesNoCancel, agi::InteractionResult::Cancel}}) {
			Require(interactions->Request({.buttons = buttons}) == expected, "An inactive interaction returned an unsafe default");
		}
		Require(files->RequestOpenFile({.option_name = "Path/Last/Video"}).empty(), "An inactive open dialog returned a file");
		Require(files->RequestOpenFiles({.option_name = "Path/Last/Video"}).empty(), "An inactive multi-open dialog returned files");
		Require(files->RequestSaveFile({.option_name = "Path/Last/Video"}).empty(), "An inactive save dialog returned a file");
		Require(files->RequestSelectDirectory({}).empty(), "An inactive directory dialog returned a directory");
		Require(OPT_GET("Path/Last/Video")->GetString() == "unchanged-dialog-directory", "An inactive dialog changed the directory option");
		Require(std::filesystem::current_path() == original_directory, "An inactive dialog changed the working directory");
		Pass("InactiveDialogServicesDoNotUseDestroyedOwnerOrMutateState");
	}

	void CheckActiveFileDialogService(bool save) {
		using namespace aegisub::gacui::smoke;
		RequireIsolatedKeyDesktop();
		VerifyMainThread();
		auto const original_directory = std::filesystem::current_path();
		std::ofstream checks(original_directory / (save ? "native-save-dialog-checks.tsv" : "native-file-dialog-checks.tsv"));
		Require(static_cast<bool>(checks), "Could not create the native file dialog evidence report");
		checks << "action\tfilename\tdefault-directory\tdefault-filename\tmodal-owner\tfocus-return\tcwd-preserved\toption-on-accept";
		if (save)
			checks << "\tdefault-extension\tservice-no-write";
		checks << '\n';
		std::array<wchar_t, 32768> profile_name{};
		auto profile_length = GetEnvironmentVariableW(L"USERPROFILE", profile_name.data(), static_cast<DWORD>(profile_name.size()));
		Require(profile_length > 0 && profile_length < profile_name.size(), "The native file dialog scene has no isolated USERPROFILE");
		auto const isolated_profile = std::filesystem::canonical(std::filesystem::path(profile_name.data()));
		auto const artifact_root = std::filesystem::canonical(original_directory);
		auto const relative_profile = isolated_profile.lexically_relative(artifact_root);
		Require(!relative_profile.empty() && !relative_profile.is_absolute() && relative_profile != "." && *relative_profile.begin() != "..",
				"Refusing to create shell fixtures outside the smoke artifact directory");
		auto const desktop_fixture = isolated_profile / "Desktop";
		auto const resolved_desktop = std::filesystem::weakly_canonical(desktop_fixture);
		Require(resolved_desktop.parent_path() == isolated_profile, "Refusing to follow a redirected shell Desktop fixture");
		std::filesystem::create_directories(desktop_fixture);
		checks << "fixture\tUSERPROFILE/Desktop\tcreated-in-isolated-artifacts\n"
			   << std::flush;
		auto const fixture_directory = (save ? isolated_profile : original_directory) / (save ? "save-dialog-fixtures" : "file-dialog-fixtures");
		auto const cancel_directory = fixture_directory / "cancel";
		std::filesystem::create_directories(cancel_directory);
		if (!save) {
			for (auto const& fixture : {fixture_directory / "requested.ass", fixture_directory / "selected.ass", cancel_directory / "cancel.ass"}) {
				std::ofstream output(fixture);
				output << "[Script Info]\nTitle: Native file dialog smoke\nScriptType: v4.00+\n";
				Require(static_cast<bool>(output), "Could not write a native file dialog fixture");
			}
		}
		agi::ui::UiActivationScope lifetime;
		auto files = aegisub::gacui::CreateFileDialogService(*window, lifetime.GetLifetime());
		auto owner = vl::presentation::windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
		SetFocus(owner);
		Require(GetFocus() == owner, "The active file dialog scene could not focus its owner");
		auto const option_name = save ? "Path/Last/Subtitles" : "Path/Last/Video";
		OPT_SET(option_name)->SetString("unchanged-before-native-accept");
		for (bool accept : {true, false}) {
			auto const directory = accept ? fixture_directory : cancel_directory;
			auto const initial_filename = save ? (accept ? L"suggested.ass" : L"cancel-suggestion.ass") : (accept ? L"requested.ass" : L"cancel.ass");
			auto const entered_filename = save ? L"saved-subtitles" : L"selected.ass";
			auto const expected_path = directory / (save ? "saved-subtitles.ass" : "selected.ass");
			auto const option_before = OPT_GET(option_name)->GetString();
			if (save)
				Require(!std::filesystem::exists(expected_path) && !std::filesystem::exists(directory / "saved-subtitles") && !std::filesystem::exists(directory / initial_filename),
						"The native save scenario requires a new path without an overwrite prompt");
			auto const artifact_prefix = std::string(save ? "native-save-dialog-" : "native-file-dialog-") + (accept ? "accept" : "cancel");
			std::atomic<bool> finished = false;
			std::exception_ptr helper_error;
			std::thread helper([&] {
				HWND dialog = nullptr;
				HWND verified_dialog = nullptr;
				std::ofstream diagnostics(original_directory / (artifact_prefix + "-automation.tsv"));
				try {
					auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
					Require(static_cast<bool>(diagnostics), "Could not create the native file dialog automation diagnostics");
					RecordNativeDialogWindows(diagnostics, owner);
					Require(SetThreadDesktop(GetThreadDesktop(GetWindowThreadProcessId(owner, nullptr))) != 0,
							"Could not attach the native file dialog helper to its owner's private desktop");
					RequireIsolatedKeyDesktop();
					RecordNativeDialogWindows(diagnostics, owner);
					bool folder_verified = false;
					while (!finished && std::chrono::steady_clock::now() < deadline) {
						dialog = FindOwnedFileDialog(owner, true, save);
						if (dialog && dialog != verified_dialog) {
							Require(CheckNativeDialogDesktop(dialog, owner, diagnostics), "Refusing native file dialog input outside the owner's private desktop");
							verified_dialog = dialog;
							std::array<wchar_t, 256> caption{};
							DialogMessage(dialog, WM_GETTEXT, caption.size(), reinterpret_cast<LPARAM>(caption.data()));
							auto title = vl::wtou8(vl::WString(caption.data()));
							diagnostics << "dialog-title\t" << std::string(reinterpret_cast<char const *>(title.Buffer()), static_cast<std::size_t>(title.Length())) << '\n'
										<< std::flush;
						}
						if (dialog && IsWindowEnabled(dialog)) {
							folder_verified = NativeFileDialogFolderMatches(dialog, directory, diagnostics);
							if (folder_verified)
								break;
						}
						std::this_thread::sleep_for(std::chrono::milliseconds(20));
					}
					RecordNativeDialogWindows(diagnostics, owner);
					Require(dialog != nullptr, "The native file dialog helper did not discover an owned dialog with the observed filename controls within ten seconds");
					Require(folder_verified, "The real native file dialog did not prove its exact default directory within ten seconds");
					Require(IsWindowEnabled(dialog) != 0, "An unexpected nested modal blocked the native file dialog");
					Require(!IsWindowEnabled(owner), "The native file dialog left its owner enabled while modal");
					auto edit = FindNativeFilenameEdit(dialog, save);
					Require(edit != nullptr, "The owned native file dialog has no filename edit control");
					Require(CheckNativeDialogDesktop(edit, owner, diagnostics), "Refusing filename control input outside the owner's private desktop");
					std::array<wchar_t, 256> filename{};
					DialogMessage(edit, WM_GETTEXT, filename.size(), reinterpret_cast<LPARAM>(filename.data()));
					Require(std::wstring_view(filename.data()) == initial_filename, "The native file dialog ignored the default filename");
					if (accept) {
						Require(DialogMessage(edit, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(entered_filename)) != 0,
								"The native file dialog rejected the selected fixture name");
						DialogMessage(edit, WM_GETTEXT, filename.size(), reinterpret_cast<LPARAM>(filename.data()));
						Require(std::wstring_view(filename.data()) == entered_filename, "The native file dialog did not retain the entered filename");
					}
					CaptureNativeFileDialog(dialog, original_directory / (artifact_prefix + ".bmp"));
					Require(std::chrono::steady_clock::now() < deadline, "The native file dialog automation exceeded ten seconds");
					DialogMessage(dialog, WM_COMMAND, MAKEWPARAM(accept ? IDOK : IDCANCEL, BN_CLICKED),
								  reinterpret_cast<LPARAM>(GetDlgItem(dialog, accept ? IDOK : IDCANCEL)));
					while (!finished && std::chrono::steady_clock::now() < deadline)
						std::this_thread::sleep_for(std::chrono::milliseconds(20));
					Require(finished, "The native file dialog failed to close within ten seconds");
				}
				catch (...) {
					helper_error = std::current_exception();
					try {
						std::rethrow_exception(helper_error);
					}
					catch (std::exception const& error) {
						diagnostics << "failure\t" << error.what() << '\n'
									<< std::flush;
					}
					catch (...) {
						diagnostics << "failure\tnon-standard helper exception\n"
									<< std::flush;
					}
					RecordNativeDialogWindows(diagnostics, owner);
					if (!dialog) {
						auto candidate = FindOwnedFileDialog(owner, false);
						std::array<wchar_t, 128> title{};
						DWORD_PTR length = 0;
						if (candidate && CheckNativeDialogDesktop(candidate, owner, diagnostics) && SendMessageTimeoutW(candidate, WM_GETTEXT, title.size(), reinterpret_cast<LPARAM>(title.data()), SMTO_ABORTIFHUNG | SMTO_BLOCK, 500, &length) && std::wstring_view(title.data()) == L"Aegisub owned native file dialog smoke") {
							dialog = candidate;
							diagnostics << "cleanup\tmatched directly owned native dialog by exact scene title\n"
										<< std::flush;
						}
					}
					if (dialog && IsWindow(dialog) && CheckNativeDialogDesktop(dialog, owner, diagnostics)) {
						struct Cleanup {
							HWND dialog;
							HWND owner;
							std::ofstream *diagnostics;
						} cleanup{.dialog = dialog, .owner = owner, .diagnostics = &diagnostics};
						EnumDesktopWindows(GetThreadDesktop(GetCurrentThreadId()), [](HWND candidate, LPARAM data) -> BOOL {
							auto& cleanup = *reinterpret_cast<Cleanup *>(data);
							DWORD process = 0;
							GetWindowThreadProcessId(candidate, &process);
							std::array<wchar_t, 32> name{};
							GetClassNameW(candidate, name.data(), static_cast<int>(name.size()));
							if (process == GetCurrentProcessId() && GetWindow(candidate, GW_OWNER) == cleanup.dialog &&
								std::wstring_view(name.data()) == L"#32770" && IsWindowVisible(candidate) && CheckNativeDialogDesktop(candidate, cleanup.owner, *cleanup.diagnostics)) {
								*cleanup.diagnostics << "failure-cleanup\tclose unexpected directly owned nested modal\t" << candidate << '\n' << std::flush;
								DWORD_PTR ignored = 0;
								SendMessageTimeoutW(candidate, WM_CLOSE, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 500, &ignored);
							}
							return TRUE; }, reinterpret_cast<LPARAM>(&cleanup));
						DWORD_PTR ignored = 0;
						SendMessageTimeoutW(dialog, WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED),
											reinterpret_cast<LPARAM>(GetDlgItem(dialog, IDCANCEL)), SMTO_ABORTIFHUNG | SMTO_BLOCK, 500, &ignored);
					}
				}
			});
			auto join = agi::make_scope_exit([&] {
				finished = true;
				helper.join();
			});
			agi::fs::path selected;
			if (save) {
				selected = files->RequestSaveFile({.title = "Aegisub owned native file dialog smoke",
												   .option_name = option_name,
												   .default_filename = accept ? "suggested.ass" : "cancel-suggestion.ass",
												   .default_extension = "ass",
												   .wildcard = "ASS subtitles|*.ass",
												   .default_path = agi::fs::PathToString(directory)});
			}
			else {
				selected = files->RequestOpenFile({.title = "Aegisub owned native file dialog smoke",
												   .option_name = option_name,
												   .default_filename = accept ? "requested.ass" : "cancel.ass",
												   .default_extension = "ass",
												   .wildcard = "ASS subtitles|*.ass",
												   .default_path = agi::fs::PathToString(directory)});
			}
			finished = true;
			helper.join();
			join.release();
			if (helper_error)
				std::rethrow_exception(helper_error);
			Require(IsWindowEnabled(owner) && GetFocus() == owner, "Closing the native file dialog did not restore owner enablement and focus");
			Require(std::filesystem::current_path() == original_directory, "The active native file dialog changed the working directory");
			if (accept) {
				if (save) {
					Require(!selected.empty() && selected.extension() == ".ass" && std::filesystem::weakly_canonical(selected) == std::filesystem::weakly_canonical(expected_path),
							"The native save dialog did not append the default extension to the selected basename");
				}
				else {
					Require(!selected.empty() && std::filesystem::equivalent(selected, expected_path),
							"The native file dialog did not return the fixture selected through its filename control");
				}
				Require(OPT_GET(option_name)->GetString() == agi::fs::PathToString(fixture_directory),
						"The accepted native file dialog did not update its directory option");
			}
			else {
				Require(selected.empty(), "The cancelled native file dialog returned a filename");
				Require(OPT_GET(option_name)->GetString() == option_before, "The cancelled native file dialog changed its directory option");
			}
			if (save)
				Require(!std::filesystem::exists(expected_path) && !std::filesystem::exists(directory / "saved-subtitles") && !std::filesystem::exists(directory / initial_filename),
						"The native save dialog service unexpectedly wrote a file");
			checks << (accept ? "accept\t" : "cancel\t")
				   << (save ? (accept ? "saved-subtitles.ass" : "cancel-suggestion.ass") : (accept ? "selected.ass" : "cancel.ass"))
				   << "\tverified\tverified\tverified\tverified\tverified\tverified";
			if (save)
				checks << (accept ? "\tverified\tverified" : "\tnot-applicable\tverified");
			checks << '\n'
				   << std::flush;
			Require(static_cast<bool>(checks), "Could not write the native file dialog evidence report");
		}
		if (save)
			Pass("NativeSaveDialogAcceptCancelAndDefaultExtensionPreserveState");
	}

	void CheckEditorSaveAsOverwrite() {
		using namespace aegisub::gacui;
		using namespace aegisub::gacui::smoke;
		VerifyMainThread();
		RequireIsolatedKeyDesktop();
		auto const original_directory = std::filesystem::current_path();
		auto const isolated_profile = std::filesystem::canonical(profile);
		Require(isolated_profile.parent_path() == std::filesystem::canonical(original_directory), "The overwrite editor fixture profile escaped the artifact root");
		auto directory = isolated_profile / "save-overwrite-workflow";
		std::filesystem::create_directories(directory);
		directory = std::filesystem::canonical(directory);
		auto const source = directory / "source.ass";
		auto const target = directory / "overwrite-existing.ass";
		auto const source_filename = source.filename().native();
		auto const target_filename = target.filename().native();
		{
			std::ofstream output(source, std::ios::binary);
			output << "[Script Info]\nTitle: Native editor overwrite source\nScriptType: v4.00+\nPlayResX: 640\nPlayResY: 360\n\n"
				   << "[V4+ Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
				   << "Style: Default,Arial,24,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1\n\n"
				   << "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
				   << "Dialogue: 0,0:00:01.00,0:00:03.00,Default,Narrator,0000,0000,0000,,Original first line\n"
				   << "Dialogue: 0,0:00:04.00,0:00:06.00,Default,Reviewer,0000,0000,0000,,Original second line\n";
			Require(static_cast<bool>(output), "Could not write the editor overwrite source fixture");
		}
		{
			std::ofstream output(target, std::ios::binary);
			output << "Existing destination bytes must survive rejection and cancellation\n";
			Require(static_cast<bool>(output), "Could not write the editor overwrite destination fixture");
		}
		auto const source_bytes = ReadNativeFixtureBytes(source);
		auto const target_bytes = ReadNativeFixtureBytes(target);
		SubtitleDocument document;
		document.Load(source);
		SubtitleLoader loader;
		auto editor_window = std::make_unique<vl::presentation::controls::GuiWindow>(vl::presentation::theme::ThemeName::Window);
		editor_window->SetText(L"Aegisub native Save As overwrite workflow");
		editor_window->SetClientSize(vl::presentation::Size(1000, 680));
		agi::ui::UiActivationScope lifetime;
		auto files = CreateFileDialogService(*editor_window, lifetime.GetLifetime());
		auto interactions = CreateInteractionSink(*editor_window, lifetime.GetLifetime());
		std::vector<std::exception_ptr> errors;
		auto editor = std::make_unique<EditorWindow>(*editor_window, document, loader, files, interactions, [&](std::exception_ptr const& error) {
			VerifyMainThread();
			errors.push_back(error);
		});
		auto cleanup = agi::make_scope_exit([&] {
			loader.CancelAndWait();
			editor.reset();
			lifetime.Deactivate();
			editor_window.reset();
		});
		editor_window->ShowDeactivated();
		document.SelectMouse(0);
		auto *body = editor->GetTextEditor();
		std::string const edited_text = "Edited 字幕 Ω — native overwrite proof\\NSecond line";
		body->SetText(vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(edited_text.data()), static_cast<vl::vint>(edited_text.size()))));
		body->SetCaret(vl::presentation::TextPos(0, 3), vl::presentation::TextPos(0, 12));
		Require(document.IsModified() && document.CanUndo() && document.ActiveText() == edited_text, "The real editor body did not create a dirty history entry");
		auto const before_active = document.ActiveRow();
		auto const before_selected = document.SelectedRows();
		auto const before_selection = document.TextSelection();
		Require(before_selection.selection_start != before_selection.selection_end, "The overwrite scene did not establish a real editor text selection");
		auto const before_undo = document.CanUndo();
		auto const before_redo = document.CanRedo();
		auto const option_before = OPT_GET("Path/Last/Subtitles")->GetString();
		std::ofstream checks(original_directory / "native-editor-save-overwrite-checks.tsv");
		Require(static_cast<bool>(checks), "Could not create native editor overwrite evidence");
		checks << "scenario\tdocument-path\tdirty\trevision\thistory\tselection\tdestination\tsource\toption\tcwd\n";
		auto owner = vl::presentation::windows::GetWindowsForm(editor_window->GetNativeWindow())->GetWindowHandle();
		for (bool confirm : {false, true}) {
			auto const command_revision = document.Revision();
			SetFocus(owner);
			Require(GetFocus() == owner, "Could not focus the private overwrite editor owner");
			auto const prefix = std::string("native-editor-save-overwrite-") + (confirm ? "confirm" : "reject-cancel");
			std::atomic<bool> finished = false;
			std::exception_ptr helper_error;
			std::thread helper([&] {
				HWND dialog = nullptr;
				HWND prompt = nullptr;
				NativeOverwriteButtons choices;
				auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
				std::ofstream diagnostics(original_directory / (prefix + "-automation.tsv"));
				try {
					Require(static_cast<bool>(diagnostics), "Could not create native editor overwrite diagnostics");
					Require(SetThreadDesktop(GetThreadDesktop(GetWindowThreadProcessId(owner, nullptr))) != 0, "Could not attach the overwrite helper to the private editor desktop");
					RequireIsolatedKeyDesktop();
					bool folder_verified = false;
					while (!finished && std::chrono::steady_clock::now() < deadline) {
						dialog = FindOwnedFileDialog(owner, true, true);
						if (dialog) {
							Require(CheckNativeDialogDesktop(dialog, owner, diagnostics), "The editor Save dialog escaped its private desktop");
							if (IsWindowEnabled(dialog) && NativeFileDialogFolderMatches(dialog, directory, diagnostics)) {
								folder_verified = true;
								break;
							}
						}
						std::this_thread::sleep_for(std::chrono::milliseconds(20));
					}
					Require(dialog && folder_verified, "The editor Save dialog did not prove its source directory within the total deadline");
					Require(!IsWindowEnabled(owner), "The editor owner remained enabled under its modal Save dialog");
					std::array<wchar_t, 256> caption{};
					DialogMessage(dialog, WM_GETTEXT, caption.size(), reinterpret_cast<LPARAM>(caption.data()));
					Require(std::wstring_view(caption.data()) == L"Save ASS subtitles", "The editor opened an unexpected native Save dialog");
					auto edit = FindNativeFilenameEdit(dialog, true);
					Require(edit && CheckNativeDialogDesktop(edit, owner, diagnostics), "The editor Save filename control escaped its private dialog");
					std::array<wchar_t, 256> filename{};
					DialogMessage(edit, WM_GETTEXT, filename.size(), reinterpret_cast<LPARAM>(filename.data()));
					Require(std::wstring_view(filename.data()) == source_filename, "The editor Save dialog did not suggest its source basename");
					Require(DialogMessage(edit, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(target_filename.c_str())) != 0, "The editor Save dialog rejected the existing destination basename");
					DialogMessage(edit, WM_GETTEXT, filename.size(), reinterpret_cast<LPARAM>(filename.data()));
					Require(std::wstring_view(filename.data()) == target_filename, "The editor Save dialog did not retain the selected destination");
					CaptureNativeFileDialog(dialog, original_directory / (prefix + "-chooser.bmp"));
					Require(PostMessageW(dialog, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), reinterpret_cast<LPARAM>(GetDlgItem(dialog, IDOK))) != 0, "Could not request the editor's native Save action");
					while (!finished && std::chrono::steady_clock::now() < deadline && !prompt) {
						prompt = FindOwnedOverwritePrompt(dialog);
						if (!prompt)
							std::this_thread::sleep_for(std::chrono::milliseconds(20));
					}
					Require(prompt != nullptr, "The editor Save action did not expose an owned overwrite confirmation");
					choices = ObserveNativePromptAutomation(prompt, dialog, owner, target_filename, diagnostics, deadline);
					bool captured = false;
					while (!captured && std::chrono::steady_clock::now() < deadline) {
						DialogMessage(prompt, WM_PAINT);
						captured = TryCaptureNativeFileDialog(prompt, original_directory / (prefix + "-prompt.bmp"));
						if (!captured) {
							diagnostics << "prompt-capture\tpending-all-black-native-content\n"
										<< std::flush;
							std::this_thread::sleep_for(std::chrono::milliseconds(20));
						}
					}
					Require(captured && std::chrono::steady_clock::now() < deadline, "The native overwrite prompt did not render within the total helper deadline");
					auto button = confirm ? choices.yes : choices.no;
					VerifyNativeOverwriteButton(button, prompt, owner, diagnostics);
					Require(PostMessageW(button, BM_CLICK, 0, 0) != 0, "Could not invoke the observed semantic overwrite choice");
					if (!confirm) {
						while ((IsWindow(prompt) || !IsWindowEnabled(dialog)) && std::chrono::steady_clock::now() < deadline)
							std::this_thread::sleep_for(std::chrono::milliseconds(20));
						Require(!IsWindow(prompt) && IsWindow(dialog) && IsWindowEnabled(dialog) && !IsWindowEnabled(owner), "Rejecting overwrite did not resume the still-modal Save chooser");
						Require(ReadNativeFixtureBytes(target) == target_bytes && ReadNativeFixtureBytes(source) == source_bytes, "Rejecting overwrite changed destination or source bytes");
						CaptureNativeFileDialog(dialog, original_directory / (prefix + "-resumed-chooser.bmp"));
						DialogMessage(dialog, WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), reinterpret_cast<LPARAM>(GetDlgItem(dialog, IDCANCEL)));
					}
					while (!finished && std::chrono::steady_clock::now() < deadline)
						std::this_thread::sleep_for(std::chrono::milliseconds(20));
					Require(finished, "The editor overwrite command exceeded its total helper deadline");
					diagnostics << "semantic-choice\t" << (confirm ? "CommandButton_6-confirm" : "CommandButton_7-reject-then-cancel") << "\tcompleted\n"
								<< std::flush;
				}
				catch (...) {
					helper_error = std::current_exception();
					try {
						std::rethrow_exception(helper_error);
					}
					catch (std::exception const& error) {
						diagnostics << "failure\t" << EscapeDiagnosticText(vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(error.what()), static_cast<vl::vint>(std::char_traits<char>::length(error.what())))).Buffer()) << '\n'
									<< std::flush;
					}
					catch (...) {
						diagnostics << "failure\tnon-standard overwrite helper exception\n"
									<< std::flush;
					}
					try {
						if (prompt && IsWindow(prompt) && choices.no) {
							VerifyNativeOverwriteButton(choices.no, prompt, owner, diagnostics);
							PostMessageW(choices.no, BM_CLICK, 0, 0);
						}
						while (dialog && IsWindow(dialog) && !IsWindowEnabled(dialog) && std::chrono::steady_clock::now() < deadline)
							std::this_thread::sleep_for(std::chrono::milliseconds(20));
						if (dialog && IsWindow(dialog) && IsWindowEnabled(dialog) && CheckNativeDialogDesktop(dialog, owner, diagnostics))
							DialogMessage(dialog, WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), reinterpret_cast<LPARAM>(GetDlgItem(dialog, IDCANCEL)));
					}
					catch (...) {
						diagnostics << "failure-cleanup\tverified native cleanup could not complete\n"
									<< std::flush;
					}
				}
			});
			auto join = agi::make_scope_exit([&] {
				finished = true;
				helper.join();
			});
			VerifyMainThread();
			bool saved = editor->Save(true);
			finished = true;
			helper.join();
			join.release();
			if (helper_error)
				std::rethrow_exception(helper_error);
			if (!errors.empty())
				std::rethrow_exception(errors.front());
			Require(saved == confirm && IsWindowEnabled(owner) && GetFocus() == owner, "The editor overwrite result or owner focus restoration was incorrect");
			Require(std::filesystem::current_path() == original_directory && OPT_GET("Path/Last/Subtitles")->GetString() == option_before, "The optionless editor Save request changed caller directory state");
			Require(ReadNativeFixtureBytes(source) == source_bytes, "Editor Save As changed the original source bytes");
			auto const selection = document.TextSelection();
			Require(document.ActiveRow() == before_active && document.SelectedRows() == before_selected && selection.insertion_point == before_selection.insertion_point &&
						selection.selection_start == before_selection.selection_start && selection.selection_end == before_selection.selection_end,
					"Editor Save As changed the active or text selection");
			if (!confirm) {
				Require(document.Path() == source && document.IsModified() && document.Revision() == command_revision && document.CanUndo() == before_undo && document.CanRedo() == before_redo &&
							document.ActiveText() == edited_text && ReadNativeFixtureBytes(target) == target_bytes,
						"Overwrite rejection and Save cancellation changed the real document, history, or destination");
			}
			else {
				Require(document.Path() == target && !document.IsModified() && document.Revision() > command_revision && document.CanUndo() && !document.CanRedo(), "Confirmed overwrite did not publish the actual document path and clean history checkpoint");
				SubtitleDocument reopened;
				reopened.Load(target);
				Require(reopened.RowCount() == 2 && reopened.ActiveText() == edited_text && ReadNativeFixtureBytes(target) != target_bytes, "The real editor writer did not replace the destination with the edited ASS content");
				reopened.SelectMouse(1);
				Require(reopened.ActiveText() == "Original second line", "The real overwrite writer changed an unedited subtitle row");
			}
			CaptureWindow(*editor_window, original_directory / (prefix + "-editor.bmp"));
			checks << (confirm ? "confirm-overwrite" : "reject-then-cancel") << '\t' << (confirm ? "overwrite-existing.ass" : "source.ass")
				   << '\t' << document.IsModified() << '\t' << document.Revision() << "\tverified\tverified\tverified\tunchanged\tunchanged-optionless-request\tunchanged\n"
				   << std::flush;
			Require(static_cast<bool>(checks), "Could not persist editor overwrite behavior evidence");
			if (!confirm) {
				editor->Undo();
				Require(document.Path() == source && !document.IsModified() && document.ActiveText() == "Original first line", "Overwrite cancellation damaged the pre-edit undo checkpoint");
				editor->Redo();
				Require(document.Path() == source && document.IsModified() && document.ActiveText() == edited_text && ReadNativeFixtureBytes(target) == target_bytes,
						"Overwrite cancellation damaged redo history or changed the existing destination");
			}
		}
		editor->Undo();
		Require(document.IsModified() && document.ActiveText() == "Original first line" && document.Path() == target, "The overwritten document lost undo history across its saved checkpoint");
		editor->Redo();
		Require(!document.IsModified() && document.ActiveText() == edited_text && document.Path() == target && ReadNativeFixtureBytes(source) == source_bytes, "Redo did not restore the confirmed overwrite clean checkpoint");
		Pass("NativeEditorSaveAsOverwriteRejectCancelAndConfirmPreserveDocument");
	}

	void CheckActiveMultiOpen() {
		using namespace aegisub::gacui::smoke;
		VerifyMainThread();
		RequireIsolatedKeyDesktop();
		auto const original_directory = std::filesystem::current_path();
		auto directory = original_directory / "file-dialog-fixtures" / "multi-open";
		auto cancel_directory = directory / "cancel";
		std::filesystem::create_directories(cancel_directory);
		directory = std::filesystem::canonical(directory);
		cancel_directory = std::filesystem::canonical(cancel_directory);
		std::vector<std::filesystem::path> fixtures{directory / L"sample one.ass", directory / L"字幕 两个.ass", directory / L"third Ω.ass", cancel_directory / L"cancel 提示.ass"};
		std::vector<std::string> fixture_bytes;
		for (std::size_t index = 0; index < fixtures.size(); ++index) {
			{
				std::ofstream output(fixtures[index], std::ios::binary);
				output << "[Script Info]\nTitle: Native multi-open fixture " << index << "\nScriptType: v4.00+\n";
				Require(static_cast<bool>(output), "Could not write a native multi-open fixture");
			}
			fixture_bytes.push_back(ReadNativeFixtureBytes(fixtures[index]));
		}
		std::vector<std::filesystem::path> expected;
		expected.reserve(3);
		for (std::size_t index = 0; index < 3; ++index)
			expected.push_back(std::filesystem::canonical(fixtures[index]));
		std::ranges::sort(expected);
		agi::ui::UiActivationScope lifetime;
		auto files = aegisub::gacui::CreateFileDialogService(*window, lifetime.GetLifetime());
		auto owner = vl::presentation::windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
		std::ofstream checks(original_directory / "native-multi-open-checks.tsv");
		Require(static_cast<bool>(checks), "Could not create native multi-open behavior evidence");
		checks << "action\tcount\tcanonical-path-set\tdefault-directory\tdefault-filename\twildcard\tmodal-owner\tfocus-return\tcwd\tdirectory-option\tfile-bytes\n";
		OPT_SET("Path/Last/Subtitles")->SetString("unchanged-before-native-multi-open");
		for (bool accept : {true, false}) {
			auto const requested_directory = accept ? directory : cancel_directory;
			auto const suggested_filename = accept ? L"sample one.ass" : L"cancel 提示.ass";
			std::wstring const selection_text = L"\"字幕 两个.ass\" \"sample one.ass\" \"third Ω.ass\"";
			auto const option_before = OPT_GET("Path/Last/Subtitles")->GetString();
			auto const prefix = std::string("native-multi-open-") + (accept ? "accept" : "cancel");
			SetFocus(owner);
			Require(GetFocus() == owner, "Could not focus the private multi-open owner");
			std::atomic<bool> finished = false;
			std::exception_ptr helper_error;
			std::thread helper([&] {
				HWND dialog = nullptr;
				auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
				std::ofstream diagnostics(original_directory / (prefix + "-automation.tsv"));
				try {
					Require(static_cast<bool>(diagnostics), "Could not create native multi-open diagnostics");
					Require(SetThreadDesktop(GetThreadDesktop(GetWindowThreadProcessId(owner, nullptr))) != 0, "Could not attach the multi-open helper to its private owner desktop");
					RequireIsolatedKeyDesktop();
					bool folder_verified = false;
					while (!finished && std::chrono::steady_clock::now() < deadline) {
						dialog = FindOwnedFileDialog(owner);
						if (dialog) {
							Require(CheckNativeDialogDesktop(dialog, owner, diagnostics), "The native multi-open dialog escaped its private owner desktop");
							if (IsWindowEnabled(dialog) && NativeFileDialogFolderMatches(dialog, requested_directory, diagnostics)) {
								folder_verified = true;
								break;
							}
						}
						std::this_thread::sleep_for(std::chrono::milliseconds(20));
					}
					Require(dialog != nullptr, "The owned native multi-open dialog was not discovered within the total deadline");
					Require(folder_verified && !IsWindowEnabled(owner), "The native multi-open default directory or modal ownership was incorrect");
					auto edit = FindNativeFilenameEdit(dialog, false);
					Require(edit && CheckNativeDialogDesktop(edit, owner, diagnostics), "The native multi-open filename control escaped its private dialog");
					std::array<wchar_t, 512> text{};
					DialogMessage(dialog, WM_GETTEXT, text.size(), reinterpret_cast<LPARAM>(text.data()));
					Require(std::wstring_view(text.data()) == L"Aegisub owned native multi-open smoke", "An unexpected native dialog appeared during multi-open");
					DialogMessage(edit, WM_GETTEXT, text.size(), reinterpret_cast<LPARAM>(text.data()));
					Require(std::wstring_view(text.data()) == suggested_filename, "The native multi-open dialog ignored the suggested filename");
					diagnostics << "suggested-filename\t" << EscapeDiagnosticText(text.data()) << '\n';
					auto filter = GetDlgItem(dialog, cmb1);
					Require(filter && CheckNativeDialogDesktop(filter, owner, diagnostics), "The native multi-open filter control escaped its private dialog");
					DialogMessage(filter, WM_GETTEXT, text.size(), reinterpret_cast<LPARAM>(text.data()));
					Require(std::wstring_view(text.data()) == L"ASS subtitles (*.ass)", "The native multi-open dialog ignored the requested wildcard filter");
					diagnostics << "wildcard-filter\t" << EscapeDiagnosticText(text.data()) << '\n';
					if (accept) {
						Require(DialogMessage(edit, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(selection_text.c_str())) != 0, "The native multi-open edit rejected the quoted fixture names");
						DialogMessage(edit, WM_GETTEXT, text.size(), reinterpret_cast<LPARAM>(text.data()));
						Require(std::wstring_view(text.data()) == selection_text, "The native multi-open edit did not retain all selected fixture names");
					}
					DialogMessage(edit, WM_GETTEXT, text.size(), reinterpret_cast<LPARAM>(text.data()));
					diagnostics << "native-filename-input\t" << EscapeDiagnosticText(text.data()) << '\n'
								<< std::flush;
					CaptureNativeFileDialog(dialog, original_directory / (prefix + "-chooser.bmp"));
					Require(std::chrono::steady_clock::now() < deadline, "Native multi-open capture exceeded the total helper deadline");
					DialogMessage(dialog, WM_COMMAND, MAKEWPARAM(accept ? IDOK : IDCANCEL, BN_CLICKED), reinterpret_cast<LPARAM>(GetDlgItem(dialog, accept ? IDOK : IDCANCEL)));
					while (!finished && std::chrono::steady_clock::now() < deadline)
						std::this_thread::sleep_for(std::chrono::milliseconds(20));
					Require(finished, "Native multi-open did not close within the total helper deadline");
				}
				catch (...) {
					helper_error = std::current_exception();
					RecordNativeDialogWindows(diagnostics, owner);
					try {
						std::rethrow_exception(helper_error);
					}
					catch (std::exception const& error) {
						diagnostics << "failure\t" << EscapeDiagnosticText(vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(error.what()), static_cast<vl::vint>(std::char_traits<char>::length(error.what())))).Buffer()) << '\n'
									<< std::flush;
					}
					catch (...) {
						diagnostics << "failure\tnon-standard native multi-open exception\n"
									<< std::flush;
					}
					try {
						if (dialog && IsWindow(dialog) && IsWindowEnabled(dialog) && CheckNativeDialogDesktop(dialog, owner, diagnostics))
							DialogMessage(dialog, WM_COMMAND, MAKEWPARAM(IDCANCEL, BN_CLICKED), reinterpret_cast<LPARAM>(GetDlgItem(dialog, IDCANCEL)));
					}
					catch (...) {
						diagnostics << "failure-cleanup\tnative multi-open cancellation could not complete\n"
									<< std::flush;
					}
				}
			});
			auto join = agi::make_scope_exit([&] {
				finished = true;
				helper.join();
			});
			auto selected = files->RequestOpenFiles({.title = "Aegisub owned native multi-open smoke",
													 .option_name = "Path/Last/Subtitles",
													 .default_filename = accept ? "sample one.ass" : "cancel 提示.ass",
													 .default_extension = "ass",
													 .wildcard = "ASS subtitles (*.ass)|*.ass",
													 .default_path = agi::fs::PathToString(requested_directory),
													 .must_exist = true});
			finished = true;
			helper.join();
			join.release();
			if (helper_error)
				std::rethrow_exception(helper_error);
			Require(IsWindowEnabled(owner) && GetFocus() == owner, "Native multi-open did not restore owner enablement and focus");
			Require(std::filesystem::current_path() == original_directory, "Native multi-open changed the working directory");
			if (accept) {
				Require(selected.size() == expected.size(), "Native multi-open returned an incorrect file count");
				std::vector<std::filesystem::path> actual;
				actual.reserve(selected.size());
				for (auto const& path : selected)
					actual.push_back(std::filesystem::canonical(path));
				std::ranges::sort(actual);
				Require(actual == expected, "Native multi-open did not return the complete canonical fixture path set");
				Require(OPT_GET("Path/Last/Subtitles")->GetString() == agi::fs::PathToString(directory), "Accepted native multi-open did not update its directory option");
				for (auto const& path : actual)
					checks << "selected-path\t" << EscapeDiagnosticText(path.lexically_relative(original_directory).native()) << '\n';
			}
			else {
				Require(selected.empty(), "Cancelled native multi-open returned files");
				Require(OPT_GET("Path/Last/Subtitles")->GetString() == option_before, "Cancelled native multi-open changed its directory option");
			}
			for (std::size_t index = 0; index < fixtures.size(); ++index)
				Require(ReadNativeFixtureBytes(fixtures[index]) == fixture_bytes[index], "Native multi-open changed an input fixture's bytes");
			checks << (accept ? "accept" : "cancel") << '\t' << selected.size() << "\tverified\tverified\tverified\tverified\tverified\tverified\tunchanged\tverified\tunchanged\n"
				   << std::flush;
			Require(static_cast<bool>(checks), "Could not persist native multi-open behavior evidence");
		}
		Pass("NativeMultiOpenAcceptCancelPreserveCanonicalPathsAndState");
	}

	void CheckActiveDirectoryPicker() {
		using namespace aegisub::gacui::smoke;
		VerifyMainThread();
		RequireIsolatedKeyDesktop();
		auto const original_directory = std::filesystem::current_path();
		auto const isolated_profile = std::filesystem::canonical(profile);
		Require(isolated_profile.parent_path() == std::filesystem::canonical(original_directory), "Directory picker fixtures escaped the isolated artifact profile");
		auto root = isolated_profile / "directory-picker-fixtures";
		std::vector<std::filesystem::path> directories{root / L"字幕 集合" / L"Nested Folder Ω", root / L"字幕 集合" / L"Nested Folder Ω" / L"另一个 子目录", root / L"cancel directory" / L"取消 Λ"};
		std::filesystem::create_directories(directories[1]);
		std::filesystem::create_directories(directories.back());
		std::vector<std::string> fixture_bytes;
		fixture_bytes.reserve(directories.size());
		for (auto& directory : directories) {
			directory = std::filesystem::canonical(directory);
			{
				std::ofstream output(directory / "sentinel.txt", std::ios::binary);
				output << "Native directory picker fixture must remain unchanged\n";
				Require(static_cast<bool>(output), "Could not write a directory picker fixture");
			}
			fixture_bytes.push_back(ReadNativeFixtureBytes(directory / "sentinel.txt"));
		}
		auto entries = [&] {
			std::vector<std::filesystem::path> result;
			for (auto const& entry : std::filesystem::recursive_directory_iterator(root))
				result.push_back(entry.path().lexically_relative(root));
			std::ranges::sort(result);
			return result;
		};
		auto const initial_entries = entries();
		agi::ui::UiActivationScope lifetime;
		auto files = aegisub::gacui::CreateFileDialogService(*window, lifetime.GetLifetime());
		auto owner = vl::presentation::windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
		auto const option_before = OPT_GET("Path/Last/Subtitles")->GetString();
		std::ofstream checks(original_directory / "native-directory-picker-checks.tsv");
		Require(static_cast<bool>(checks), "Could not create directory picker behavior evidence");
		checks << "scenario\treturned-directory\tdefault-tree-chain\tedit-leaf\tmodal-owner\tfocus-return\tcwd\toptionless-request\tfixture-entries\tfixture-bytes\n";
		for (std::size_t index = 0; index < directories.size(); ++index) {
			bool const accept = index != 2;
			bool const select_child = index == 1;
			auto const requested_directory = select_child ? directories[0] : directories[index];
			auto const scenario = index == 0 ? "default-accept" : (select_child ? "child-accept" : "cancel");
			auto const title = std::string("Native directory picker ") + scenario;
			auto const wide_title = vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(title.data()), static_cast<vl::vint>(title.size())));
			SetFocus(owner);
			Require(GetFocus() == owner, "Could not focus the private directory picker owner");
			auto const prefix = std::string("native-directory-picker-") + scenario;
			std::atomic<bool> finished = false;
			std::exception_ptr helper_error;
			std::thread helper([&] {
				HWND dialog = nullptr;
				auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
				std::ofstream diagnostics(original_directory / (prefix + ".tsv"));
				try {
					Require(static_cast<bool>(diagnostics), "Could not create directory picker automation evidence");
					Require(SetThreadDesktop(GetThreadDesktop(GetWindowThreadProcessId(owner, nullptr))) != 0, "Could not attach the directory helper to its private owner desktop");
					RequireIsolatedKeyDesktop();
					while (!finished && std::chrono::steady_clock::now() < deadline && !dialog) {
						dialog = FindOwnedOverwritePrompt(owner);
						if (!dialog)
							std::this_thread::sleep_for(std::chrono::milliseconds(20));
					}
					Require(dialog != nullptr, "No directly owned native directory window appeared within the total deadline");
					Require(CheckNativeDialogDesktop(dialog, owner, diagnostics) && !IsWindowEnabled(owner), "The directory picker did not disable its private owner");
					auto control = [&](int id, std::wstring_view expected_class) {
						auto child = GetDlgItem(dialog, id);
						DWORD process = 0;
						GetWindowThreadProcessId(child, &process);
						std::array<wchar_t, 128> name{};
						GetClassNameW(child, name.data(), static_cast<int>(name.size()));
						Require(child && process == GetCurrentProcessId() && GetParent(child) == dialog && GetAncestor(child, GA_ROOT) == dialog &&
									std::wstring_view(name.data()) == expected_class && CheckNativeDialogDesktop(child, owner, diagnostics),
								"The directory picker lost its observed private control shape");
						return child;
					};
					control(IDOK, L"Button");
					control(IDCANCEL, L"Button");
					auto label = control(14146, L"Static");
					auto edit = control(14148, L"Edit");
					auto tree = control(14145, L"SysTreeView32");
					auto text = [&](HWND child) {
						std::array<wchar_t, 32768> value{};
						DialogMessage(child, WM_GETTEXT, value.size(), reinterpret_cast<LPARAM>(value.data()));
						return std::wstring(value.data());
					};
					Require(text(label) == std::wstring(wide_title.Buffer()), "The directory picker did not display the exact requested title in its static label");
					auto tree_text = [&](HTREEITEM selected) {
						Require(selected && std::chrono::steady_clock::now() < deadline, "Directory tree inspection exceeded its item or total deadline");
						std::array<wchar_t, 32768> value{};
						TVITEMW item{};
						item.mask = TVIF_TEXT;
						item.hItem = selected;
						item.pszText = value.data();
						item.cchTextMax = static_cast<int>(value.size());
						Require(DialogMessage(tree, TVM_GETITEMW, 0, reinterpret_cast<LPARAM>(&item)) != 0, "Could not read an actual directory tree item");
						return std::wstring(value.data());
					};
					auto caret = [&] { return reinterpret_cast<HTREEITEM>(DialogMessage(tree, TVM_GETNEXTITEM, TVGN_CARET)); };
					auto verify_chain = [&](HTREEITEM selected, std::filesystem::path expected_directory) {
						for (int depth = 0; depth < 32; ++depth) {
							auto const actual = tree_text(selected);
							Require(actual == expected_directory.filename().native(), "The selected directory tree ancestry does not match the isolated fixture path");
							diagnostics << "selected-ancestor\t" << EscapeDiagnosticText(actual) << '\n'
										<< std::flush;
							if (expected_directory == original_directory)
								return;
							expected_directory = expected_directory.parent_path();
							selected = reinterpret_cast<HTREEITEM>(DialogMessage(tree, TVM_GETNEXTITEM, TVGN_PARENT, reinterpret_cast<LPARAM>(selected)));
						}
						throw std::runtime_error("Directory tree ancestry did not reach the unique artifact root within its depth bound");
					};
					HTREEITEM selected = nullptr;
					while (std::chrono::steady_clock::now() < deadline) {
						selected = caret();
						if (selected && tree_text(selected) == requested_directory.filename().native() && text(edit) == requested_directory.filename().native())
							break;
						std::this_thread::sleep_for(std::chrono::milliseconds(20));
					}
					Require(selected && tree_text(selected) == requested_directory.filename().native() && text(edit) == requested_directory.filename().native(), "The directory picker did not preselect its requested default leaf");
					verify_chain(selected, requested_directory);
					diagnostics << "requested-title\t" << EscapeDiagnosticText(wide_title.Buffer()) << "\ndefault-directory\t" << EscapeDiagnosticText(requested_directory.lexically_relative(original_directory).native()) << '\n'
								<< std::flush;
					DialogMessage(dialog, WM_PAINT);
					CaptureNativeFileDialog(dialog, original_directory / (prefix + "-initial.bmp"));
					if (select_child) {
						DialogMessage(tree, TVM_EXPAND, TVE_EXPAND, reinterpret_cast<LPARAM>(selected));
						HTREEITEM child = nullptr;
						bool enumerated = false;
						while (!enumerated && std::chrono::steady_clock::now() < deadline) {
							auto current = reinterpret_cast<HTREEITEM>(DialogMessage(tree, TVM_GETNEXTITEM, TVGN_CHILD, reinterpret_cast<LPARAM>(selected)));
							int count = 0;
							child = nullptr;
							for (; current && count < 128; ++count) {
								if (tree_text(current) == directories[index].filename().native()) {
									Require(!child, "The fixture child directory is not unique in the actual tree");
									child = current;
								}
								current = reinterpret_cast<HTREEITEM>(DialogMessage(tree, TVM_GETNEXTITEM, TVGN_NEXT, reinterpret_cast<LPARAM>(current)));
							}
							Require(!current, "The actual default directory child list exceeded its traversal bound");
							enumerated = child != nullptr;
							if (!enumerated)
								std::this_thread::sleep_for(std::chrono::milliseconds(20));
						}
						Require(child && DialogMessage(tree, TVM_SELECTITEM, TVGN_CARET, reinterpret_cast<LPARAM>(child)) != 0, "Could not select the actual unique fixture child directory");
						while (std::chrono::steady_clock::now() < deadline && (caret() != child || text(edit) != directories[index].filename().native()))
							std::this_thread::sleep_for(std::chrono::milliseconds(20));
						Require(caret() == child && tree_text(child) == directories[index].filename().native() && text(edit) == directories[index].filename().native(), "The directory tree and edit leaf did not reflect the actual child selection");
						verify_chain(child, directories[index]);
						DialogMessage(dialog, WM_PAINT);
						CaptureNativeFileDialog(dialog, original_directory / (prefix + "-selected-child.bmp"));
					}
					Require(std::chrono::steady_clock::now() < deadline, "The directory picker scene exceeded its total helper deadline");
					control(14145, L"SysTreeView32");
					auto button = control(accept ? IDOK : IDCANCEL, L"Button");
					Require(IsWindowEnabled(button) != 0, "The verified directory command button is disabled");
					DialogMessage(dialog, WM_COMMAND, MAKEWPARAM(accept ? IDOK : IDCANCEL, BN_CLICKED), reinterpret_cast<LPARAM>(button));
					while (!finished && std::chrono::steady_clock::now() < deadline)
						std::this_thread::sleep_for(std::chrono::milliseconds(20));
					Require(finished, "The directory picker command did not return within its total helper deadline");
				}
				catch (...) {
					helper_error = std::current_exception();
					diagnostics << "directory-scene\tfailed\n"
								<< std::flush;
					try {
						std::rethrow_exception(helper_error);
					}
					catch (std::exception const& error) {
						diagnostics << "failure\t" << EscapeDiagnosticText(vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(error.what()), static_cast<vl::vint>(std::char_traits<char>::length(error.what())))).Buffer()) << '\n'
									<< std::flush;
					}
					catch (...) {
						diagnostics << "failure\tnon-standard directory observation exception\n"
									<< std::flush;
					}
					try {
						if (dialog && IsWindow(dialog) && CheckNativeDialogDesktop(dialog, owner, diagnostics))
							DialogMessage(dialog, WM_CLOSE);
					}
					catch (...) {
						diagnostics << "failure-cleanup\tnative directory window could not close\n"
									<< std::flush;
					}
				}
			});
			auto join = agi::make_scope_exit([&] {
				finished = true;
				helper.join();
			});
			auto selected = files->RequestSelectDirectory({.title = title, .default_path = agi::fs::PathToString(requested_directory)});
			finished = true;
			helper.join();
			join.release();
			if (helper_error)
				std::rethrow_exception(helper_error);
			Require(IsWindowEnabled(owner) && GetFocus() == owner, "The directory picker did not restore its owner enablement and focus");
			if (accept)
				Require(!selected.empty() && std::filesystem::canonical(selected) == directories[index], "The native directory picker returned an incorrect canonical fixture path");
			else
				Require(selected.empty(), "The cancelled native directory picker returned a directory");
			Require(std::filesystem::current_path() == original_directory && OPT_GET("Path/Last/Subtitles")->GetString() == option_before, "The optionless directory picker request changed caller directory state");
			Require(entries() == initial_entries, "The directory picker changed fixture directory entries");
			for (std::size_t fixture = 0; fixture < directories.size(); ++fixture)
				Require(std::filesystem::is_directory(directories[fixture]) && ReadNativeFixtureBytes(directories[fixture] / "sentinel.txt") == fixture_bytes[fixture], "The directory picker changed fixture directories or bytes");
			checks << scenario << '\t' << (selected.empty() ? "empty" : EscapeDiagnosticText(std::filesystem::canonical(selected).lexically_relative(original_directory).native()))
				   << "\tverified\tverified\tverified\tverified\tunchanged\tunchanged\tunchanged\tunchanged\n"
				   << std::flush;
			Require(static_cast<bool>(checks), "Could not persist native directory picker behavior evidence");
		}
		Pass("NativeDirectoryPickerDefaultChildAndCancelPreserveState");
	}

	public:
	~RuntimeSmoke() {
		// Failure paths also drain while all callback captures are still alive.
		// The worker has been joined; pending test work cannot advance completion.
		cleaning_up = true;
		test_lifetime.reset();
		activation.Deactivate();
		queue.Close();
	}

	void Run() {
		Require(static_cast<bool>(report), "Could not create the smoke result report");
		window = std::make_unique<vl::presentation::controls::GuiWindow>(vl::presentation::theme::ThemeName::Window);
		window->SetText(L"AegisubGac runtime smoke");
		window->SetClientSize(vl::presentation::Size(480, 320));
		InitializeRuntime();
		CheckOwnedWindowTaskFlushDeadlines();
		CheckTooltipRefit();
		CheckNativeAsyncNestedDrains();
		CheckNativeAsyncPendingDelays();
		QueueCallbacks();
		ScheduleTimers();
		vl::presentation::controls::GetApplication()->Run(window.get());
		Require(failure.empty(), failure);
		Require(completed, "The event loop exited before the runtime checks completed");
		report << "STATUS passed\n"
			   << std::flush;
	}
};
}

void GuiMain() {
	try {
		RuntimeSmoke smoke;
		smoke.Run();
	}
	catch (std::exception const& error) {
		std::ofstream report("runtime-result.txt", std::ios::app);
		report << "STATUS failed\n"
			   << error.what() << '\n';
	}
	catch (...) {
		std::ofstream report("runtime-result.txt", std::ios::app);
		report << "STATUS failed\nUnexpected non-standard smoke exception\n";
	}
}
