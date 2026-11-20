#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style_storage.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/karaoke_copier_dialog.h"
#include "ui/gacui/keyboard_shortcuts.h"
#include "ui/gacui/ui_services.h"
#include "options.h"

#include "ui/gacui/subtitle_loader.h"

#include <libaegisub/hotkey.h>
#include <chrono>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using namespace aegisub::gacui;
using namespace aegisub::gacui::smoke;

std::string Narrow(WString const& value) {
	auto bytes = wtou8(value);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}

std::string Json(std::string_view value) {
	static constexpr char digits[] = "0123456789abcdef";
	std::string result = "\"";
	for (unsigned char byte : value) {
		switch (byte) {
			case '"': result += "\\\""; break;
			case '\\': result += "\\\\"; break;
			case '\n': result += "\\n"; break;
			case '\r': result += "\\r"; break;
			case '\t': result += "\\t"; break;
			default:
				if (byte < 0x20) {
					result += "\\u00";
					result += digits[byte >> 4];
					result += digits[byte & 15];
				}
				else
					result += static_cast<char>(byte);
		}
	}
	result += '"';
	return result;
}

class ObservedDialogs final : public FakeDialogService {
	GuiWindow *CreateMessageBoxDialog(Ptr<IMessageBoxDialogViewModel> model) override {
		message_model = model;
		message = FakeDialogService::CreateMessageBoxDialog(model);
		++created;
		std::vector<GuiGraphicsComposition *> pending{message->GetBoundsComposition()};
		GuiButton *ok = nullptr;
		while (!pending.empty()) {
			auto *node = pending.back();
			pending.pop_back();
			if (auto *button = dynamic_cast<GuiButton *>(node->GetAssociatedControl()); button && (button->GetText() == L"OK" || button->GetText() == L"Yes")) {

				ok = button;
			}
			for (auto *child : node->Children())
				pending.push_back(child);
		}
		Require(ok, "SDK notification did not construct a hosted decision control");
		ok->Clicked.AttachLambda([this](auto *, auto&) { ++ok_clicked; });
		auto *created_window = message;
		int const number = created;
		message->GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([this, created_window, number](auto *, GuiKeyEventArgs& args) {
			if (args.code != VKEY::KEY_F10 || args.ctrl || args.alt || args.shift || args.osSuper || args.handled)
				return;
			args.handled = true;
			try {
				auto path = "message-" + std::to_string(number) + ".bmp";
				CaptureWindow(*created_window, path);
				captures.push_back(path);
			}
			catch (...) {
				capture_error = FailureText(std::current_exception());
			}
		});
		message->WindowClosed.AttachLambda([this, created_window](auto *, auto&) {
			if (message == created_window)
				message = nullptr;
		});
		return message;
	}

	public:
	GuiWindow *message = nullptr;
	INativeWindow *message_owner = nullptr;
	Ptr<IMessageBoxDialogViewModel> message_model;
	bool request_active = false;
	int created = 0, returned = 0, ok_clicked = 0;
	std::vector<std::string> captures;
	std::string capture_error;
	MessageBoxButtonsOutput last_result = SelectOK;
	MessageBoxButtonsOutput ShowMessageBox(INativeWindow *window, WString const& text, WString const& title,
										   MessageBoxButtonsInput buttons, MessageBoxDefaultButton default_button, MessageBoxIcons icon,
										   MessageBoxModalOptions modal) override {
		request_active = true;
		message_owner = window;
		auto finish = agi::make_scope_exit([this] { request_active = false; ++returned; });
		last_result = FakeDialogService::ShowMessageBox(window, text, title, buttons, default_button, icon, modal);
		return last_result;
	}
};

class KaraokeCopierDialogsPlugin : public Object, public IGuiPlugin {
	public:
	inline static KaraokeCopierDialogsPlugin *instance = nullptr;
	ObservedDialogs dialogs;
	GUI_PLUGIN_NAME(Custom_KaraokeCopierDialogsPlugin) {
		GUI_PLUGIN_DEPEND(Custom_AutomationFixturePlugin);
	}
	void Load(bool, bool) override {
		instance = this;
		GetNativeServiceSubstitution()->Substitute(&dialogs, false);
	}
	void Unload(bool, bool) override { GetNativeServiceSubstitution()->Unsubstitute(&dialogs); }
};
GUI_REGISTER_PLUGIN(KaraokeCopierDialogsPlugin)

class FixtureFiles final : public agi::FileDialogService {
	public:
	agi::fs::path selection;
	int open_requests = 0;
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const& request) override {
		Require(request.title == "Open ASS / SSA / SRT / TTXT / TXT / MicroDVD / Matroska subtitles",
				"Reload did not use the production subtitle file request title");
		Require(request.wildcard == "Subtitle files (*.ass;*.ssa;*.srt;*.ttxt;*.txt;*.sub;*.mkv;*.mka;*.mks)"
									"|*.ass;*.ssa;*.srt;*.ttxt;*.txt;*.sub;*.mkv;*.mka;*.mks",
				"Reload did not use the exact supported subtitle filter");
		Require(request.must_exist, "Reload did not require an existing subtitle file");
		++open_requests;
		return std::exchange(selection, {});
	}
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override { return {}; }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override { return {}; }
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override { return {}; }
};

class Fixture final : public INativeControllerListener {
	std::string error, last_observation;
	MainQueue queue{[this](auto const& e) { error = FailureText(e); }};
	AppRuntime runtime;
	agi::ui::UiActivationScope owner_activation;
	SubtitleDocument document;
	SubtitleLoader loader;
	std::shared_ptr<FixtureFiles> files = std::make_shared<FixtureFiles>();
	GuiWindow owner{theme::ThemeName::Window};
	std::unique_ptr<EditorWindow> editor;
	std::map<std::string, GuiButton *> commands;
	bool running = false;
	int next_click_count = 0, next_before = -1, next_after = -1;
	int sequence = 0, generations = 0, captures = 0, open_attempts = 0, key_release_sequence = 0;
	void CaptureKey(GuiWindow& window) {
		window.GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([this, &window](auto *, GuiKeyEventArgs& args) {
			++key_release_sequence;
			if (args.code != VKEY::KEY_F10 || args.ctrl || args.alt || args.shift || args.osSuper || args.handled)
				return;
			args.handled = true;
			try {
				CaptureWindow(window, "karaoke-copier-" + std::to_string(++captures) + ".bmp");
			}
			catch (...) {
				error = FailureText(std::current_exception());
			}
		});
	}
	void Observe() {
		Require(error.empty(), error.c_str());
		auto *dialog = editor->GetKaraokeCopierDialog();
		bool open = dialog && dialog->IsOpen();
		auto& dialogs = KaraokeCopierDialogsPlugin::instance->dialogs;
		bool message = dialogs.message && dialogs.message->GetOpening();
		std::string message_focus;
		if (message) {
			auto *focus = dialogs.message->GetGraphicsHost()->GetFocusedComposition();
			for (auto *control = focus ? focus->GetRelatedControl() : nullptr; control; control = control->GetParent())
				if (auto *button = dynamic_cast<GuiButton *>(control)) {
					message_focus = Narrow(button->GetText());
					break;
				}
		}
		std::ostringstream out;
		out << R"({"open":)" << (open ? "true" : "false") << R"(,"message":)" << (message ? "true" : "false")
			<< R"(,"generation":)" << generations << R"(,"captures":)" << captures
			<< R"(,"open_attempts":)" << open_attempts
			<< R"(,"key_release_sequence":)" << key_release_sequence
			<< R"(,"draft":)" << (editor->HasDraft() ? "true" : "false")
			<< R"(,"copier_enabled":)" << (editor->QueryCommand("tool/time/kanji").enabled ? "true" : "false")
			<< R"(,"owner_start":)" << Json(Narrow(editor->GetStartEditor()->GetText()))
			<< R"(,"owner_end":)" << Json(Narrow(editor->GetEndEditor()->GetText()))
			<< R"(,"owner_enabled":)" << (owner.GetEnabled() ? "true" : "false")
			<< R"(,"loading":)" << (loader.IsLoading() ? "true" : "false")
			<< R"(,"file_open_requests":)" << files->open_requests
			<< R"(,"message_created":)" << dialogs.created << R"(,"message_returned":)" << dialogs.returned
			<< R"(,"message_request_active":)" << (dialogs.request_active ? "true" : "false")
			<< R"(,"message_last_result":)" << static_cast<int>(dialogs.last_result)
			<< R"(,"message_title":)" << Json(dialogs.message_model ? Narrow(dialogs.message_model->GetTitle()) : "")
			<< R"(,"message_text":)" << Json(dialogs.message_model ? Narrow(dialogs.message_model->GetText()) : "")
			<< R"(,"message_icon":)" << (dialogs.message_model ? static_cast<int>(dialogs.message_model->GetIcon()) : -1)
			<< R"(,"message_default_result":)" << (dialogs.message_model && dialogs.message_model->GetDefaultButton() ? static_cast<int>(dialogs.message_model->GetDefaultButton()->GetButton()) : -1)
			<< R"(,"message_owner_is_copier":)" << (dialog && dialogs.message_owner == dialog->GetWindow()->GetNativeWindow() ? "true" : "false")
			<< R"(,"message_owner_is_editor":)" << (dialogs.message_owner == owner.GetNativeWindow() ? "true" : "false")
			<< R"(,"message_focused_button":)" << Json(message_focus)
			<< R"(,"next_click_count":)" << next_click_count
			<< R"(,"next_before":)" << next_before << R"(,"next_after":)" << next_after
			<< R"(,"next_enabled":)" << (editor->QueryCommand("grid/line/next/create").enabled ? "true" : "false")
			<< R"(,"revision":)" << document.Revision() << R"(,"can_undo":)" << (document.CanUndo() ? "true" : "false")
			<< R"(,"can_redo":)" << (document.CanRedo() ? "true" : "false") << R"(,"modified":)" << (document.IsModified() ? "true" : "false")
			<< R"(,"active":)" << document.ActiveRow() << R"(,"anchor":)" << document.AnchorRow() << R"(,"selected":[)";
		bool first = true;
		for (auto row : document.SelectedRows()) {
			if (!first)
				out << ',';
			first = false;
			out << row;
		}
		auto caret = document.TextSelection();
		out << R"(],"caret":[)" << caret.insertion_point << ',' << caret.selection_start << ',' << caret.selection_end << R"(],"events":[)";
		first = true;
		for (auto const& line : document.ReadOnlyFile()->Events) {
			if (!first)
				out << ',';
			first = false;
			out << Json(line.GetEntryData());
		}
		out << R"(],"fields":{)";
		if (open) {
			auto state = dialog->Observe();
			std::string focused_control;
			for (auto name : {"sourceText", "targetText", "start", "link", "unlink", "skipSource", "skipTarget", "previous", "accept", "close"})
				if (IsBodyEditorFocused(*dialog->GetWindow(), dialog->GetControl(name))) {
					focused_control = name;
					break;
				}
			out << R"("source_row":)" << state.source_row << R"(,"target_row":)" << state.target_row
				<< R"(,"source_remaining":)" << state.source_remaining << R"(,"target_remaining":)" << state.target_remaining
				<< R"(,"source_selected":)" << state.source_selected << R"(,"target_selected":)" << state.target_selected
				<< R"(,"groups":)" << state.groups << R"(,"stages":)" << state.stages << R"(,"output":)" << Json(state.output)
				<< R"(,"interpolate":)" << (static_cast<GuiSelectableButton *>(dialog->GetControl("interpolate"))->GetSelected() ? "true" : "false");
			out << R"(,"target_focused":)" << (IsBodyEditorFocused(*dialog->GetWindow(), dialog->GetControl("targetText")) ? "true" : "false");
			out << R"(,"focused_control":)" << Json(focused_control);
			for (auto name : {"start", "link", "unlink", "skipSource", "skipTarget", "previous", "accept", "close"})
				out << ',' << Json(std::string(name) + "Enabled") << ':' << (dialog->GetControl(name)->GetEnabled() ? "true" : "false");
			for (auto name : {"sourceText", "targetText", "linkedText"})
				out << ',' << Json(name) << ':' << Json(Narrow(dialog->GetControl(name)->GetText()));
			for (auto name : {"sourceStyle", "targetStyle"})
				out << ',' << Json(name) << ':' << static_cast<GuiComboBoxListControl *>(dialog->GetControl(name))->GetSelectedIndex();
			for (auto name : {"sourceText", "targetText"}) {
				auto *text = static_cast<GuiSinglelineTextBox *>(dialog->GetControl(name));
				out << ',' << Json(std::string(name) + "Selection") << ":[" << text->GetCaretBegin().column << ',' << text->GetCaretEnd().column << ']';
			}
		}
		out << R"(},"targets":{)";
		first = true;
		bool geometry = true;
		auto emit = [&](std::string const& name, GuiWindow& window, GuiGraphicsComposition *node) {
			auto bounds = node->GetGlobalBounds();
			auto client = window.GetClientSize();
			geometry &= bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 <= client.x && bounds.y2 <= client.y;
			if (!first)
				out << ',';
			first = false;
			out << Json(name) << R"(:{"window_id":)" << Json(Narrow(u64tow(static_cast<vuint64_t>(reinterpret_cast<std::uintptr_t>(window.GetNativeWindow())))))
				<< R"(,"window_title":)" << Json(Narrow(window.GetText())) << R"(,"center":[)" << (bounds.x1 + bounds.x2) / 2 << ',' << (bounds.y1 + bounds.y2) / 2 << R"(],"bounds":{"x1":)" << bounds.x1 << R"(,"y1":)" << bounds.y1 << R"(,"x2":)" << bounds.x2 << R"(,"y2":)" << bounds.y2 << "}}";
		};
		if (message) {
			std::vector<GuiGraphicsComposition *> pending{dialogs.message->GetBoundsComposition()};
			while (!pending.empty()) {
				auto *node = pending.back();
				pending.pop_back();
				if (auto *button = dynamic_cast<GuiButton *>(node->GetAssociatedControl()); button && (button->GetText() == L"OK" || button->GetText() == L"Yes" || button->GetText() == L"No"))
					emit("message_" + Narrow(button->GetText()), *dialogs.message, button->GetBoundsComposition());
				for (auto *child : node->Children())
					pending.push_back(child);
			}
		}
		else if (open) {
			for (auto name : {"sourceStyle", "targetStyle", "sourceText", "targetText", "interpolate", "start", "link", "unlink", "skipSource", "skipTarget", "previous", "accept", "close", "help"})
				emit(name, *dialog->GetWindow(), dialog->GetControl(name)->GetBoundsComposition());
		}
		else {
			for (auto const& [name, button] : commands)
				emit(name, owner, button->GetBoundsComposition());
			emit("owner_start", owner, editor->GetStartEditor()->GetBoundsComposition());
			emit("owner_end", owner, editor->GetEndEditor()->GetBoundsComposition());
		}
		out << R"(},"geometry_ready":)" << (geometry ? "true" : "false") << '}';
		if (out.str() != last_observation) {
			last_observation = out.str();
			PublishObservation(sequence++, last_observation);
		}
	}
	void Open() {
		++open_attempts;
		bool enabled = editor->QueryCommand("tool/time/kanji").enabled;
		editor->ExecuteCommand("tool/time/kanji");
		auto *dialog = editor->GetKaraokeCopierDialog();
		if (!enabled) {
			Require(!dialog || !dialog->IsOpen(), "Blocked production Copier command unexpectedly opened a dialog");
			return;
		}
		Require(dialog && dialog->IsOpen(), "Production Karaoke Copier command failed");
		++generations;
		CaptureKey(*dialog->GetWindow());
		dialog->GetWindow()->GetBoundsComposition()->GetEventReceiver()->keyDown.AttachLambda([this](auto *, GuiKeyEventArgs& args) {
			if (args.code == VKEY::KEY_F9 && !args.ctrl && !args.alt && !args.shift && !args.osSuper) {
				args.handled = true;
				document.ApplyMetadata({.actor = std::string("External mutation")});
			}
		});
	}

	public:
	void GlobalTimer() override {
		if (!running)
			return;
		try {
			Observe();
		}
		catch (...) {
			error = FailureText(std::current_exception());
			std::ofstream("fixture-result.txt") << "STATUS failed\n"
												<< error;
		}
	}
	void Run() {
		std::filesystem::create_directories("profile/user");
		std::filesystem::create_directories("profile/local");
		AppRuntimeInitOptions options;
		options.shell_mode = RuntimeShellMode::Gui;
		options.path_overrides.user_directory = std::make_shared<agi::fs::path>(std::filesystem::current_path() / "profile/user");
		options.path_overrides.local_directory = std::make_shared<agi::fs::path>(std::filesystem::current_path() / "profile/local");
		options.path_overrides.allow_portable_config = false;
		options.main_queue_hooks = queue.Hooks();
		options.ui_timer_host = CreateUiTimerHost([this](auto const& failure) { error = FailureText(failure); });
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string failure;
		Require(runtime.Initialize(std::move(options), failure), failure.c_str());
		document.Load("input.ass");
		document.SelectMouse(0);
		document.SelectMouse(5, {.ctrl = true});
		document.SetTextSelection({.insertion_point = 2, .selection_start = 1, .selection_end = 2});
		owner.SetText(L"Automation karaoke copier owner");
		owner.SetClientSize(Size(1100, 850));
		editor = std::make_unique<EditorWindow>(owner, document, loader, files, CreateInteractionSink(owner, owner_activation.GetLifetime()), [this](auto const& failure) { error = FailureText(failure); });
		editor->GetTextEditor()->SetCaret(TextPos(0, 1), TextPos(0, 2));
		int x = 10;
		for (auto name : {"open", "undo", "redo", "reload", "empty", "finish", "next"}) {
			auto *button = new GuiButton(theme::ThemeName::Button);
			button->SetText(Wide(name));
			button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(x, 810), Size(110, 32)));
			x += 120;
			owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
			commands[name] = button;
		}
		commands["open"]->Clicked.AttachLambda([this](auto *, auto&) { Open(); });
		commands["undo"]->Clicked.AttachLambda([this](auto *, auto&) { editor->ExecuteCommand("edit/undo"); });
		commands["redo"]->Clicked.AttachLambda([this](auto *, auto&) { editor->ExecuteCommand("edit/redo"); });
		commands["next"]->Clicked.AttachLambda([this](auto *, auto&) {
			++next_click_count;
			next_before = document.ActiveRow();
			editor->ExecuteCommand("grid/line/next/create");
			next_after = document.ActiveRow();
		});
		commands["reload"]->Clicked.AttachLambda([this](auto *, auto&) { files->selection = "input.ass"; editor->ExecuteCommand("subtitle/open"); });
		commands["empty"]->Clicked.AttachLambda([this](auto *, auto&) { files->selection = "empty.ass"; editor->ExecuteCommand("subtitle/open"); });
		commands["finish"]->Clicked.AttachLambda([this](auto *, auto&) { document.SaveAs("final.ass"); owner.Close(); });
		CaptureKey(owner);
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) { running=false; editor.reset(); owner_activation.Deactivate(); loader.CancelAndWait(); queue.Flush(); });
		GetCurrentController()->CallbackService()->InstallListener(this);
		auto cleanup = agi::make_scope_exit([this] { running=false; GetCurrentController()->CallbackService()->UninstallListener(this); });
		running = true;
		GetApplication()->Run(&owner);
		queue.Flush();
		Require(error.empty(), error.c_str());
		std::ofstream("state.json") << last_observation;
		runtime.Shutdown();
		std::ofstream("fixture-result.txt") << "STATUS passed\nnormal_exit=true\n";
	}
};
}
void GuiMain() {
	try {
		RequireIsolatedKeyDesktop();
		auto *plugin = AutomationFixturePlugin::instance;
		Require(plugin && KaraokeCopierDialogsPlugin::instance && GetCurrentController()->AutomationService() == &plugin->automation && GetCurrentController()->ClipboardService() == &plugin->clipboard, "Owned copier automation/clipboard identity mismatch");
		std::ifstream settings("transport.txt");
		std::string mode;
		int port = 0;
		settings >> mode >> port;
		Require(mode == "http", "Karaoke Copier production boundary requires HTTP");
		bool started = false;
		auto stop = agi::make_scope_exit([&] { if(started) windows::StopWindowsHttpAutomationService(); });
		windows::StartWindowsHttpAutomationService(L"Automation/AegisubColourFixture", port);
		started = true;
		Fixture fixture;
		fixture.Run();
	}
	catch (...) {
		std::ofstream("fixture-result.txt", std::ios::app) << "STATUS failed\n"
														   << FailureText(std::current_exception()) << '\n';
	}
}
