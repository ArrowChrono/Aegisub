#include "gacui_owned_io.h"
#include "gacui_layout_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style.h"
#include "ass_style_storage.h"
#include "options.h"
#include "ui/gacui/style_manager_dialog.h"
#include "ui/gacui/style_editor_dialog.h"
#include "ui/gacui/color_picker_dialog.h"
#include "ui/gacui/single_choice_dialog.h"
#include "ui/gacui/runtime_host.h"
#include <libaegisub/fs.h>
#include <libaegisub/exception.h>
#include <libaegisub/path.h>
#include <libaegisub/scope_exit.h>
#include <algorithm>
#include <array>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <stdexcept>

namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using namespace aegisub::gacui;
void Require(bool value, char const *message) {
	if (!value)
		throw std::runtime_error(message);
}
std::string Narrow(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
std::string NativeLines(std::string_view text) {
	std::string result;
	for (char character : text) {
		if (character == '\n')
			result += '\r';
		result += character;
	}
	return result;
}
struct Line {
	int id, start, end, layer;
	std::string style, text, actor;
	std::array<int, 3> margins;
	bool operator==(Line const&) const = default;
};
std::vector<Line> Lines(SubtitleDocument const& document) {
	std::vector<Line> lines;
	for (auto const& line : document.ReadOnlyFile()->Events)
		lines.push_back({.id = line.Id, .start = line.Start.GetMillisecond(), .end = line.End.GetMillisecond(), .layer = line.Layer, .style = line.Style.get(), .text = line.Text.get(), .actor = line.Actor.get(), .margins = line.Margin});
	return lines;
}
std::vector<std::string> Styles(SubtitleDocument const& document) {
	std::vector<std::string> values;
	for (auto const& style : document.ReadOnlyFile()->Styles)
		values.push_back(style.GetEntryData());
	return values;
}
class Services final : public agi::InteractionSink, public agi::NotificationSink, public agi::FileDialogService {
	public:
	std::deque<agi::InteractionResult> answers;
	std::vector<std::string> prompts, errors, warnings;
	agi::fs::path import_path;
	agi::InteractionResult Request(agi::InteractionRequest const& request) override {
		prompts.push_back(request.title);
		Require(!answers.empty(), "Unexpected style manager confirmation");
		auto result = answers.front();
		answers.pop_front();
		return result;
	}
	void ShowInfo(std::string const&, std::string const&) override {}
	void ShowError(std::string const& title, std::string const&) override { errors.push_back(title); }
	void ShowWarning(std::string const& title, std::string const&) override { warnings.push_back(title); }
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const& request) override {
		Require(request.title == "Open subtitles file" && !request.wildcard.empty(), "Wrong import file request");
		return import_path;
	}
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override { throw std::runtime_error("Unexpected multi-file request"); }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override { throw std::runtime_error("Unexpected save chooser"); }
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override { throw std::runtime_error("Unexpected directory chooser"); }
};
class Scenario {
	std::ofstream report{"style-manager-result.txt"}, trace{"style-manager-actions.txt"};
	std::vector<std::string> runtime_errors;
	MainQueue queue{[this](auto const&) { runtime_errors.emplace_back("Async exception"); }};
	AppRuntime runtime;
	SubtitleDocument document;
	std::unique_ptr<GuiWindow> owner;
	std::unique_ptr<StyleManagerDialog> manager;
	std::shared_ptr<Services> services = std::make_shared<Services>();
	std::vector<Line> baseline;
	std::vector<std::string> original_styles;
	std::vector<int> selection;
	int active = 0, help_calls = 0, closed = 0, prompt_capture = 0;
	SubtitleTextSelection bookmark{.insertion_point = 3, .selection_start = 1, .selection_end = 3};
	bool completed = false;
	std::string failure;
	void Later(std::function<void()> action, int delay = 80) {
		GetApplication()->DelayExecuteInMainThread([this, action = std::move(action)] {
			try {
				queue.Flush();
				action();
			}
			catch (std::exception const& e) {
				failure = e.what();
				manager.reset();
				owner->Close();
			}
		},
												   delay);
	}
	void Ready(GuiWindow& window) {
		queue.Flush();
		for (int phase = 0; phase < 2; ++phase) {
			window.ForceCalculateSizeImmediately();
			smoke::FlushOwnedWindowTasks(window);
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		}
		window.ForceCalculateSizeImmediately();
	}
	void Geometry(GuiWindow& window, GuiGraphicsComposition *composition) {
		auto bounds = composition->GetGlobalBounds();
		auto client = window.GetClientSize();
		Require(bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 <= client.x && bounds.y2 <= client.y, "Style manager control lies outside client");
		for (auto *ancestor = composition->GetParent(); ancestor; ancestor = ancestor->GetParent()) {
			auto area = ancestor->GetGlobalBounds();
			if (bounds.x1 < area.x1 || bounds.y1 < area.y1 || bounds.x2 > area.x2 || bounds.y2 > area.y2) {
				trace << "CLIPPED control=" << bounds.x1 << ',' << bounds.y1 << '-' << bounds.x2 << ',' << bounds.y2 << " ancestor=" << area.x1 << ',' << area.y1 << '-' << area.x2 << ',' << area.y2 << " client=" << client.x << ',' << client.y << '\n'
					  << std::flush;
				auto minimum = window.GetBoundsComposition()->GetCachedMinSize();
				auto main_minimum = window.GetGraphicsHost()->GetMainComposition()->GetCachedMinSize();
				auto *native = window.GetNativeWindow();
				auto requested = native->Convert(minimum);
				auto rounded = native->Convert(requested);
				auto native_size = native->GetClientSize();
				trace << "MIN cached=" << minimum.x << ',' << minimum.y << " main=" << main_minimum.x << ',' << main_minimum.y << " converted=" << requested.x.value << ',' << requested.y.value << " roundtrip=" << rounded.x << ',' << rounded.y << " native=" << native_size.x.value << ',' << native_size.y.value << '\n'
					  << std::flush;
				smoke::CaptureAllocation(window, "style-manager-clipped-control.bmp");
			}
			Require(bounds.x1 >= area.x1 && bounds.y1 >= area.y1 && bounds.x2 <= area.x2 && bounds.y2 <= area.y2, "Style manager control is clipped by ancestor");
		}
	}
	void Click(GuiWindow& window, GuiGraphicsComposition *composition, bool ctrl = false) {
		Ready(window);
		Geometry(window, composition);
		auto bounds = composition->GetGlobalBounds();
		smoke::OwnedKeyIo io(window);
		io.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2) + (ctrl ? L",ctrl" : L""));
		queue.Flush();
	}
	void Click(GuiWindow& window, GuiControl *control) { Click(window, control->GetBoundsComposition()); }
	void Button(char const *name) {
		trace << "BUTTON " << name << '\n'
			  << std::flush;
		Click(*manager->GetWindow(), manager->GetButton(name));
	}
	void Item(GuiWindow& window, GuiTextList *list, int index, bool ctrl = false) {
		Ready(window);
		list->EnsureItemVisible(index);
		Ready(window);
		auto *item = list->GetArranger()->GetVisibleStyle(index);
		Require(item != nullptr, "Style manager list item was not realized");
		Click(window, item, ctrl);
	}
	void DoubleCurrent(int index) {
		auto& window = *manager->GetWindow();
		auto *list = manager->GetCurrentList();
		Item(window, list, index);
		Ready(window);
		auto *item = list->GetArranger()->GetVisibleStyle(index);
		Require(item != nullptr, "Double-click style item was not realized");
		Geometry(window, item);
		auto bounds = item->GetGlobalBounds();
		smoke::OwnedKeyIo io(window);
		io.Run(vl::WString(L"!LeftDbClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
		queue.Flush();
	}
	void Text(GuiWindow& window, GuiSinglelineTextBox *text, wchar_t const *value) {
		auto writer = GetCurrentController()->ClipboardService()->WriteClipboard();
		Require(writer.Obj() != nullptr, "Fake clipboard writer unavailable");
		writer->SetText(value);
		Require(writer->Submit(), "Fake clipboard fixture failed");
		text->SetFocused();
		smoke::OwnedKeyIo io(window);
		io.Run(L"!KeyPress:Ctrl+A");
		io.Run(L"!KeyPress:Ctrl+V");
		Require(text->GetText() == value, "Native manager text input failed");
	}
	void Key(GuiWindow& window, wchar_t const *key) {
		smoke::OwnedKeyIo io(window);
		io.Run(key);
		queue.Flush();
	}
	void DrainClose(GuiWindow& window) {
		auto handle = windows::GetWindowsForm(window.GetNativeWindow())->GetWindowHandle();
		MSG message{};
		for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
			DispatchMessageW(&message);
		queue.Flush();
		smoke::FlushOwnedWindowTasks(window);
		queue.Flush();
	}
	void Prompt(bool accept) {
		auto *window = manager->GetPromptWindow();
		Require(window != nullptr, "Expected manager prompt missing");
		smoke::CaptureAllocation(*window, "style-manager-prompt-" + std::to_string(prompt_capture++) + ".bmp");
		Click(*window, accept ? manager->GetPromptAcceptButton() : manager->GetPromptCancelButton());
		DrainClose(*window);
		Require(!manager->GetPromptWindow(), "Manager prompt remained open");
	}
	void EditorText(char const *name, wchar_t const *value) {
		auto *editor = manager->GetStyleEditor();
		Require(editor && editor->IsOpen(), "Managed editor missing");
		auto *text = dynamic_cast<GuiSinglelineTextBox *>(editor->GetControl(name));
		Require(text != nullptr, "Managed editor field missing");
		Text(*editor->GetWindow(), text, value);
	}
	void EditorButton(char const *name, bool close = false) {
		auto *editor = manager->GetStyleEditor();
		auto *window = editor->GetWindow();
		Click(*window, editor->GetControl(name));
		if (close) {
			DrainClose(*window);
			Require(!editor->IsOpen(), "Managed editor did not close");
		}
	}
	void NestedColor(ColorPickerAction action, wchar_t const *value, unsigned char alpha) {
		auto *editor = manager->GetStyleEditor();
		auto before = Styles(document);
		auto lines = Lines(document);
		auto revision = document.Revision();
		auto initial = editor->Draft().primary;
		EditorButton("color0");
		auto *color = editor->GetColorDialog();
		Require(color && color->IsOpen() && !editor->GetWindow()->GetEnabled() && !owner->GetEnabled(), "Nested Color did not preserve Style and Manager child modality");
		color->SetScreenSource(nullptr);
		auto& window = *color->GetWindow();
		Ready(window);
		trace << "COLOR geometry ASS" << '\n'
			  << std::flush;
		Geometry(window, color->GetValueEditor()->GetBoundsComposition());
		trace << "COLOR geometry alpha" << '\n'
			  << std::flush;
		Geometry(window, color->GetAlphaEditor()->GetBoundsComposition());
		for (auto button : {ColorPickerAction::Accept, ColorPickerAction::Cancel, ColorPickerAction::Help}) {
			trace << "COLOR geometry button " << static_cast<int>(button) << '\n'
				  << std::flush;
			Geometry(window, color->GetButton(button)->GetBoundsComposition());
		}
		Text(window, color->GetValueEditor(), value);
		agi::Color expected(Narrow(value));
		expected.a = initial.a;
		Require(color->GetColor() == expected && editor->Draft().primary == expected, "RGB-only ASS input changed independent alpha or lost its draft preview");
		Text(window, color->GetAlphaEditor(), vl::itow(alpha).Buffer());
		expected.a = alpha;
		Require(color->GetColor() == expected && color->GetValueEditor()->GetText() == value && editor->Draft().primary == expected && Styles(document) == before && Lines(document) == lines && document.Revision() == revision, "Nested independent RGB/alpha preview did not remain an exact uncommitted style draft");
		smoke::CaptureAllocation(window, action == ColorPickerAction::Accept ? "style-manager-color-accept.bmp" : "style-manager-color-cancel.bmp");
		auto handle = windows::GetWindowsForm(window.GetNativeWindow())->GetWindowHandle();
		Click(window, color->GetButton(action));
		MSG message{};
		for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
			DispatchMessageW(&message);
		Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Nested Color close exceeded finite dispatch bound");
		queue.Flush();
		smoke::FlushOwnedWindowTasks(*editor->GetWindow());
		queue.Flush();
		Require(!editor->GetColorDialog() && editor->GetWindow()->GetEnabled() && !owner->GetEnabled() && editor->Draft().primary == (action == ColorPickerAction::Accept ? expected : initial) && Styles(document) == before && Lines(document) == lines && document.Revision() == revision, "Nested Color completion leaked history, lost cancellation, or failed modal cleanup");
		trace << (action == ColorPickerAction::Accept ? "COLOR accept\n" : "COLOR cancel\n") << std::flush;
	}
	int Index(std::string const& name) {
		auto values = document.StyleManagerStyles();
		for (std::size_t i = 0; i < values.size(); ++i)
			if (values[i].name == name)
				return static_cast<int>(i);
		throw std::runtime_error("Expected current style missing: " + name);
	}
	void Bookmark() { Require(document.SelectedRows() == selection && document.ActiveLine()->Id == active && document.TextSelection().insertion_point == bookmark.insertion_point && document.TextSelection().selection_start == bookmark.selection_start && document.TextSelection().selection_end == bookmark.selection_end, "Style manager changed dialogue identity/selection/caret"); }
	void CreateManager() {
		auto model = BuildFontFamilySelectionModel({}, true, {"Arial", "Courier New"});
		manager = std::make_unique<StyleManagerDialog>(document, std::move(model), services, services, services, [this] { ++closed; }, [this] { ++help_calls; });
	}
	void CloseForPosition() {
		auto old_lifetime = manager->GetLifetime();
		auto before = closed;
		auto *window = manager->GetWindow();
		Button("close");
		DrainClose(*window);
		Require(closed == before + 1 && !manager->IsOpen() && owner->GetEnabled() && !old_lifetime.expired(), "Position scenario close did not finish exactly once without blocking owner or prematurely expiring instance lifetime");
		manager.reset();
		Require(old_lifetime.expired(), "Retired Manager instance lifetime survived native-safe destruction");
	}
	void Positions() {
		std::ofstream positions("style-manager-position.txt");
		auto styles = Styles(document);
		auto revision = document.Revision();
		auto const parent = owner->GetNativeWindow()->GetBounds();
		auto const initial = manager->GetWindow()->GetNativeWindow()->GetBounds();
		auto const size = initial.GetSize();
		NativePoint centered(parent.x1.value + (parent.Width().value - size.x.value) / 2, parent.y1.value + (parent.Height().value - size.y.value) / 2);
		Require(initial.LeftTop() == centered, "Default Manager position did not center physical outer bounds on owner");
		positions << "default owner=" << parent.x1.value << ',' << parent.y1.value << '-' << parent.x2.value << ',' << parent.y2.value << " manager=" << initial.x1.value << ',' << initial.y1.value << '-' << initial.x2.value << ',' << initial.y2.value << '\n';
		auto *screens = GetCurrentController()->ScreenService();
		auto *screen = screens->GetScreen(manager->GetWindow()->GetNativeWindow());
		Require(screen != nullptr, "Private owned Manager has no monitor for position scenario");
		auto const area = screen->GetClientBounds();
		Require(area.Width().value > size.x.value + 80 && area.Height().value > size.y.value + 90, "Private monitor work area cannot represent Manager position scenarios");
		positions << "work=" << area.x1.value << ',' << area.y1.value << '-' << area.x2.value << ',' << area.y2.value << '\n';
		NativePoint saved(area.x1.value + 40, area.y1.value + 50);
		manager->GetWindow()->SetLocation(saved);
		Ready(*manager->GetWindow());
		Require(manager->GetWindow()->GetNativeWindow()->GetBounds().LeftTop() == saved && OPT_GET("Tool/Style Manager/Last/X")->GetInt() == saved.x.value && OPT_GET("Tool/Style Manager/Last/Y")->GetInt() == saved.y.value, "Owned move did not persist exact physical Manager coordinates");
		CloseForPosition();
		CreateManager();
		manager->Show(*owner);
		Ready(*manager->GetWindow());
		Require(manager->GetWindow()->GetNativeWindow()->GetBounds().LeftTop() == saved && manager->GetWindow()->GetNativeWindow()->GetBounds().GetSize() == size, "Manager reopen lost physical position or changed nonresizable fitted size");
		positions << "reopened=" << saved.x.value << ',' << saved.y.value << '\n';
		smoke::CaptureAllocation(*manager->GetWindow(), "style-manager-position-reopen.bmp");
		CloseForPosition();
		OPT_SET("Tool/Style Manager/Last/X")->SetInt(area.x1.value - 7);
		OPT_SET("Tool/Style Manager/Last/Y")->SetInt(area.y1.value - 9);
		CreateManager();
		manager->Show(*owner);
		Ready(*manager->GetWindow());
		Require(manager->GetWindow()->GetNativeWindow()->GetBounds().LeftTop() == area.LeftTop(), "Partially off-work-area Manager restore did not clamp its top-left");
		positions << "top-left-clamp=" << area.x1.value << ',' << area.y1.value << '\n';
		CloseForPosition();
		vl::vint far_x = area.x2.value, far_y = area.y2.value;
		for (vl::vint i = 0; i < screens->GetScreenCount(); ++i) {
			auto bounds = screens->GetScreen(i)->GetBounds();
			far_x = std::max(far_x, bounds.x2.value);
			far_y = std::max(far_y, bounds.y2.value);
		}
		OPT_SET("Tool/Style Manager/Last/X")->SetInt(far_x + size.x.value + 1000);
		OPT_SET("Tool/Style Manager/Last/Y")->SetInt(far_y + size.y.value + 1000);
		CreateManager();
		manager->Show(*owner);
		Ready(*manager->GetWindow());
		NativePoint clamped(area.x2.value - 1 - size.x.value, area.y2.value - 1 - size.y.value);
		Require(manager->GetWindow()->GetNativeWindow()->GetBounds().LeftTop() == clamped && screens->GetScreen(manager->GetWindow()->GetNativeWindow()) == screen, "Fully offscreen restore did not use owner-monitor fallback and wx right/bottom clamp");
		positions << "offscreen-request=" << far_x + size.x.value + 1000 << ',' << far_y + size.y.value + 1000 << " owner-monitor-clamp=" << clamped.x.value << ',' << clamped.y.value << '\n'
				  << std::flush;
		smoke::CaptureAllocation(*manager->GetWindow(), "style-manager-position-clamped.bmp");
		Require(closed == 3 && document.Revision() == revision && Styles(document) == styles && Lines(document) == baseline && !document.IsModified() && !document.CanUndo(), "Position persistence or reopen changed document/history or callback count");
		Bookmark();
	}
	void Fixture() {
		std::ofstream out("manager-input.ass", std::ios::binary);
		out << "\xEF\xBB\xBF" << "[Script Info]\nScriptType: v4.00+\nPlayResX: 1280\nPlayResY: 720\n[V4+ Styles]\n";
		for (auto const& [name, size] : std::array{std::pair{"Default", 24.0}, std::pair{"Zeta", 30.0}, std::pair{"*Alias", 32.0}, std::pair{"Alias", 33.0}, std::pair{"Keep", 29.0}}) {
			AssStyle style;
			style.name = name;
			style.fontsize = size;
			style.scalex = 112;
			style.spacing = 1.5;
			style.Margin = {7, 11, 15};
			style.UpdateData();
			out << style.GetEntryData() << '\n';
		}
		for (int i = 0; i < 8; ++i) {
			AssStyle style;
			style.name = "Unused " + std::to_string(i);
			style.UpdateData();
			out << style.GetEntryData() << '\n';
		}
		out << R"([Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 0,0:00:01.00,0:00:04.00,*Alias,A,1,2,3,,{\rAlias}你好 🌏
Dialogue: 1,0:00:01.20,0:00:04.20,Zeta,B,4,5,6,,{\rZeta}second 😀 line
Dialogue: 2,0:00:05.00,0:00:06.00,Default,C,7,8,9,,third 日本語 😀
)";
		out.close();
		document.Load("manager-input.ass");
		document.SelectMouse(0);
		document.SelectMouse(2, {.ctrl = true});
		document.SetTextSelection(bookmark);
		baseline = Lines(document);
		original_styles = Styles(document);
		selection = document.SelectedRows();
		active = document.ActiveLine()->Id;
		std::ofstream imported("manager-import.ass", std::ios::binary);
		imported << "\xEF\xBB\xBF[Script Info]\nScriptType: v4.00+\n[V4+ Styles]\n";
		AssStyle conflict;
		conflict.fontsize = 99;
		conflict.UpdateData();
		imported << conflict.GetEntryData() << '\n';
		AssStyle unique;
		unique.name = "Imported 日本語";
		unique.fontsize = 45;
		unique.UpdateData();
		imported << unique.GetEntryData() << '\n';
	}
	void Initial();
	void Storage();
	void Current();
	void Imported();
	void Finish();

	public:
	void Run() {
		smoke::RequireIsolatedKeyDesktop();
		auto profile = std::filesystem::current_path() / "profile";
		std::filesystem::create_directories(profile / "user");
		std::filesystem::create_directories(profile / "local");
		AppRuntimeInitOptions options;
		options.shell_mode = RuntimeShellMode::Gui;
		options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
		options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
		options.path_overrides.allow_portable_config = false;
		options.main_queue_hooks = queue.Hooks();
		options.ui_timer_host = CreateUiTimerHost([this](auto const&) { runtime_errors.emplace_back("Timer exception"); });
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string error;
		bool initialized = runtime.Initialize(std::move(options), error);
		Require(initialized, error.c_str());
		Fixture();
		owner = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		owner->SetClientSize(Size(1100, 850));
		OPT_SET("Tool/Style Manager/Last/X")->SetInt(-1);
		OPT_SET("Tool/Style Manager/Last/Y")->SetInt(-1);
		CreateManager();
		GetApplication()->DelayExecuteInMainThread([this] {manager->Show(*owner);Later([this]{Initial();}); }, 50);
		GetApplication()->Run(owner.get());
		Require(failure.empty(), failure.c_str());
		Require(completed, "Style manager scenario closed early");
		manager.reset();
		runtime.Shutdown();
		queue.Close();
	}
};
void Scenario::Initial() {
	Ready(*manager->GetWindow());
	Positions();
	Require(!manager->GetWindow()->GetSizeBox(), "Styles Manager must preserve the fitted nonresizable wx form");
	Require(manager->GetStorageList()->GetParent()->GetText() == L"Storage" && manager->GetCurrentList()->GetParent()->GetText() == L"Current script", "Styles Manager lost the storage/current group hierarchy");
	Require(owner->GetEnabled() && !manager->IsBlockingOwner(), "Styles Manager must remain modeless");
	owner->SetEnabled(false);
	Require(!manager->GetWindow()->GetEnabled(), "Modeless manager remained interactive over another owner modal");
	owner->SetEnabled(true);
	Require(manager->GetWindow()->GetEnabled(), "Modeless manager did not restore after owner modal");
	document.SelectMouse(1);
	queue.Flush();
	Ready(*manager->GetWindow());
	Require(manager->GetCurrentList()->GetSelected(1), "Active dialogue did not select its current style");
	document.SelectMouse(0);
	document.SelectMouse(2, {.ctrl = true});
	document.SetTextSelection(bookmark);
	queue.Flush();
	Ready(*manager->GetWindow());
	Bookmark();
	Require(!document.IsModified() && !document.CanUndo(), "Opening manager created history");
	Require(document.ApplyMetadata({.style = "Zeta"}), "Main style-assignment fixture did not change metadata");
	queue.Flush();
	Ready(*manager->GetWindow());
	Require(manager->GetCurrentList()->GetSelected(1), "Main metadata style assignment did not select active style");
	Require(document.Undo() && Lines(document) == baseline && !document.CanUndo(), "Main metadata Undo lost baseline while manager modeless");
	queue.Flush();
	Ready(*manager->GetWindow());
	Bookmark();
	for (auto name : {"catalogNew", "catalogDelete", "storageTransfer", "currentTransfer", "storageNew", "storageEdit", "storageCopy", "storageDelete", "currentNew", "currentEdit", "currentCopy", "currentDelete", "currentImport", "currentClean", "storageUp", "storageDown", "storageTop", "storageBottom", "storageSort", "currentUp", "currentDown", "currentTop", "currentBottom", "currentSort", "close", "help"})
		Geometry(*manager->GetWindow(), manager->GetButton(name)->GetBoundsComposition());
	smoke::CaptureAllocation(*manager->GetWindow(), "style-manager-initial.bmp");
	auto fitted = manager->GetWindow()->GetClientSize();
	auto minimum = manager->GetWindow()->GetBoundsComposition()->GetCachedMinSize();
	trace << "FIT client=" << fitted.x << ',' << fitted.y << " minimum=" << minimum.x << ',' << minimum.y << '\n'
		  << std::flush;
	manager->GetWindow()->SetClientSize(minimum);
	Ready(*manager->GetWindow());
	for (auto name : {"currentImport", "currentClean", "currentNew", "currentDelete", "storageNew", "storageDelete", "currentSort", "storageSort", "close", "help"})
		Geometry(*manager->GetWindow(), manager->GetButton(name)->GetBoundsComposition());
	smoke::CaptureAllocation(*manager->GetWindow(), "style-manager-minimum.bmp");
	manager->GetWindow()->SetClientSize(fitted);
	Ready(*manager->GetWindow());
	Require(!manager->GetButton("catalogDelete")->GetEnabled(), "Last catalog can be deleted");
	Button("help");
	Require(help_calls == 1, "Help button did not route page action");
	Button("catalogNew");
	auto *prompt = manager->GetPromptWindow();
	Require(!owner->GetEnabled() && manager->IsBlockingOwner(), "Catalog prompt did not block owner like wx modal child");
	Ready(*prompt);
	Text(*prompt, manager->GetCatalogNameEditor(), L"Review:set");
	smoke::CaptureAllocation(*prompt, "style-manager-new-catalog.bmp");
	Prompt(true);
	Require(owner->GetEnabled() && !manager->IsBlockingOwner(), "Catalog prompt did not restore modeless owner");
	Require(document.StyleManagerCatalog() == "Review_set" && services->warnings == std::vector<std::string>{"Invalid characters"}, "Catalog invalid characters were not normalized/warned");
	Require(manager->GetStorageList()->GetItems().Count() == 0 && !document.IsModified() && !document.CanUndo(), "New catalog changed script history or seeded unwanted styles");
	Button("catalogNew");
	prompt = manager->GetPromptWindow();
	Ready(*prompt);
	Text(*prompt, manager->GetCatalogNameEditor(), L"review_SET");
	Prompt(true);
	Require(services->errors == std::vector<std::string>{"Catalog name conflict"} && AssStyleStorage::GetCatalogs().size() == 2, "Case-insensitive catalog collision was not refused");
	Item(*manager->GetWindow(), manager->GetCurrentList(), 1);
	Key(*manager->GetWindow(), L"!KeyPress:Shift+Down");
	Require(!manager->GetButton("currentEdit")->GetEnabled() && manager->GetButton("currentTransfer")->GetEnabled(), "Multiselect current button states are wrong");
	auto revision = document.Revision();
	Button("currentTransfer");
	Require(document.Revision() == revision && manager->GetStorageList()->GetItems().Count() == 2, "Copy to storage modified script or missed multiselect");
	Item(*manager->GetWindow(), manager->GetStorageList(), 0);
	Key(*manager->GetWindow(), L"!KeyPress:Shift+Down");
	services->answers = {agi::InteractionResult::No, agi::InteractionResult::Yes};
	Button("storageTransfer");
	Require(services->answers.empty() && document.Revision() == revision + 1 && document.StyleManagerStyles()[1].fontsize == 30 && document.StyleManagerStyles()[3].name == "*Alias" && document.StyleManagerStyles()[3].fontsize == 32, "Transfer duplicate confirmations did not retain rejected/replace accepted definitions");
	Bookmark();
	Require(Lines(document) == baseline, "Transfer modified dialogue data");
	auto transfer = Styles(document);
	Require(document.Undo() && Styles(document) == original_styles && !document.CanUndo(), "One transfer Undo did not restore entire ordered styles");
	Bookmark();
	Require(document.Redo() && Styles(document) == transfer, "Transfer Redo lost accepted definitions");
	report << "PASS StyleManagerCatalogTransferDuplicatesAndHistory\n"
		   << std::flush;
	Later([this] { Storage(); });
}
void Scenario::Storage() {
	auto revision = document.Revision();
	auto before = Styles(document);
	Button("storageNew");
	Later([this, revision, before] {
		auto error_count = services->errors.size();
		EditorText("name", L"zEtA");
		EditorButton("apply");
		Require(services->errors.size() == error_count + 1 && manager->GetStyleEditor()->IsOpen() && manager->GetStorageList()->GetItems().Count() == 2 && document.Revision() == revision, "Nested editor conflict did not use the injected notification boundary without mutation");
		EditorText("name", L"Stored 新しい");
		EditorText("fontsize", L"72");
		EditorButton("apply");
		EditorText("fontsize", L"80");
		EditorButton("cancel", true);
		AssStyleStorage check;
		check.LoadCatalog("Review_set");
		Require(check.size() == 3 && check.back()->name == "Stored 新しい" && check.back()->fontsize == 72, "Storage Apply/Cancel leaked draft or missed persistent Apply");
		Item(*manager->GetWindow(), manager->GetStorageList(), 2);
		Button("storageCopy");
		Later([this, revision, before] {
			Require(manager->GetStyleEditor()->Draft().name == "Stored 新しい - Copy" && manager->GetStyleEditor()->Draft().fontsize == 72, "Storage Copy did not seed unique full style");
			EditorButton("accept", true);
			AssStyleStorage check;
			check.LoadCatalog("Review_set");
			Require(check.size() == 4, "Storage Copy did not publish once");
			Item(*manager->GetWindow(), manager->GetStorageList(), 3);
			services->answers = {agi::InteractionResult::No};
			Key(*manager->GetWindow(), L"!KeyPress:Delete");
			check.LoadCatalog("Review_set");
			Require(check.size() == 4, "Rejected storage delete still deleted");
			services->answers = {agi::InteractionResult::Yes};
			Key(*manager->GetWindow(), L"!KeyPress:Delete");
			check.LoadCatalog("Review_set");
			Require(check.size() == 3, "Native storage Delete missed selected style");
			Item(*manager->GetWindow(), manager->GetStorageList(), 0);
			Button("storageEdit");
			Later([this, revision, before] {
				EditorText("name", L"Store edited");
				EditorButton("accept", true);
				Item(*manager->GetWindow(), manager->GetStorageList(), 1);
				Button("storageUp");
				Button("storageBottom");
				Button("storageTop");
				Button("storageDown");
				services->answers = {agi::InteractionResult::No};
				Button("storageSort");
				services->answers = {agi::InteractionResult::Yes};
				Button("storageSort");
				AssStyleStorage check;
				check.LoadCatalog("Review_set");
				auto names = check.GetNames();
				Require(std::ranges::is_sorted(names) && std::ranges::find(names, "Store edited") != names.end(), "Storage reorder/sort/edit was not persisted");
				Require(document.Revision() == revision && Styles(document) == before && Lines(document) == baseline, "Storage operations changed script/history");
				Bookmark();
				smoke::CaptureAllocation(*manager->GetWindow(), "style-manager-storage.bmp");
				report << "PASS StyleManagerStorageNewEditCopyDeleteReorderAndSort\n"
					   << std::flush;
				Later([this] { Current(); });
			});
		});
	});
}
void Scenario::Current() {
	Ready(*manager->GetWindow());
	Item(*manager->GetWindow(), manager->GetCurrentList(), 0);
	Item(*manager->GetWindow(), manager->GetCurrentList(), 4, true);
	Require(!manager->GetButton("currentUp")->GetEnabled() && !manager->GetButton("currentDown")->GetEnabled() && !manager->GetButton("currentEdit")->GetEnabled(), "Noncontiguous selection enabled reorder/edit");
	auto revision = document.Revision();
	Button("currentUp");
	Require(document.Revision() == revision, "Disabled native reorder still changed script");
	Button("currentClean");
	auto *prompt = manager->GetPromptWindow();
	Ready(*prompt);
	std::ofstream("clean-actual.txt", std::ios::binary) << Narrow(manager->GetCleanPreview()->GetText());
	std::ofstream("clean-expected.txt", std::ios::binary) << document.StyleManagerCleanPreview();
	Require(Narrow(manager->GetCleanPreview()->GetText()) == NativeLines(document.StyleManagerCleanPreview()), "Clean preview differs from complete plan in native line endings");
	smoke::CaptureAllocation(*prompt, "style-manager-clean-readable.bmp");
	manager->GetCleanPreview()->SetFocused();
	Key(*prompt, L"!KeyPress:Ctrl+A");
	Key(*prompt, L"!KeyPress:Ctrl+C");
	Require(GetCurrentController()->ClipboardService()->ReadClipboard()->GetText() == manager->GetCleanPreview()->GetText(), "Copyable Clean preview escaped fake clipboard");
	smoke::CaptureAllocation(*prompt, "style-manager-clean-preview.bmp");
	Prompt(false);
	Require(document.Revision() == revision, "Cancel Clean changed script");
	auto before = Styles(document);
	auto lines = Lines(document);
	Button("currentClean");
	Prompt(true);
	auto cleaned = Styles(document);
	Require(document.Revision() == revision + 1 && cleaned.size() + 1 == before.size() && document.StyleManagerCleanPreview().empty(), "Clean did not apply existing plan once");
	Require(document.ReadOnlyFile()->Events.front().Style.get() == "Alias" && document.ReadOnlyFile()->Events.front().Text.get() == baseline.front().text, "Clean incorrectly rewrote strict reset tags or missed event reference");
	Bookmark();
	Require(document.Undo() && Styles(document) == before && Lines(document) == lines, "Clean Undo lost ordered definitions/references/identity");
	Bookmark();
	Require(document.Redo() && Styles(document) == cleaned, "Clean Redo did not restore plan");
	Item(*manager->GetWindow(), manager->GetCurrentList(), 1);
	Key(*manager->GetWindow(), L"!KeyPress:Shift+Down");
	Button("currentUp");
	Button("currentBottom");
	Button("currentTop");
	Button("currentDown");
	Button("currentSort");
	auto values = document.StyleManagerStyles();
	Require(std::ranges::is_sorted(values, {}, &AssStyle::name), "Current reorder/sort order is wrong");
	Bookmark();
	auto stable = Lines(document);
	Item(*manager->GetWindow(), manager->GetCurrentList(), Index("Zeta"));
	Button("currentCopy");
	Later([this, stable] {
		Require(manager->GetStyleEditor()->Draft().name == "Zeta - Copy" && manager->GetStyleEditor()->Draft().scalex == 112 && manager->GetStyleEditor()->Draft().Margin == std::array{7, 11, 15}, "Current Copy did not seed complete unique style");
		EditorButton("accept", true);
		Require(Index("Zeta - Copy") >= 0 && Lines(document) == stable, "Current Copy touched dialogue data");
		Bookmark();
		Button("currentNew");
		Later([this, stable] {
			EditorText("name", L"新スタイル");
			EditorText("fontsize", L"36");
			auto before = Styles(document);
			auto revision = document.Revision();
			NestedColor(ColorPickerAction::Cancel, L"&H203040&", 16);
			NestedColor(ColorPickerAction::Accept, L"&H44CC22&", 64);
			EditorButton("apply");
			auto colored = Styles(document);
			Require(document.Revision() == revision + 1 && document.StyleManagerStyles().at(Index("新スタイル")).primary == agi::Color(34, 204, 68, 64) && Lines(document) == stable, "Manager Apply did not publish nested color and style as one transaction");
			Bookmark();
			Require(document.Undo() && Styles(document) == before && Lines(document) == stable, "Nested color/style Apply Undo did not restore ordered script state");
			Bookmark();
			Require(document.Redo() && Styles(document) == colored && Lines(document) == stable, "Nested color/style Apply Redo lost color or dialogue state");
			Bookmark();
			EditorText("fontsize", L"92");
			EditorButton("cancel", true);
			Require(document.StyleManagerStyles().at(Index("新スタイル")).fontsize == 36, "Current New Cancel leaked unapplied size");
			Item(*manager->GetWindow(), manager->GetCurrentList(), Index("新スタイル"));
			services->answers = {agi::InteractionResult::Yes};
			Key(*manager->GetWindow(), L"!KeyPress:Delete");
			Require(Lines(document) == stable, "Current Delete silently repaired/replaced references");
			Bookmark();
			Item(*manager->GetWindow(), manager->GetCurrentList(), Index("Zeta"));
			Button("currentEdit");
			Later([this] {
				auto before = Styles(document);
				auto lines = Lines(document);
				auto revision = document.Revision();
				auto errors = services->errors.size();
				auto prompts = services->prompts.size();
				EditorText("name", L"*Alias");
				services->answers = {agi::InteractionResult::Cancel};
				EditorButton("apply");
				Require(services->errors.size() == errors + 1 && services->prompts.size() == prompts && services->answers.size() == 1 && document.Revision() == revision && Styles(document) == before && Lines(document) == lines && manager->GetStyleEditor()->IsOpen(), "Compatible script conflict did not notify before rename confirmation without mutation");
				EditorText("name", L"Renamed Zeta");
				services->answers = {agi::InteractionResult::Cancel};
				EditorButton("apply");
				Require(document.Revision() == revision && Styles(document) == before && manager->GetStyleEditor()->IsOpen(), "Rename Cancel applied or closed editor");
				services->answers = {agi::InteractionResult::No};
				EditorButton("accept", true);
				Require(document.ReadOnlyFile()->Events.begin()->Style.get() == "Alias" && Lines(document) == lines && Index("Renamed Zeta") >= 0, "Rename No changed references");
				Require(document.Undo() && Styles(document) == before, "Rename No undo failed");
				Item(*manager->GetWindow(), manager->GetCurrentList(), Index("Zeta"));
				DoubleCurrent(Index("Zeta"));
				Later([this] {
					auto lines = Lines(document);
					EditorText("name", L"Renamed Zeta");
					services->answers = {agi::InteractionResult::Yes};
					EditorButton("accept", true);
					auto after = Lines(document);
					Require(after[1].style == "Renamed Zeta" && after[1].text.find("\\rRenamed Zeta") != std::string::npos && after[0].id == lines[0].id && after[1].id == lines[1].id && after[2] == lines[2], "Rename Yes did not update exact references while preserving identities");
					Bookmark();
					Require(document.Undo() && Lines(document) == lines, "Rename Yes undo lost references/IDs");
					Require(document.Redo() && Lines(document) == after, "Rename Yes redo lost final references");
					Bookmark();
					report << "PASS StyleManagerCurrentCleanReorderNewCopyDeleteAndRename\n"
						   << std::flush;
					services->import_path = "manager-import.ass";
					Button("currentImport");
					Later([this] { Imported(); }, 300);
				});
			});
		});
	});
}
void Scenario::Imported() {
	Require(!manager->IsImporting() && manager->GetPromptWindow(), "Import did not reach actual multi-choice dialog");
	auto *prompt = manager->GetPromptWindow();
	Ready(*prompt);
	Require(manager->GetImportList()->GetItems().Count() == 2, "Import reader lost style definitions");
	Item(*prompt, manager->GetImportList(), 0);
	Key(*prompt, L"!KeyPress:Shift+Down");
	auto revision = document.Revision();
	auto count = document.StyleManagerStyles().size();
	services->answers = {agi::InteractionResult::No};
	Prompt(true);
	Require(document.Revision() == revision + 1 && document.StyleManagerStyles().size() == count + 1 && document.StyleManagerStyles().at(Index("Default")).fontsize == 24 && document.StyleManagerStyles().at(Index("Imported 日本語")).fontsize == 45, "Import reject/accept selection did not publish one transaction");
	Bookmark();
	Item(*manager->GetWindow(), manager->GetCurrentList(), Index("Default"));
	Key(*manager->GetWindow(), L"!KeyPress:Shift+Down");
	manager->GetCurrentList()->SetFocused();
	Key(*manager->GetWindow(), L"!KeyPress:Ctrl+C");
	auto clipboard = GetCurrentController()->ClipboardService()->ReadClipboard()->GetText();
	Require(clipboard.Length() > 0, "Style Ctrl+C copied no serialized styles");
	count = document.StyleManagerStyles().size();
	revision = document.Revision();
	Key(*manager->GetWindow(), L"!KeyPress:Ctrl+V");
	Require(document.StyleManagerStyles().size() == count + 2 && document.Revision() == revision + 1, "Style Ctrl+V did not uniquely paste selected style records once");
	Bookmark();
	std::ofstream("manager-fps.sub", std::ios::binary) << "\xEF\xBB\xBF{0}{25}frame-relative imported line\n";
	services->import_path = "manager-fps.sub";
	revision = document.Revision();
	Button("currentImport");
	Later([this, revision] {
		auto *choice = manager->GetImportChoiceDialog();
		Require(choice && choice->IsOpen() && manager->IsImporting(), "Format FPS import did not request owned single choice");
		auto *window = choice->GetWindow();
		Ready(*window);
		smoke::CaptureAllocation(*window, "style-manager-fps-choice.bmp");
		Click(*window, choice->GetCancelButton());
		DrainClose(*window);
		Later([this, revision] {
			Require(!manager->IsImporting() && manager->GetPromptWindow() && manager->GetImportList()->GetItems().Count() == 1 && manager->GetImportList()->GetItems().Get(0)->GetText() == L"Default" && document.Revision() == revision, "FPS cancel did not preserve wx default-style import offer");
			Prompt(false);
			Require(!manager->GetPromptWindow() && document.Revision() == revision, "Cancelling default-style import changed document");
			report << "PASS StyleManagerImportAndClipboardUseOwnedChoicesAndOneTransaction\n"
				   << std::flush;
			Finish();
		});
	},
		  300);
}
void Scenario::Finish() {
	Require(services->answers.empty() && runtime_errors.empty(), "Manager left confirmations or asynchronous errors");
	document.SaveAs("style-manager-final.ass");
	AssStyleStorage check;
	check.LoadCatalog("Review_set");
	check.Load(AssStyleStorage::GetCatalogPath("Review_set"));
	std::filesystem::copy_file(AssStyleStorage::GetCatalogPath("Review_set"), "style-manager-final.sty", std::filesystem::copy_options::overwrite_existing);
	smoke::CaptureAllocation(*manager->GetWindow(), "style-manager-final.bmp");
	services->answers = {agi::InteractionResult::No};
	Button("catalogDelete");
	Require(document.StyleManagerCatalog() == "Review_set", "Rejected catalog delete changed selection");
	services->answers = {agi::InteractionResult::Yes};
	Button("catalogDelete");
	Require(AssStyleStorage::GetCatalogs().size() == 1 && !manager->GetButton("catalogDelete")->GetEnabled(), "Catalog delete did not retain last catalog");
	auto *window = manager->GetWindow();
	Button("close");
	DrainClose(*window);
	Require(closed == 4 && !manager->IsOpen(), "Close callback/modal state was not completed exactly once per Manager instance");
	report << "PASS StyleManagerCatalogDeleteAndClosePreserveLastStorage\nSTATUS passed\n"
		   << std::flush;
	completed = true;
	owner->Close();
}
}
void GuiMain() {
	try {
		FakeClipboardService clipboard;
		GetNativeServiceSubstitution()->Substitute(&clipboard, false);
		auto restore = agi::make_scope_exit([&] { GetNativeServiceSubstitution()->Unsubstitute(&clipboard); });
		Require(GetCurrentController()->ClipboardService() == &clipboard, "Mandatory in-process clipboard identity was not installed before windows");
		Scenario scenario;
		scenario.Run();
	}
	catch (std::exception const& e) {
		std::ofstream("style-manager-result.txt", std::ios::app) << "STATUS failed\n"
																 << e.what() << '\n';
	}
	catch (agi::Exception const& e) {
		std::ofstream("style-manager-result.txt", std::ios::app) << "STATUS failed\n"
																 << e.GetMessage() << '\n';
	}
}
