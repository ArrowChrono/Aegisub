#include "gacui_owned_io.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "options.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/keyboard_shortcuts.h"
#include "ui/gacui/paste_over_dialog.h"
#include "ui/gacui/row_clipboard.h"
#include "ui/gacui/subtitle_grid.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui_services.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/hotkey.h>
#include <libaegisub/scope_exit.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace aegisub::gacui;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
void Require(bool value, std::string_view why) {
	if (!value)
		throw std::runtime_error(std::string(why));
}
std::string Describe(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& e) {
		return e.GetMessage();
	}
	catch (std::exception const& e) {
		return e.what();
	}
	catch (...) {
		return "Unexpected hotkey exception";
	}
}
std::string FromGac(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
struct Row {
	int id, start, end;
	std::string text;
	bool operator==(Row const&) const = default;
};
std::vector<Row> Rows(SubtitleDocument const& doc) {
	std::vector<Row> result;
	if (auto *file = doc.ReadOnlyFile())
		for (auto const& line : file->Events)
			result.push_back({.id = line.Id, .start = line.Start.GetMillisecond(), .end = line.End.GetMillisecond(), .text = line.Text.get()});
	return result;
}
class MainQueue {
	std::mutex mutex;
	std::condition_variable changed;
	std::deque<agi::dispatch::Thunk> pending;
	std::thread::id ui_thread = std::this_thread::get_id();

	public:
	AppRuntimeMainQueueHooks Hooks() {
		return {
			.invoke_main = [this](agi::dispatch::Thunk task) {
				{
					std::scoped_lock lock(mutex);
					pending.push_back(std::move(task));
				}
				changed.notify_all(); },
			.is_main_thread = [this] { return std::this_thread::get_id() == ui_thread; },
			.flush_main_jobs = [this] { return Flush(); }};
	}
	std::size_t Flush() {
		std::deque<agi::dispatch::Thunk> ready;
		{
			std::scoped_lock lock(mutex);
			ready.swap(pending);
		}
		for (auto& task : ready) {
			task();
		}
		return ready.size();
	}
	template <class Predicate>
	void Until(Predicate&& done) {
		auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
		while (!done()) {
			agi::dispatch::Thunk task;
			{
				std::unique_lock lock(mutex);
				Require(changed.wait_until(lock, deadline, [&] { return !pending.empty(); }), "Timed out waiting for an subtitle state transition");
				task = std::move(pending.front());
				pending.pop_front();
			}
			task();
			Require(std::chrono::steady_clock::now() < deadline, "Subtitle callbacks exceeded their total wait deadline");
		}
	}
};

class Clipboard final : public RowClipboard {
	public:
	int reads = 0, writes = 0;
	aegisub::subtitle_clipboard::Data data{.text = "pasted", .exact = {}, .folds = {}};
	aegisub::subtitle_clipboard::Data Read() override {
		++reads;
		return data;
	}
	void Write(aegisub::subtitle_clipboard::Data const& value) override {
		++writes;
		data = value;
	}
};
class Dialogs final : public agi::FileDialogService, public agi::InteractionSink {
	public:
	agi::fs::path open = "hotkey.ass", save = "hotkey-saved.ass";
	int opens = 0, saves = 0, prompts = 0;
	std::deque<agi::InteractionResult> decisions;
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const&) override {
		++opens;
		return open;
	}
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override { throw std::runtime_error("Unexpected multi-open"); }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override {
		++saves;
		return save;
	}
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override { throw std::runtime_error("Unexpected directory prompt"); }
	agi::InteractionResult Request(agi::InteractionRequest const&) override {
		++prompts;
		Require(!decisions.empty(), "Unexpected hotkey confirmation");
		auto result = decisions.front();
		decisions.pop_front();
		return result;
	}
};
constexpr auto UserMap = R"({
 "Default":{
  "subtitle/new":["F6"],"subtitle/open":["Ctrl-O"],"subtitle/save/as":["F9"],
  "edit/line/copy":["Ctrl-C"],"edit/line/cut":["Ctrl-X"],"edit/line/paste":["Ctrl-V"],
  "edit/line/delete":["Ctrl-Delete"],"edit/line/duplicate":["F7"],
  "subtitle/insert/before":["F8"],"edit/undo":["Ctrl-Z"],"edit/redo":["Ctrl-Y"],
  "unsupported/host-command":["F10"]},
 "Subtitle Grid":{"edit/line/duplicate":["F8"]},
 "Subtitle Edit Box":{"subtitle/new":["F8"]},
 "Always":{"edit/line/delete":["F8"]},
 "GacUI":{"gacui/edit/apply":["Ctrl-Enter"],"edit/redo":["Ctrl-Shift-Z"],"subtitle/new":["F10","F11"]}
})";
void Fixtures() {
	std::ofstream("hotkeys.json") << UserMap;
	std::ofstream("hotkey.ass") << R"([Script Info]
Title: Hotkey fixture
ScriptType: v4.00+
[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,one 字幕
Dialogue: 0,0:00:03.00,0:00:04.00,Default,,0,0,0,,two
Dialogue: 0,0:00:05.00,0:00:06.00,Default,,0,0,0,,three
)";
}
class PreviousManager final : public GuiShortcutKeyManager {
	public:
	int calls = 0;
	bool Execute(NativeWindowKeyInfo const& info) override {
		if (info.code == VKEY::KEY_F1) {
			++calls;
			return true;
		}
		return GuiShortcutKeyManager::Execute(info);
	}
};
class HotkeySmoke {
	std::ofstream report{"hotkey-result.txt"};
	MainQueue queue;
	AppRuntime runtime;
	SubtitleDocument document;
	SubtitleLoader loader;
	std::shared_ptr<Dialogs> dialogs = std::make_shared<Dialogs>();
	std::shared_ptr<Clipboard> clipboard = std::make_shared<Clipboard>();
	std::shared_ptr<agi::hotkey::Hotkey> hotkeys;
	std::unique_ptr<GuiWindow> window;
	std::unique_ptr<EditorWindow> editor;
	std::unique_ptr<smoke::OwnedKeyIo> io;
	PreviousManager *previous = nullptr;
	std::vector<std::string> errors;
	std::string failure;
	bool completed = false;
	void Pass(char const *name) { report << "PASS " << name << '\n'
										 << std::flush; }
	void Focus(GuiControl *control) {
		if (!control) {
			window->GetGraphicsHost()->ClearFocus();
			Require(window->GetGraphicsHost()->GetFocusedComposition() == nullptr, "Cannot clear framework focus");
			return;
		}
		auto *composition = control->GetFocusableComposition();
		if (control && !composition)
			composition = control->GetBoundsComposition();
		Require(window->GetGraphicsHost()->SetFocus(composition), "Cannot set isolated framework focus");
	}
	void GridFocus() {
		Focus(editor->GetGrid());
		Require(GetKeyboardFocus(*window, editor->GetGrid()) == KeyboardFocus::Grid, "Grid focus was misclassified");
	}
	void Key(wchar_t const *command) { io->Run(command); }
	bool Direct(VKEY key, bool ctrl = false, bool shift = false, bool alt = false, bool repeat = false) {
		return window->GetShortcutKeyManager()->Execute({.code = key, .ctrl = ctrl, .shift = shift, .alt = alt, .autoRepeatKeyDown = repeat});
	}
	static void Click(GuiButton *button) {
		GuiEventArgs event(button->GetBoundsComposition());
		button->BeforeClicked.Execute(event);
		button->Clicked.Execute(event);
		button->AfterClicked.Execute(event);
	}
	void Load() {
		if (document.IsModified() || editor->HasDraft())
			dialogs->decisions.push_back(agi::InteractionResult::No);
		Require(editor->ExecuteCommand("subtitle/open"), "Shared Open command is unknown");
		queue.Until([&] { return !loader.IsLoading(); });
		Require(document.RowCount() == 3 && !document.IsModified() && !document.CanUndo() && !editor->HasDraft(), "Fixture reload did not reset shared document");
	}
	void VisibleRows() {
		window->ForceCalculateSizeImmediately();
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		auto snapshot = editor->GetGrid()->DebugSnapshot();
		Require(snapshot.total_rows == document.RowCount() && snapshot.selected_rows == document.SelectedRows() && snapshot.active_row == document.ActiveRow() && !snapshot.visible_row_indices.empty(), "Hotkey left stale native grid state");
	}
	void ConfigAndOnce();
	void Contexts();
	void DisabledAndFocus();
	void TextInput();
	void Navigation();
	void ModalAndLifetime();

	public:
	~HotkeySmoke() {
		loader.CancelAndWait();
		io.reset();
		editor.reset();
		queue.Flush();
		window.reset();
		hotkeys.reset();
		runtime.Shutdown();
	}
	void Run();
};
void HotkeySmoke::ConfigAndOnce() {
	for (auto const& [key, expected] : std::array{
			 std::pair{VKEY::KEY_A, "A"}, std::pair{VKEY::KEY_9, "9"}, std::pair{VKEY::KEY_F24, "F24"}, std::pair{VKEY::KEY_ADD, "KP_Add"}, std::pair{VKEY::KEY_NUMPAD2, "KP_2"}, std::pair{VKEY::KEY_PRIOR, "PageUp"}, std::pair{VKEY::KEY_RETURN, "Enter"}, std::pair{VKEY::KEY_OEM_NEC_EQUAL, "KP_Equal"}})
		Require(KeyChord({.code = key}) == expected, "Named/keypad conversion did not match stored hotkey vocabulary");
	Require(KeyChord({.code = VKEY::KEY_A, .ctrl = true, .shift = true, .alt = true}) == "Ctrl-Alt-Shift-A", "Modifier order did not match stored config grammar");
	for (auto key : {VKEY::KEY_UNKNOWN, VKEY::KEY_CONTROL, VKEY::KEY_SHIFT, VKEY::KEY_MENU, VKEY::KEY_PROCESSKEY, VKEY::KEY_PACKET})
		Require(KeyChord({.code = key, .ctrl = true}).empty(), "Unsupported/IME/bare-modifier key became a command chord");
	Require(KeyChord({.code = VKEY::KEY_A, .osSuper = true}).empty(), "Unsupported Super modifier became an ordinary chord");
	// The active thread keyboard layout is external OS state. Pin the OEM
	// boundary to its independent OS character result without switching layouts.
	auto oem = MapVirtualKeyExW(static_cast<UINT>(VKEY::KEY_OEM_1), MAPVK_VK_TO_CHAR, GetKeyboardLayout(0));
	auto oem_chord = KeyChord({.code = VKEY::KEY_OEM_1, .ctrl = true});
	if (oem >= 33 && oem <= 126)
		Require(oem_chord == std::string("Ctrl-") + static_cast<char>(oem), "OEM hotkey lost the active layout's representable character");
	else
		Require(oem_chord.empty(), "Unrepresentable/dead OEM mapping fabricated a chord");
	auto defaults = LoadEditorHotkeys("missing-host-defaults.json", *config::opt);
	Require(defaults->ScanExact("GacUI", "Ctrl-Enter") == "gacui/edit/apply" && defaults->ScanExact("GacUI", "Ctrl-Shift-Z") == "edit/redo" && defaults->Scan("Default", "Ctrl-N", false) == "subtitle/new", "Fresh host defaults omitted explicit Apply/redo or shared New mapping");
	std::ofstream("no-gacui-hotkeys.json") << R"({"Default":{"subtitle/new":["F12"]}})";
	auto omitted = LoadEditorHotkeys("no-gacui-hotkeys.json", *config::opt);
	Require(omitted->ScanExact("GacUI", "Ctrl-Enter").empty() && omitted->ScanExact("GacUI", "Ctrl-Shift-Z").empty() && omitted->Scan("Default", "Ctrl-N", false).empty() && omitted->Scan("Default", "F12", false) == "subtitle/new", "Valid user file was implicitly overlaid with shared/host default aliases");
	document.Load("hotkey.ass");
	window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
	window->SetClientSize(Size(960, 700));
	Require(window->GetShortcutKeyManager() == nullptr, "Unexpected preinstalled test-window manager");
	previous = new PreviousManager;
	window->SetShortcutKeyManager(previous);
	hotkeys = std::shared_ptr<agi::hotkey::Hotkey>(LoadEditorHotkeys("hotkeys.json", *config::opt));
	editor = std::make_unique<EditorWindow>(*window, document, loader, dialogs, dialogs, [this](auto const& error) { errors.push_back(Describe(error)); }, nullptr, clipboard, hotkeys);
	io = std::make_unique<smoke::OwnedKeyIo>(*window);
	window->ShowDeactivated();
	window->ForceCalculateSizeImmediately();
	GridFocus();
	auto original = Rows(document);
	auto revision = document.Revision();
	Key(L"!KeyPress:F1");
	Require(previous->calls == 1, "Host shortcut adapter failed to delegate to its previous manager");
	Key(L"!KeyPress:Ctrl+N");
	Require(Rows(document) == original && document.Revision() == revision && dialogs->prompts == 0, "Authoritative user map retained omitted default Ctrl-N binding");
	Key(L"!KeyPress:F6");
	Require(document.RowCount() == 1 && document.Path().empty() && document.ActiveLine()->Id != original[0].id && !document.CanUndo(), "Custom JSON F6 did not invoke New");
	Load();
	GridFocus();
	original = Rows(document);
	revision = document.Revision();
	Key(L"!KeyDown:F7");
	auto duplicate = Rows(document);
	Require(duplicate.size() == 4 && duplicate[0] == original[0] && duplicate[1].id != original[0].id && duplicate[1].text == original[0].text && document.Revision() == revision + 1, "Real keydown did not duplicate once through shared history");
	Key(L"!KeyUp:F7");
	Require(Rows(document) == duplicate && document.Revision() == revision + 1, "Keyup executed the same command a second time");
	VisibleRows();
	Require(Direct(VKEY::KEY_F7, false, false, false, true) && Rows(document) == duplicate && document.Revision() == revision + 1, "Autorepeat executed a second destructive command");
	Key(L"!KeyPress:Ctrl+Z");
	Require(Rows(document) == original && !document.CanUndo() && !document.IsModified(), "One shortcut Undo did not undo exactly one duplicate");
	Key(L"!KeyPress:Ctrl+Shift+Z");
	Require(Rows(document) == duplicate && !document.CanRedo(), "GacUI explicit fallback redo binding did not use shared history");
	Load();
	Focus(editor->GetTextEditor());
	editor->GetTextEditor()->SetText(L"Committed hotkey body");
	Require(document.ActiveText() == "Committed hotkey body" && document.CanUndo() && !editor->HasDraft(), "Body did not reach shared history before CtrlEnter");
	Key(L"!KeyDown:Ctrl+Enter");
	auto committed = Rows(document);
	auto committed_revision = document.Revision();
	Require(document.ActiveText() == "Committed hotkey body" && !editor->HasDraft(), "CtrlEnter did not commit before its character phase");
	Key(L"!Type:\n");
	Key(L"!KeyUp:Ctrl+Enter");
	Require(Rows(document) == committed && document.Revision() == committed_revision && !editor->HasDraft() && FromGac(editor->GetTextEditor()->GetText()) == "Committed hotkey body", "CtrlEnter character/key-up phase inserted a newline or applied twice");
	Pass("HotkeysLoadAuthoritativeConfigAndDispatchKeyDownOnlyOnce");
}
void HotkeySmoke::Contexts() {
	Load();
	GridFocus();
	auto original = Rows(document);
	Key(L"!KeyPress:F8");
	Require(document.RowCount() == 4 && Rows(document)[0] == original[0] && Rows(document)[1].id != original[0].id && Rows(document)[1].text == original[0].text, "Grid context did not override Default insert-before binding");
	Load();
	Focus(editor->GetButton(EditorAction::Save));
	Require(GetKeyboardFocus(*window, editor->GetGrid()) == KeyboardFocus::Other, "Button focus misclassified");
	auto revision = document.Revision();
	Require(Direct(VKEY::KEY_F8) && document.RowCount() == 3 && document.Revision() == revision, "Default grid-only command executed outside grid");
	auto saves = dialogs->saves;
	Key(L"!KeyPress:F9");
	Require(dialogs->saves == saves + 1 && document.Path() == "hotkey-saved.ass" && !document.IsModified(), "Default fallback did not invoke SaveAs from ordinary button focus");
	Focus(editor->GetTextEditor());
	Key(L"!KeyPress:F8");
	Require(document.RowCount() == 1 && document.Path().empty(), "Edit-box context did not choose its explicit New binding");
	Load();
	GridFocus();
	OPT_SET("Audio/Medusa Timing Hotkeys")->SetBool(true);
	Key(L"!KeyPress:F8");
	Require(document.RowCount() == 2 && document.ActiveLine()->Text.get() == "two", "Enabled Always binding did not override Grid/Default");
	OPT_SET("Audio/Medusa Timing Hotkeys")->SetBool(false);
	Load();
	GridFocus();
	original = Rows(document);
	revision = document.Revision();
	Require(!Direct(VKEY::KEY_F10) && Rows(document) == original && document.Revision() == revision, "Unsupported shared match fell through to GacUI New");
	Key(L"!KeyPress:F10");
	Require(Rows(document) == original && document.Revision() == revision, "Unsupported native key mutated document");
	Key(L"!KeyPress:F11");
	Require(document.RowCount() == 1 && document.Path().empty(), "No shared match did not fall back to explicit GacUI context");
	Load();
	auto changed = hotkeys->GetHotkeyMap();
	changed.erase("subtitle/new");
	changed.emplace("subtitle/new", agi::hotkey::Combo("Default", "subtitle/new", "F12"));
	hotkeys->SetHotkeyMap(changed);
	GridFocus();
	original = Rows(document);
	Key(L"!KeyPress:F6");
	Require(Rows(document) == original, "Live registry remap retained old F6 command");
	Key(L"!KeyPress:F12");
	Require(document.RowCount() == 1 && document.Path().empty(), "Live registry remap did not apply its new chord");
	Pass("HotkeysRespectSharedContextAlwaysAndLiveRemapping");
}
void HotkeySmoke::DisabledAndFocus() {
	Load();
	auto original = Rows(document);
	auto revision = document.Revision();
	auto reads = clipboard->reads, writes = clipboard->writes;
	for (auto *control : std::array<GuiControl *, 4>{editor->GetTextEditor(), editor->GetStartEditor(), editor->GetEndEditor(), editor->GetButton(EditorAction::Save)}) {
		Focus(control);
		Require(Direct(VKEY::KEY_F7) && Rows(document) == original && document.Revision() == revision, "Grid-only duplicate executed in text/button focus");
	}
	Focus(nullptr);
	Require(Direct(VKEY::KEY_F7) && Rows(document) == original, "Grid-only command executed without focus");
	GridFocus();
	Require(Direct(VKEY::KEY_Z, true) && !document.CanUndo() && Rows(document) == original && document.Revision() == revision, "Disabled Undo added effects or was not consumed");
	editor->GetTextEditor()->SetText(L"live 字幕");
	Require(document.ActiveText() == "live 字幕" && !editor->HasDraft() && editor->GetButton(EditorAction::Duplicate)->GetEnabled(), "Live body left row commands blocked behind an Apply action");
	Require(Direct(VKEY::KEY_F7) && document.RowCount() == 4 && Rows(document)[0].text == "live 字幕" && Rows(document)[1].text == "live 字幕", "Live body did not permit the shared duplicate command");
	Load();
	original = Rows(document);
	revision = document.Revision();
	GridFocus();
	editor->GetStartEditor()->SetText(L"invalid hotkey time");
	Require(Direct(VKEY::KEY_F7) && Rows(document) == original && document.Revision() == revision && clipboard->reads == reads, "Timing-only draft allowed destructive shortcut");
	editor->ExecuteCommand("gacui/edit/discard");
	editor->ExecuteCommand("subtitle/open");
	Require(loader.IsLoading(), "Load guard has no pending callback");
	Require(Direct(VKEY::KEY_F7) && Direct(VKEY::KEY_V, true) && Rows(document) == original && document.Revision() == revision && clipboard->reads == reads, "Pending load shortcut changed rows or read clipboard");
	editor->ExecuteCommand("gacui/subtitle/cancel-load");
	loader.CancelAndWait();
	queue.Until([&] { return !loader.IsLoading(); });
	Require(Rows(document) == original && !document.CanUndo() && clipboard->reads == reads && clipboard->writes == writes, "Disabled/loading shortcuts changed history or transport");
	Pass("HotkeysConsumeDisabledCommandsAndRestrictRowEditsToGrid");
}
void HotkeySmoke::TextInput() {
	Load();
	auto original = Rows(document);
	auto revision = document.Revision();
	auto reads = clipboard->reads, writes = clipboard->writes;
	struct Input {
		VKEY key;
		wchar_t const *command;
		bool ctrl, shift, alt;
	};
	std::array inputs{
		Input{.key = VKEY::KEY_C, .command = L"!KeyPress:Ctrl+C", .ctrl = true, .shift = false, .alt = false}, Input{.key = VKEY::KEY_X, .command = L"!KeyPress:Ctrl+X", .ctrl = true, .shift = false, .alt = false}, Input{.key = VKEY::KEY_V, .command = L"!KeyPress:Ctrl+V", .ctrl = true, .shift = false, .alt = false},
		Input{.key = VKEY::KEY_A, .command = L"!KeyPress:Ctrl+A", .ctrl = true, .shift = false, .alt = false}, Input{.key = VKEY::KEY_V, .command = L"!KeyPress:Ctrl+Shift+V", .ctrl = true, .shift = true, .alt = false}, Input{.key = VKEY::KEY_DELETE, .command = L"!KeyPress:Ctrl+Delete", .ctrl = true, .shift = false, .alt = false},
		Input{.key = VKEY::KEY_LEFT, .command = L"!KeyPress:Shift+Left", .ctrl = false, .shift = true, .alt = false}, Input{.key = VKEY::KEY_A, .command = L"!KeyPress:A", .ctrl = false, .shift = false, .alt = false}, Input{.key = VKEY::KEY_A, .command = L"!KeyPress:Ctrl+Alt+A", .ctrl = true, .shift = false, .alt = true}, Input{.key = VKEY::KEY_INSERT, .command = L"!KeyPress:Shift+Insert", .ctrl = false, .shift = true, .alt = false}};
	auto *native_clipboard = GetCurrentController()->ClipboardService();
	Require(dynamic_cast<FakeClipboardService *>(native_clipboard), "Text input acceptance requires the installed in-process clipboard");
	for (auto *control : std::array<GuiControl *, 4>{editor->GetTextEditor(), editor->GetStartEditor(), editor->GetEndEditor(), editor->GetDurationEditor()}) {
		Focus(control);
		Require(GetKeyboardFocus(*window, editor->GetGrid()) == KeyboardFocus::Text, "Actual edit control focus was misclassified");
		auto text = control->GetText();
		for (auto const& input : inputs) {
			bool const paste = (input.ctrl && !input.shift && input.key == VKEY::KEY_V) ||
				(!input.ctrl && input.shift && input.key == VKEY::KEY_INSERT);
			if (control == editor->GetTextEditor() && paste)
				continue; // The body owns these gestures and normalizes multiline ASS input.
			bool const timing_clipboard = control != editor->GetTextEditor() &&
										  ((input.ctrl && (input.key == VKEY::KEY_C || input.key == VKEY::KEY_X || input.key == VKEY::KEY_V)) ||
										   (!input.ctrl && input.shift && input.key == VKEY::KEY_INSERT));
			if (timing_clipboard) {
				auto *time_control = dynamic_cast<GuiSinglelineTextBox *>(control);
				Require(time_control && text.Length() > 2, "Timing clipboard fixture is not a populated time field");
				time_control->SetCaret(TextPos(0, 1), TextPos(0, 2));
				auto begin = time_control->GetCaretBegin(), end = time_control->GetCaretEnd();
				auto writer = native_clipboard->WriteClipboard();
				Require(static_cast<bool>(writer), "In-process clipboard has no writer");
				writer->SetText(L"invalid timing paste");
				Require(writer->Submit(), "In-process clipboard rejected its fixture");
				Require(Direct(input.key, input.ctrl, input.shift, input.alt), "Timing clipboard shortcut was not consumed before native text editing");
				Key(input.command);
				auto expected = input.key == VKEY::KEY_C || input.key == VKEY::KEY_X ? text : vl::WString(L"invalid timing paste");
				Require(native_clipboard->ReadClipboard()->GetText() == expected && time_control->GetText() == text && time_control->GetCaretBegin() == begin && time_control->GetCaretEnd() == end,
						"Timing clipboard did not copy the whole field non-destructively or preserve invalid paste selection");
				Require(Rows(document) == original && document.Revision() == revision && clipboard->reads == reads && clipboard->writes == writes && !document.CanUndo() && !editor->HasDraft(),
						"Timing clipboard escaped into row clipboard, document history or a draft");
				continue;
			}
			Require(!Direct(input.key, input.ctrl, input.shift, input.alt), "Application shortcut manager consumed native text editing input");
			int reached = 0;
			auto *receiver = control->GetBoundsComposition()->GetEventReceiver();
			auto guard = receiver->previewKey.AttachLambda([&](GuiGraphicsComposition *, GuiKeyEventArgs& args) {if(args.code==input.key){++reached;args.handled=true;} });
			try {
				Key(input.command);
			}
			catch (...) {
				receiver->previewKey.Detach(guard);
				throw;
			}
			receiver->previewKey.Detach(guard);
			Require(reached == 2 && control->GetText() == text && Rows(document) == original && document.Revision() == revision && clipboard->reads == reads && clipboard->writes == writes, "Text input did not pass down/up intact or escaped into row clipboard/mutation");
		}
	}
	Require(!document.CanUndo() && !editor->HasDraft(), "Text routing sentinel created document history or draft");
	auto *body = editor->GetTextEditor();
	Focus(body);
	for (auto key : {L"!KeyPress:Ctrl+V", L"!KeyPress:Shift+Insert"}) {
		auto writer = native_clipboard->WriteClipboard();
		Require(static_cast<bool>(writer), "In-process clipboard has no writer");
		writer->SetText(L"first\r\nsecond");
		Require(writer->Submit(), "In-process clipboard rejected the body paste fixture");
		body->SetCaret(TextPos(0, 0), TextPos(0, body->GetText().Length()));
		auto expected = Rows(document);
		expected.at(static_cast<std::size_t>(document.ActiveRow())).text = "first\\Nsecond";
		Key(key);
		Require(Rows(document) == expected && document.CanUndo() && !editor->HasDraft() && clipboard->reads == reads && clipboard->writes == writes,
			"Body paste did not commit the expected ASS text or escaped into row clipboard");
		editor->Undo();
		Require(Rows(document) == original && !document.CanUndo(), "Body paste did not undo as one text transaction");
	}
	Pass("HotkeysPreserveNativeInputAndTimingClipboardContract");
}
void HotkeySmoke::Navigation() {
	Load();
	GridFocus();
	auto original = Rows(document);
	Key(L"!KeyPress:Down");
	Require(document.ActiveRow() == 1 && document.SelectedRows() == std::vector<int>{1} && Rows(document) == original && !document.CanUndo(), "Unbound grid Down no longer reaches native selection");
	Key(L"!KeyPress:Shift+Down");
	Require(document.ActiveRow() == 2 && document.SelectedRows() == std::vector<int>{1, 2}, "Shift navigation no longer extends native selection");
	Key(L"!KeyPress:Home");
	Require(document.ActiveRow() == 0 && document.SelectedRows() == std::vector<int>{0}, "Grid Home did not reset native selection");
	Require(!Direct(VKEY::KEY_DOWN, false, false, false, true), "Repeated native navigation was swallowed by command manager");
	VisibleRows();
	Key(L"!KeyPress:Ctrl+C");
	Require(clipboard->writes == 1 && clipboard->data.exact.find("one 字幕") != std::string::npos && !document.CanUndo(), "Grid copy did not use injected row clipboard");
	auto revision = document.Revision();
	Key(L"!KeyPress:Ctrl+Delete");
	Require(document.RowCount() == 2 && document.ActiveLine()->Text.get() == "two" && document.Revision() == revision + 1, "Grid delete did not execute exactly once");
	Key(L"!KeyPress:Ctrl+Z");
	Require(Rows(document) == original && !document.CanUndo(), "Grid delete shortcut did not use shared undo");
	Pass("HotkeysRetainGridNavigationAndSharedRowHistory");
}
void HotkeySmoke::ModalAndLifetime() {
	Load();
	GridFocus();
	clipboard->data = {.text = "replacement", .exact = {}, .folds = {}};
	auto original = Rows(document);
	auto revision = document.Revision();
	auto reads = clipboard->reads;
	Require(editor->ExecuteCommand("edit/line/paste/over"), "Paste Over command unknown");
	auto *dialog = editor->GetPasteOverDialog();
	Require(dialog && dialog->IsOpen() && !window->GetEnabled(), "Modal guard fixture is not native modal");
	Require(Direct(VKEY::KEY_F7) && editor->ExecuteCommand("edit/line/duplicate") && Rows(document) == original && document.Revision() == revision && clipboard->reads == reads + 1, "Modal keyboard/direct command bypassed shared execution guard");
	Click(dialog->GetButton(PasteOverAction::Cancel));
	auto handle = windows::GetWindowsForm(dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
	MSG message{};
	for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
		DispatchMessageW(&message);
	Require(dialog->IsOpen() && window->GetEnabled() && Direct(VKEY::KEY_F7) && Rows(document) == original && document.Revision() == revision, "Pending modal completion allowed destructive command");
	queue.Flush();
	Require(!dialog->IsOpen() && Rows(document) == original, "Cancelled chooser changed document");
	editor.reset();
	Require(window->GetShortcutKeyManager() == previous, "Keyboard adapter did not restore previous manager on teardown");
	Key(L"!KeyPress:F1");
	Require(previous->calls == 2, "Restored previous manager stopped receiving actual native keys");
	Key(L"!KeyPress:F7");
	Require(Rows(document) == original && document.Revision() == revision && clipboard->reads == reads + 1, "Destroyed editor still handled owned key IO");
	Pass("HotkeysRejectModalPendingAndDestroyedEditorCommands");
}
void HotkeySmoke::Run() {
	Require(static_cast<bool>(report), "Cannot create hotkey report");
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
	options.initialize_commands = false;
	options.initialize_ui_locale = false;
	options.register_automation_script_factory = false;
	options.warm_subtitles_provider_font_cache = false;
	options.register_export_filters = false;
	options.install_png_handler = false;
	std::string error;
	Require(runtime.Initialize(std::move(options), error), "Hotkey runtime failed: " + error);
	Fixtures();
	GuiWindow driver(theme::ThemeName::Window);
	driver.SetClientSize(Size(160, 100));
	GetApplication()->DelayExecuteInMainThread([&] {try{ConfigAndOnce();Contexts();DisabledAndFocus();TextInput();Navigation();ModalAndLifetime();Require(errors.empty()&&dialogs->decisions.empty(),"Hotkey smoke reported errors or left scripted choices");completed=true;}catch(...){failure=Describe(std::current_exception());loader.CancelAndWait();io.reset();editor.reset();}driver.Close(); }, 0);
	GetApplication()->Run(&driver);
	Require(failure.empty(), failure);
	Require(completed, "Hotkey smoke did not finish");
	report << "STATUS passed\n"
		   << std::flush;
}
}
void GuiMain() {
	try {
		FakeClipboardService clipboard;
		GetNativeServiceSubstitution()->Substitute(&clipboard, false);
		auto unsubstitute = agi::make_scope_exit([&] { GetNativeServiceSubstitution()->Unsubstitute(&clipboard); });
		Require(GetCurrentController()->ClipboardService() == &clipboard, "Mandatory in-process clipboard substitution was not installed");
		HotkeySmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("hotkey-result.txt", std::ios::app) << "STATUS failed\n"
														  << Describe(std::current_exception()) << '\n';
	}
}
