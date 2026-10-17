#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_info.h"
#include "ass_style_storage.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/subtitle_grid.h"
#include "ui/gacui/workspace_window.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/styling_assistant_dialog.h"
#include "ui/gacui/single_choice_dialog.h"
#include "ui/gacui/ui_services.h"
#include "options.h"

#include "ui/gacui/subtitle_loader.h"

#include <libaegisub/hotkey.h>
#include <chrono>
#include <string_view>
#include <vector>
#include <set>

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

class ObservedFiles final : public FakeDialogService {
	GuiWindow *CreateMessageBoxDialog(Ptr<IMessageBoxDialogViewModel> model) override {
		message_model = model;
		message = FakeDialogService::CreateMessageBoxDialog(model);
		++message_created;
		auto *created = message;
		message->WindowClosed.AttachLambda([this, created](auto *, auto&) { if(message==created) message=nullptr; });
		return message;
	}
	GuiWindow *CreateOpenFileDialog(Ptr<IFileDialogViewModel> model, WString const& initial_name) override {
		file_model = model;
		file_window = FakeDialogService::CreateOpenFileDialog(model, initial_name);
		auto *created = file_window;
		file_window->WindowClosed.AttachLambda([this, created](auto *, auto&) { if(file_window==created) file_window=nullptr; });
		return file_window;
	}

	public:
	GuiWindow *file_window = nullptr;
	Ptr<IFileDialogViewModel> file_model;
	GuiWindow *message = nullptr;
	Ptr<IMessageBoxDialogViewModel> message_model;
	bool message_request_active = false;
	int message_created = 0, message_returned = 0;
	MessageBoxButtonsOutput last_message_result = SelectOK;
	MessageBoxButtonsOutput ShowMessageBox(INativeWindow *window, WString const& text, WString const& title,
										   MessageBoxButtonsInput buttons, MessageBoxDefaultButton default_button, MessageBoxIcons icon, MessageBoxModalOptions modal) override {
		message_request_active = true;
		auto finish = agi::make_scope_exit([this] { message_request_active = false; ++message_returned; });
		last_message_result = FakeDialogService::ShowMessageBox(window, text, title, buttons, default_button, icon, modal);
		return last_message_result;
	}
};
class StylingFilesPlugin : public Object, public IGuiPlugin {
	public:
	inline static StylingFilesPlugin *instance = nullptr;
	ObservedFiles dialogs;
	GUI_PLUGIN_NAME(Custom_StylingFilesPlugin) { GUI_PLUGIN_DEPEND(Custom_AutomationFixturePlugin); }
	void Load(bool, bool) override {
		instance = this;
		GetNativeServiceSubstitution()->Substitute(&dialogs, false);
	}
	void Unload(bool, bool) override { GetNativeServiceSubstitution()->Unsubstitute(&dialogs); }
};
GUI_REGISTER_PLUGIN(StylingFilesPlugin)

class Fixture final : public INativeControllerListener {
	std::string error, last_observation;
	MainQueue queue{[this](auto const& e) { error = FailureText(e); }};
	AppRuntime runtime;
	agi::ui::UiActivationScope owner_activation;
	SubtitleDocument document;
	SubtitleLoader loader;
	GuiWindow owner{theme::ThemeName::Window};
	std::unique_ptr<WorkspaceWindow> workspace;
	EditorWindow *editor = nullptr;
	SingleChoiceDialog *observed_resolution_choice = nullptr;
	GuiWindow *observed_message = nullptr;
	bool running = false;
	int sequence = 0, generations = 0, captures = 0, key_releases = 0;

	std::map<std::string, GuiButton *> commands;
	std::vector<std::string> baseline;
	std::vector<std::string> Events() const {
		std::vector<std::string> v;
		for (auto const& line : document.ReadOnlyFile()->Events)
			v.push_back(line.GetEntryData());
		return v;
	}
	void Strings(std::ostream& o, std::vector<std::string> const& v) {
		o << '[';
		for (std::size_t i = 0; i < v.size(); ++i) {
			if (i)
				o << ',';
			o << Json(v[i]);
		}
		o << ']';
	}
	void Target(std::ostream& o, char const *name, GuiWindow& w, GuiGraphicsComposition *c) {
		auto b = c->GetGlobalBounds();
		o << Json(name) << R"(:{"window_title":)" << Json(Narrow(w.GetText())) << R"(,"kind":"control","center":[)" << (b.x1 + b.x2) / 2 << ',' << (b.y1 + b.y2) / 2 << R"(],"bounds":{"x1":)" << b.x1 << R"(,"y1":)" << b.y1 << R"(,"x2":)" << b.x2 << R"(,"y2":)" << b.y2 << "}}";
	}
	void CaptureKey(GuiWindow& w) {
		w.GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([this, &w](auto *, GuiKeyEventArgs& a) {
			++key_releases;
			if (a.code != VKEY::KEY_F10 || a.ctrl || a.alt || a.shift || a.osSuper || a.handled)
				return;
			a.handled = true;
			try {
				auto const next = captures + 1;
				CaptureWindow(w, "styling-assistant-http-" + std::to_string(next) + ".bmp");
				captures = next;
			}
			catch (...) {
				error = FailureText(std::current_exception());
			}
		});
	}
	void Observe() {
		Require(error.empty(), error.c_str());
		auto *dialog = editor->GetStylingAssistantDialog();
		bool open = dialog && dialog->IsOpen();
		auto& files = StylingFilesPlugin::instance->dialogs;
		bool file_open = files.file_window && files.file_window->GetOpening();
		bool const message_open = files.message && files.message->GetOpening();
		if (message_open && observed_message != files.message) {
			CaptureKey(*files.message);
			observed_message = files.message;
		}
		if (!message_open)
			observed_message = nullptr;
		auto *resolution_choice = workspace->GetVideoPropertyChoiceDialog();
		bool const resolution_choice_open = resolution_choice && resolution_choice->IsOpen();
		if (resolution_choice_open && observed_resolution_choice != resolution_choice) {
			CaptureKey(*resolution_choice->GetWindow());
			observed_resolution_choice = resolution_choice;
		}
		if (!resolution_choice_open)
			observed_resolution_choice = nullptr;
		auto const grid_state = editor->GetGrid()->DebugSnapshot();
		std::vector<std::string> grid_text;
		std::vector<GuiGraphicsComposition *> grid_nodes{editor->GetGrid()->GetBoundsComposition()};
		while (!grid_nodes.empty()) {
			auto *node = grid_nodes.back();
			grid_nodes.pop_back();
			if (auto *label = dynamic_cast<elements::GuiSolidLabelElement *>(node->GetOwnedElement().Obj()))
				grid_text.push_back(Narrow(label->GetText()));
			for (auto *child : node->Children())
				grid_nodes.push_back(child);
		}
		auto document_caret = open ? dialog->GetDocumentCaretColor() : std::optional<Color>{};
		bool geometry = true;
		std::ostringstream out;
		out << R"({"open":)" << (open ? "true" : "false") << R"(,"file_open":)" << (file_open ? "true" : "false") << R"(,"file_loading":)" << (file_open && files.file_model->GetIsLoadingFiles() ? "true" : "false") << R"(,"generation":)" << generations
			<< R"(,"owner_enabled":)" << (owner.GetEnabled() ? "true" : "false") << R"(,"revision":)" << document.Revision()
			<< R"(,"message_open":)" << (message_open ? "true" : "false") << R"(,"message_request_active":)" << (files.message_request_active ? "true" : "false")
			<< R"(,"message_title":)" << Json(files.message_model ? Narrow(files.message_model->GetTitle()) : "")
			<< R"(,"message_text":)" << Json(files.message_model ? Narrow(files.message_model->GetText()) : "")
			<< R"(,"message_created":)" << files.message_created << R"(,"message_returned":)" << files.message_returned
			<< R"(,"message_result_no":)" << (files.last_message_result == INativeDialogService::SelectNo ? "true" : "false")
			<< R"(,"can_undo":)" << (document.CanUndo() ? "true" : "false") << R"(,"can_redo":)" << (document.CanRedo() ? "true" : "false")
			<< R"(,"modified":)" << (document.IsModified() ? "true" : "false") << R"(,"captureDone":)" << captures << R"(,"key_releases":)" << key_releases
			<< R"(,"audio_loaded":)" << (workspace->Audio().Snapshot().loaded ? "true" : "false")
			<< R"(,"video_loaded":)" << (workspace->Video().Snapshot().loaded ? "true" : "false")
			<< R"(,"audio_playing":)" << (workspace->Audio().Snapshot().playing ? "true" : "false")
			<< R"(,"audio_playback":)" << workspace->Audio().Snapshot().playback_id
			<< R"(,"video_frame":)" << workspace->Video().Snapshot().displayed_frame
			<< R"(,"playback_phase":)" << static_cast<int>(workspace->Playback().Snapshot().phase)
			<< R"(,"audio_provider":)" << Json(workspace->Audio().Snapshot().selected_provider) << R"(,"video_provider":)" << Json(workspace->Video().Snapshot().selected_provider) << R"(,"audio_error":)" << Json(workspace->Audio().Snapshot().error)
			<< R"(,"video_error":)" << Json(workspace->Video().Snapshot().last_frame_error)
			<< R"(,"owner_body":)" << Json(Narrow(editor->GetTextEditor()->GetText()))
			<< R"(,"owner_start":)" << Json(Narrow(editor->GetStartEditor()->GetText()))
			<< R"(,"owner_end":)" << Json(Narrow(editor->GetEndEditor()->GetText()))
			<< R"(,"owner_style":)" << Json(Narrow(editor->GetStyleCombo()->GetText()))
			<< R"(,"grid_active":)" << grid_state.active_row
			<< R"(,"grid_revision":)" << grid_state.revision
			<< R"(,"style_enabled":)" << (open && dialog->GetStyleEditor()->GetEnabled() ? "true" : "false")
			<< R"(,"styles_enabled":)" << (open && dialog->GetStyleList()->GetEnabled() ? "true" : "false")
			<< R"(,"active":)" << document.ActiveRow() << R"(,"selected":[)";
		bool comma = false;
		for (auto row : document.SelectedRows()) {
			if (comma)
				out << ',';
			comma = true;
			out << row;
		}
		out << R"(],"grid_text":)";
		Strings(out, grid_text);
		out << R"(,"events":)";
		Strings(out, Events());
		out << R"(,"style":)" << Json(open ? Narrow(dialog->GetStyleEditor()->GetText()) : "")
			<< R"(,"style_background":[)" << (open ? dialog->GetStyleBackground().r : 0) << ',' << (open ? dialog->GetStyleBackground().g : 0) << ',' << (open ? dialog->GetStyleBackground().b : 0) << ']'
			<< R"(,"style_foreground":[)" << (open ? dialog->GetStyleForeground().r : 0) << ',' << (open ? dialog->GetStyleForeground().g : 0) << ',' << (open ? dialog->GetStyleForeground().b : 0) << ']'
			<< R"(,"style_caret_template":[)" << (open ? dialog->GetStyleCaretTemplateColor().r : 0) << ',' << (open ? dialog->GetStyleCaretTemplateColor().g : 0) << ',' << (open ? dialog->GetStyleCaretTemplateColor().b : 0) << ']'
			<< R"(,"style_caret_color":)";
		if (document_caret)
			out << '[' << static_cast<int>(document_caret->r) << ',' << static_cast<int>(document_caret->g) << ',' << static_cast<int>(document_caret->b) << ']';
		else
			out << "null";
		out << R"(,"style_selection":[)" << (open ? dialog->GetStyleEditor()->GetCaretBegin().column : 0) << ',' << (open ? dialog->GetStyleEditor()->GetCaretEnd().column : 0) << ']'

			<< R"(,"current":)" << Json(open ? Narrow(dialog->GetCurrentLine()->GetText()) : "")
			<< R"(,"audio_enabled":)" << (open && dialog->GetPlayAudio()->GetEnabled() ? "true" : "false")
			<< R"(,"video_enabled":)" << (open && dialog->GetPlayVideo()->GetEnabled() ? "true" : "false")
			<< R"(,"script_info":{)";
		bool first_header = true;
		for (auto key : {"LayoutResX", "LayoutResY", "PlayResX", "PlayResY"}) {
			if (!first_header)
				out << ',';
			first_header = false;
			bool present = false;
			for (auto const& entry : document.ReadOnlyFile()->Info)
				present = present || entry.Key() == key;
			out << Json(key) << R"(:{"present":)" << (present ? "true" : "false") << R"(,"value":)" << Json(document.ReadOnlyFile()->GetScriptInfo(key)) << '}';
		}
		out << R"(},"resolution_choice":{"open":)" << (resolution_choice_open ? "true" : "false");
		if (resolution_choice_open) {
			auto *list = resolution_choice->GetChoices();
			std::vector<std::string> items;
			for (vint index = 0; index < list->GetItems().Count(); ++index)
				items.push_back(Narrow(list->GetItems()[index]->GetText()));
			out << R"(,"title":)" << Json(Narrow(resolution_choice->GetWindow()->GetText())) << R"(,"selected":)" << list->GetSelectedItemIndex()
				<< R"(,"accept_enabled":)" << (resolution_choice->GetAcceptButton()->GetEnabled() ? "true" : "false") << R"(,"items":)";
			Strings(out, items);
		}
		out << R"(},"targets":{)";
		bool first = true;
		auto emit = [&](char const *name, GuiWindow& w, GuiControl *control) {
			auto *node = control->GetBoundsComposition();
			auto b = node->GetGlobalBounds();
			auto size = w.GetClientSize();
			geometry = geometry && b.Width() > 0 && b.Height() > 0 && b.x1 >= 0 && b.y1 >= 0 && b.x2 <= size.x && b.y2 <= size.y;
			if (!first)
				out << ',';
			first = false;
			Target(out, name, w, node);
		};
		emit("ownerBody", owner, editor->GetTextEditor());
		emit("ownerStart", owner, editor->GetStartEditor());
		emit("ownerEnd", owner, editor->GetEndEditor());
		emit("ownerGrid", owner, editor->GetGrid());
		for (int row = 0; row < document.RowCount(); ++row) {
			if (auto *item = editor->GetGrid()->GetArranger()->GetVisibleStyle(row)) {
				out << ',';
				Target(out, ("ownerRow" + std::to_string(row)).c_str(), owner, item);
			}
		}
		for (auto const& [name, button] : commands)
			emit(name.c_str(), owner, button);
		if (resolution_choice_open) {
			emit("resolutionChoiceList", *resolution_choice->GetWindow(), resolution_choice->GetChoices());
			emit("resolutionChoiceAccept", *resolution_choice->GetWindow(), resolution_choice->GetAcceptButton());
		}
		if (message_open) {
			std::set<GuiButton *> no_buttons;
			std::vector<GuiGraphicsComposition *> pending{files.message->GetBoundsComposition()};
			while (!pending.empty()) {
				auto *node = pending.back();
				pending.pop_back();
				if (auto *button = dynamic_cast<GuiButton *>(node->GetAssociatedControl()); button && button->GetRelatedControlHost() == files.message && (button->GetText() == L"No" || button->GetText() == L"&No"))
					no_buttons.insert(button);
				for (auto *child : node->Children())
					pending.push_back(child);
			}
			Require(no_buttons.size() == 1, "Associated files question must expose one hosted No button");
			emit("messageNo", *files.message, *no_buttons.begin());
		}
		if (file_open && !files.file_model->GetIsLoadingFiles()) {
			auto hosted = [](GuiControl *control, GuiWindow *w) {
				if (!control->GetVisible() || control->GetRelatedControlHost() != w)
					return false;
				for (auto *parent = control->GetParent(); parent; parent = parent->GetParent())
					if (!parent->GetVisible())
						return false;
				return true;
			};
			std::set<GuiSinglelineTextBox *> fields;
			GuiButton *accept = nullptr;
			std::vector<GuiGraphicsComposition *> pending{files.file_window->GetBoundsComposition()};
			while (!pending.empty()) {
				auto *node = pending.back();
				pending.pop_back();
				if (auto *field = dynamic_cast<GuiSinglelineTextBox *>(node->GetAssociatedControl()); field && hosted(field, files.file_window))
					fields.insert(field);
				if (auto *button = dynamic_cast<GuiButton *>(node->GetAssociatedControl()); button && (button->GetText() == L"Open" || button->GetText() == L"&Open"))
					accept = button;
				for (auto *child : node->Children())
					pending.push_back(child);
			}
			Require(fields.size() == 1 && accept, "SDK FileName/Open controls are not unique");
			emit("fileName", *files.file_window, *fields.begin());
			emit("fileOpen", *files.file_window, accept);
		}

		if (open) {
			auto& w = *dialog->GetWindow();
			emit("styleName", w, dialog->GetStyleEditor());
			emit("styles", w, dialog->GetStyleList());
			emit("autoSeek", w, dialog->GetAutoSeek());
			emit("currentLine", w, dialog->GetCurrentLine());
			emit("playAudio", w, dialog->GetPlayAudio());
			emit("playVideo", w, dialog->GetPlayVideo());
			for (int i = 0; i < 3; ++i) {
				auto *item = dialog->GetStyleList()->GetArranger()->GetVisibleStyle(i);
				geometry = geometry && item;
				if (item) {
					out << ',';
					Target(out, ("style" + std::to_string(i)).c_str(), w, item);
				}
			}
		}
		out << R"(},"geometry_ready":)" << (geometry ? "true" : "false") << '}';
		if (out.str() != last_observation) {
			last_observation = out.str();
			PublishObservation(sequence++, last_observation);
		}
	}
	void Opened(bool fresh) {
		auto *dialog = editor->GetStylingAssistantDialog();
		Require(dialog && dialog->IsOpen(), "Production Styling Assistant command failed");
		if (fresh) {
			++generations;
			CaptureKey(*dialog->GetWindow());
		}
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
		options.ui_timer_host = CreateUiTimerHost([this](auto const& f) { error = FailureText(f); });
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string f;
		Require(runtime.Initialize(std::move(options), f), f.c_str());
		document.Load("input.ass");
		document.SelectMouse(0);
		document.SelectMouse(2, {.ctrl = true});
		document.SelectMouse(3, {.ctrl = true});
		document.SetTextSelection({.insertion_point = 2, .selection_start = 1, .selection_end = 2});
		baseline = Events();
		Require(document.SelectedRows() == std::vector<int>{0, 2, 3}, "Noncontiguous selection seed failed");
		owner.SetText(L"Automation styling-assistant owner");
		owner.SetClientSize(Size(1100, 850));
		OPT_SET("Video/Subtitle Sync")->SetBool(false);
		workspace = std::make_unique<WorkspaceWindow>(owner, document, loader, CreateFileDialogService(owner, owner_activation.GetLifetime()), CreateInteractionSink(owner, owner_activation.GetLifetime()), [this](auto const& e) { error = FailureText(e); }, AudioSessionSourceFactory{}, AudioSessionPlayerFactory{}, VideoSessionSourceFactory{}, PlaybackClock{}, std::shared_ptr<UiTimerHost>{}, std::shared_ptr<RowClipboard>{}, std::make_shared<agi::hotkey::Hotkey>(agi::fs::path{}, R"({"Default":{"edit/undo":["Ctrl-Z"],"edit/redo":["Ctrl-Y"]},"Styling Assistant":{"tool/styling_assistant/commit":["Enter"],"tool/styling_assistant/preview":["F8","Shift-A"],"grid/line/next":["PageDown"],"grid/line/prev":["PageUp"],"audio/play/selection":["End"],"video/play/line":["Home"]}})"));
		editor = &workspace->Editor();
		editor->GetTextEditor()->SetCaret(TextPos(0, 1), TextPos(0, 2));
		int x = 10;
		for (auto name : {"open", "reload", "videoLoad", "audioLoad", "stop", "seekZero", "finish"}) {
			auto *button = new GuiButton(theme::ThemeName::Button);
			button->SetText(Wide(name));
			button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(x, 810), Size(100, 32)));
			x += 110;
			owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
			commands[name] = button;
		}
		commands["open"]->Clicked.AttachLambda([this](auto *, auto&) { bool fresh = !editor->GetStylingAssistantDialog() || !editor->GetStylingAssistantDialog()->IsOpen(); editor->ExecuteCommand("tool/style/assistant"); Opened(fresh); });

		commands["videoLoad"]->Clicked.AttachLambda([this](auto *, auto&) { workspace->Video().Open(); });
		commands["audioLoad"]->Clicked.AttachLambda([this](auto *, auto&) { workspace->Audio().Open(); });
		commands["stop"]->Clicked.AttachLambda([this](auto *, auto&) { workspace->Playback().Stop();workspace->Audio().Stop(); });
		commands["seekZero"]->Clicked.AttachLambda([this](auto *, auto&) { workspace->Playback().Stop();workspace->Video().SeekTime(0); });
		commands["reload"]->Clicked.AttachLambda([this](auto *, auto&) { document.Load("input.ass"); editor->GetGrid()->RefreshDocument(); });
		commands["finish"]->Clicked.AttachLambda([this](auto *, auto&) { document.SaveAs("final.ass"); owner.Close(); });
		CaptureKey(owner);
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) {running=false;workspace.reset();editor=nullptr;owner_activation.Deactivate();loader.CancelAndWait();queue.Flush(); });
		GetCurrentController()->CallbackService()->InstallListener(this);
		auto cleanup = agi::make_scope_exit([this] {running=false;GetCurrentController()->CallbackService()->UninstallListener(this); });
		running = true;
		GetApplication()->Run(&owner);
		queue.Flush();
		Require(error.empty(), error.c_str());
		std::ofstream("state.json") << last_observation;
		document.SaveAs("final.ass");
		runtime.Shutdown();
		std::ofstream("fixture-result.txt") << "STATUS passed\nnormal_exit=true\n";
	}
};
}
void GuiMain() {
	try {
		RequireIsolatedKeyDesktop();
		auto *plugin = AutomationFixturePlugin::instance;
		Require(plugin && GetCurrentController()->AutomationService() == &plugin->automation && GetCurrentController()->ClipboardService() == &plugin->clipboard, "Owned Styling Assistant automation/clipboard identity mismatch");
		std::ifstream settings("transport.txt");
		std::string mode;
		int port = 0;
		settings >> mode >> port;
		Require(mode == "http", "Styling Assistant production boundary requires HTTP");
		bool started = false;
		auto stop = agi::make_scope_exit([&] {if(started)windows::StopWindowsHttpAutomationService(); });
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
