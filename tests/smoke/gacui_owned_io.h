#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <GacUI.h>
#include <GacUI.Windows.h>
#undef GetMessage

#include <libaegisub/scope_exit.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>

namespace aegisub::gacui::smoke {

// The framework IO command activates its target. Never run it on the user's
// interactive desktop; the smoke supervisor supplies a fresh private desktop.
inline void RequireIsolatedKeyDesktop(std::filesystem::path const& receipt_directory) {
	auto name = [](HANDLE object) {
		std::array<wchar_t, 256> value{};
		DWORD needed = 0;
		if (!GetUserObjectInformationW(object, UOI_NAME, value.data(), static_cast<DWORD>(sizeof(value)), &needed))
			throw std::runtime_error("Cannot verify keyboard smoke desktop isolation");
		return std::wstring(value.data());
	};
	auto own = GetThreadDesktop(GetCurrentThreadId());
	auto current = name(own);
	if (!current.starts_with(L"AegisubResizeProbe_"))
		throw std::runtime_error("Native key IO requires the supervisor's isolated desktop");
	BOOL receives_input = TRUE;
	DWORD needed = 0;
	if (!GetUserObjectInformationW(own, UOI_IO, &receives_input, static_cast<DWORD>(sizeof(receives_input)), &needed))
		throw std::runtime_error("Cannot verify the keyboard smoke is off the input desktop");
	if (receives_input)
		throw std::runtime_error("Refusing native key IO on the active input desktop");
	static bool recorded = false;
	if (!recorded) {
		std::ofstream proof(receipt_directory / "desktop-isolation.tsv");
		proof << "pid\tthread\tuoi_io_query_succeeded\treceives_input\tdesktop_prefix_verified\n"
			  << GetCurrentProcessId() << '\t' << GetCurrentThreadId() << "\t1\t0\t1\n";
		proof.flush();
		if (!proof)
			throw std::runtime_error("Cannot record the non-input desktop proof");
		recorded = true;
	}
}

inline void RequireIsolatedKeyDesktop() {
	RequireIsolatedKeyDesktop(std::filesystem::path("."));
}

inline void FlushOwnedWindowTasks(vl::presentation::controls::GuiWindow& window, void (&require_desktop)() = RequireIsolatedKeyDesktop, std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5)) {
	using namespace vl::presentation;
	using Clock = std::chrono::steady_clock;
	require_desktop();
	auto *native = window.GetNativeWindow();
	auto *service = dynamic_cast<SharedAsyncService *>(windows::GetWindowsNativeController()->AsyncService());
	if (!native || !service || !service->IsInMainThread(native))
		throw std::runtime_error("Owned task dispatch requires the native UI async service");
	auto finished = std::make_shared<bool>(false);
	vl::Func<void()> barrier = [finished] { *finished = true; };
	try {
		service->InvokeInMainThread(native, barrier);
	}
	catch (...) {
		std::terminate();
	}
	// Pending IO may borrow caller state. Retire the barrier within a separate
	// cleanup bound before reporting a missed scenario deadline.
	auto const drain_deadline = Clock::now() + std::chrono::seconds(5);
	std::exception_ptr failure;
	for (int attempt = 0; attempt < 32 && !*finished && Clock::now() < drain_deadline; ++attempt) {
		try {
			service->ExecuteAsyncTasks();
		}
		catch (...) {
			if (!failure)
				failure = std::current_exception();
		}
	}
	if (!*finished)
		std::terminate();
	if (failure)
		std::rethrow_exception(failure);
	if (auto const now = Clock::now(); now >= deadline || now >= drain_deadline)
		throw std::runtime_error("Owned window task flush exceeded its deadline");
}

// Framework IO addresses the new listener directly, so Windows does not send
// the parent mouse-leave when the pointer enters an owned cascade popup.
inline void LeaveOwnedPopupParent(vl::presentation::controls::GuiWindow& parent, vl::presentation::controls::GuiWindow& popup,
								  std::chrono::steady_clock::time_point deadline) {
	using namespace vl::presentation;
	RequireIsolatedKeyDesktop();
	auto *parent_native = parent.GetNativeWindow();
	auto *popup_native = popup.GetNativeWindow();
	if (std::chrono::steady_clock::now() >= deadline || !parent_native || !popup_native || !parent_native->IsVisible() ||
		!popup_native->IsVisible() || popup_native->GetParent() != parent_native)
		throw std::runtime_error("Owned popup transition requires its visible native parent within the scenario deadline");
	auto *parent_form = windows::GetWindowsForm(parent_native);
	auto *popup_form = windows::GetWindowsForm(popup_native);
	if (!parent_form || !popup_form)
		throw std::runtime_error("Owned popup transition requires native Windows input hosts");
	auto const parent_handle = parent_form->GetWindowHandle();
	auto const popup_handle = popup_form->GetWindowHandle();
	DWORD parent_pid = 0, popup_pid = 0;
	auto const parent_thread = GetWindowThreadProcessId(parent_handle, &parent_pid);
	auto const popup_thread = GetWindowThreadProcessId(popup_handle, &popup_pid);
	if (!IsWindow(parent_handle) || !IsWindow(popup_handle) || parent_handle == popup_handle ||
		parent_pid != GetCurrentProcessId() || popup_pid != parent_pid || parent_thread != GetCurrentThreadId() ||
		popup_thread != parent_thread || GetWindow(popup_handle, GW_OWNER) != parent_handle)
		throw std::runtime_error("Owned popup transition escaped the current process, UI thread or native owner");
	std::ofstream receipt("owned-popup-transitions.tsv", std::ios::app);
	receipt << parent_pid << '\t' << parent_thread << '\t' << reinterpret_cast<std::uintptr_t>(parent_handle) << '\t'
			<< reinterpret_cast<std::uintptr_t>(popup_handle) << '\n'
			<< std::flush;
	if (!receipt)
		throw std::runtime_error("Cannot retain the owned popup pointer transition");
	SendMessageW(parent_handle, parent_native->IsCustomFrameModeEnabled() ? WM_NCMOUSELEAVE : WM_MOUSELEAVE, 0, 0);
	if (std::chrono::steady_clock::now() >= deadline)
		throw std::runtime_error("Owned popup pointer transition exceeded its original scenario deadline");
}

class OwnedKeyIo {
	vl::presentation::controls::GuiWindow& window;
	vl::presentation::IoCommandState state;
	HWND recorded_window = nullptr;

	public:
	explicit OwnedKeyIo(vl::presentation::controls::GuiWindow& owner) : window(owner) {}
	OwnedKeyIo(OwnedKeyIo const&) = delete;
	OwnedKeyIo& operator=(OwnedKeyIo const&) = delete;
	void RunWithOSSuper(vl::WString const& command) {
		using namespace vl::presentation;
		RequireIsolatedKeyDesktop();
		bool const already_pressed = state.pressingKeys.Contains(VKEY::KEY_LWIN);
		if (!already_pressed)
			state.pressingKeys.Add(VKEY::KEY_LWIN);
		auto restore = agi::make_scope_exit([&] {
			if (!already_pressed)
				state.pressingKeys.Remove(VKEY::KEY_LWIN);
		});
		Run(command);
	}
	void Run(vl::WString const& command) {
		using namespace vl::presentation;
		RequireIsolatedKeyDesktop();
		auto *native = window.GetNativeWindow();
		auto *service = dynamic_cast<SharedAsyncService *>(windows::GetWindowsNativeController()->AsyncService());
		if (!native || !service || !service->IsInMainThread(native))
			throw std::runtime_error("Owned key IO requires the native UI async service");
		auto hwnd = windows::GetWindowsForm(native)->GetWindowHandle();
		DWORD pid = 0;
		auto const thread = GetWindowThreadProcessId(hwnd, &pid);
		auto owner = GetWindow(hwnd, GW_OWNER);
		DWORD owner_pid = 0;
		if (!IsWindow(hwnd) || pid != GetCurrentProcessId() || thread != GetCurrentThreadId() ||
			(owner && (!IsWindow(owner) || !GetWindowThreadProcessId(owner, &owner_pid) || owner_pid != pid)))
			throw std::runtime_error("Owned key IO target does not belong to the current process and UI thread");
		if (recorded_window != hwnd) {
			std::ofstream receipt("owned-window-io.tsv", std::ios::app);
			receipt << pid << '\t' << thread << '\t' << reinterpret_cast<std::uintptr_t>(hwnd) << '\t' << reinterpret_cast<std::uintptr_t>(owner) << '\n';
			receipt.flush();
			if (!receipt)
				throw std::runtime_error("Cannot record owned key IO window identity");
			recorded_window = hwnd;
		}
		auto result = windows::RunIOCommandOnWindowsNativeWindow(&state, native, command);
		if (result != L"Queued") {
			auto detail = vl::wtou8(vl::WString(L"Native key IO rejected [") + command + L"]: " + result);
			throw std::runtime_error(std::string(reinterpret_cast<char const *>(detail.Buffer()), static_cast<std::size_t>(detail.Length())));
		}
		FlushOwnedWindowTasks(window);
	}
};
}
