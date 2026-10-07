#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style_storage.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/workspace_window.h"
#include <libaegisub/fs.h>
#include <set>
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/translation_assistant_dialog.h"
#include "ui/gacui/ui_services.h"
#include "options.h"

#include "ui/gacui/subtitle_loader.h"

#include <libaegisub/hotkey.h>
#include <chrono>
#include <string_view>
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
	GuiWindow *CreateOpenFileDialog(Ptr<IFileDialogViewModel> model, WString const& initial_name) override {
		file_model = model;
		file_window = FakeDialogService::CreateOpenFileDialog(model, initial_name);
		auto *created = file_window;
		file_window->WindowClosed.AttachLambda([this, created](auto *, auto&) { if (file_window == created) file_window = nullptr; });
		return file_window;
	}
	GuiWindow *CreateMessageBoxDialog(Ptr<IMessageBoxDialogViewModel> model) override {
		message_model = model;
		message = FakeDialogService::CreateMessageBoxDialog(model);
		++created;
		std::vector<GuiGraphicsComposition *> pending{message->GetBoundsComposition()};
		GuiButton *ok = nullptr;
		while (!pending.empty()) {
			auto *node = pending.back();
			pending.pop_back();
			if (auto *button = dynamic_cast<GuiButton *>(node->GetAssociatedControl()); button && button->GetText() == L"OK") {
				Require(!ok || ok == button, "SDK notification exposed multiple OK controls");
				ok = button;
			}
			for (auto *child : node->Children())
				pending.push_back(child);
		}
		Require(ok, "SDK notification did not construct a hosted OK control");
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
	GuiWindow *file_window = nullptr;
	Ptr<IFileDialogViewModel> file_model;
	GuiWindow *message = nullptr;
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
		auto finish = agi::make_scope_exit([this] { request_active = false; ++returned; });
		last_result = FakeDialogService::ShowMessageBox(window, text, title, buttons, default_button, icon, modal);
		return last_result;
	}
};

class TranslationDialogsPlugin : public Object, public IGuiPlugin {
	public:
	inline static TranslationDialogsPlugin *instance = nullptr;
	ObservedDialogs dialogs;
	GUI_PLUGIN_NAME(Custom_TranslationDialogsPlugin) {
		GUI_PLUGIN_DEPEND(Custom_AutomationFixturePlugin);
	}
	void Load(bool, bool) override {
		instance = this;
		GetNativeServiceSubstitution()->Substitute(&dialogs, false);
	}
	void Unload(bool, bool) override { GetNativeServiceSubstitution()->Unsubstitute(&dialogs); }
};
GUI_REGISTER_PLUGIN(TranslationDialogsPlugin)

class Fixture final : public INativeControllerListener {
	std::string error, last;
	MainQueue queue{[this](auto const& e) { error = FailureText(e); }};
	AppRuntime runtime;
	agi::ui::UiActivationScope activation;
	SubtitleDocument document;
	SubtitleLoader loader;
	GuiWindow owner{theme::ThemeName::Window};
	std::unique_ptr<WorkspaceWindow> workspace;
	EditorWindow *editor = nullptr;
	bool loaded_media = false;
	std::map<std::string, GuiButton *> commands;
	bool running = false;
	int sequence = 0, generation = 0, captures = 0, input_sequence = 0;
	int clipboard_seed = 0;
	void CaptureKey(GuiWindow& window) {
		window.GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([this, &window](auto *, GuiKeyEventArgs& args) {
			++input_sequence;
			if (args.code == VKEY::KEY_F7 && !args.ctrl && !args.alt && !args.shift && !args.osSuper) {
				Require(GetCurrentController()->ClipboardService() == &AutomationFixturePlugin::instance->clipboard, "Owned clipboard substitution is required");
				auto writer = GetCurrentController()->ClipboardService()->WriteClipboard();
				Require(static_cast<bool>(writer), "Owned clipboard has no writer");
				writer->SetText(L"Deux\r\n行🌙");
				Require(writer->Submit(), "Owned clipboard fixture was rejected");
				++clipboard_seed;
			}
			if (args.code != VKEY::KEY_F10 || args.ctrl || args.alt || args.shift || args.osSuper)
				return;
			args.handled = true;
			try {
				CaptureWindow(window, "translation-" + std::to_string(++captures) + ".bmp");
			}
			catch (...) {
				error = FailureText(std::current_exception());
			}
		});
	}
	void Observe() {
		Require(error.empty(), error.c_str());
		auto *dialog = editor->GetTranslationAssistant();
		bool open = dialog && dialog->GetWindow()->GetOpening();
		auto& messages = TranslationDialogsPlugin::instance->dialogs;
		bool message = messages.message && messages.message->GetOpening();
		bool file_open = messages.file_window && messages.file_window->GetOpening();
		std::ostringstream out;
		out << R"({"open":)" << (open ? "true" : "false") << R"(,"message":)" << (message ? "true" : "false")
			<< R"(,"file_open":)" << (file_open ? "true" : "false")
			<< R"(,"file_loading":)" << (file_open && messages.file_model->GetIsLoadingFiles() ? "true" : "false")
			<< R"(,"medusa":)" << (OPT_GET("Audio/Medusa Timing Hotkeys")->GetBool() ? "true" : "false")
			<< R"(,"video_sync":)" << (OPT_GET("Video/Subtitle Sync")->GetBool() ? "true" : "false")
			<< R"(,"video_loaded":)" << (workspace->Video().Snapshot().loaded ? "true" : "false")
			<< R"(,"video_ready":)" << (workspace->Video().Snapshot().loaded && workspace->Video().Snapshot().subtitles_ready && !workspace->Video().Snapshot().frame_pending ? "true" : "false")
			<< R"(,"video_frame":)" << workspace->Video().Snapshot().requested_frame
			<< R"(,"video_displayed":)" << workspace->Video().Snapshot().displayed_frame
			<< R"(,"video_provider":)" << Json(workspace->Video().Snapshot().selected_provider)
			<< R"(,"audio_loaded":)" << (workspace->Audio().Snapshot().loaded ? "true" : "false")
			<< R"(,"audio_provider":)" << Json(workspace->Audio().Snapshot().selected_provider)
			<< R"(,"audio_playing":)" << (workspace->Audio().Snapshot().playing ? "true" : "false")
			<< R"(,"audio_playback_id":)" << workspace->Audio().Snapshot().playback_id
			<< R"(,"audio_sample":)" << workspace->Audio().Snapshot().current_sample
			<< R"(,"audio_start":)" << workspace->Audio().Snapshot().range_start_sample
			<< R"(,"audio_end":)" << workspace->Audio().Snapshot().range_end_sample
			<< R"(,"playback_phase":)" << static_cast<int>(workspace->Playback().Snapshot().phase)
			<< R"(,"owner_enabled":)" << (owner.GetEnabled() ? "true" : "false") << R"(,"generation":)" << generation
			<< R"(,"input_sequence":)" << input_sequence << R"(,"clipboard_seed":)" << clipboard_seed << R"(,"captures":)" << captures << R"(,"active":)" << document.ActiveRow() << R"(,"revision":)" << document.Revision()
			<< R"(,"block":)" << (dialog ? dialog->CurrentBlock() : 0) << R"(,"can_undo":)" << (document.CanUndo() ? "true" : "false")
			<< R"(,"can_redo":)" << (document.CanRedo() ? "true" : "false")
			<< R"(,"draft":)" << Json(dialog ? Narrow(dialog->GetTranslation()->GetText()) : "")
			<< R"(,"original":)" << Json(dialog ? Narrow(dialog->GetOriginal()->GetText()) : "")
			<< R"(,"audio_enabled":)" << (dialog && dialog->GetControl("playAudio")->GetEnabled() ? "true" : "false")
			<< R"(,"video_enabled":)" << (dialog && dialog->GetControl("playVideo")->GetEnabled() ? "true" : "false")
			<< R"(,"preview_enabled":)" << (dialog && static_cast<GuiSelectableButton *>(dialog->GetControl("preview"))->GetSelected() ? "true" : "false")
			<< R"(,"events":[)";
		bool comma = false;
		for (auto const& line : document.ReadOnlyFile()->Events) {
			if (comma)
				out << ',';
			comma = true;
			out << Json(line.GetEntryData());
		}
		out << R"(],"targets":{)";
		comma = false;
		bool geometry = true;
		auto *input_host = file_open ? messages.file_window : message ? messages.message
														  : open      ? dialog->GetWindow()
																	  : &owner;
		auto minimum = input_host->GetNativeWindow()->Convert(input_host->GetBoundsComposition()->GetCachedMinSize());
		auto client = input_host->GetNativeWindow()->GetClientSize();
		geometry = client.x.value >= minimum.x.value && client.y.value >= minimum.y.value;
		auto emit = [&](std::string const& name, GuiWindow& window, GuiControl *control) {
			if (comma)
				out << ',';
			comma = true;
			auto b = control->GetBoundsComposition()->GetGlobalBounds();
			geometry = geometry && b.Width() > 0 && b.Height() > 0;
			out << Json(name) << R"(:{"window_title":)" << Json(Narrow(window.GetText()))
				<< R"(,"text":)" << Json(Narrow(control->GetText())) << R"(,"enabled":)" << (control->GetEnabled() ? "true" : "false") << R"(,"center":[)" << (b.x1 + b.x2) / 2 << ',' << (b.y1 + b.y2) / 2
				<< R"(],"bounds":{"x1":)" << b.x1 << R"(,"y1":)" << b.y1 << R"(,"x2":)" << b.x2 << R"(,"y2":)" << b.y2 << "}}";
		};
		if (file_open && !messages.file_model->GetIsLoadingFiles()) {
			auto hosted = [](GuiControl *control, GuiWindow *window) {
				if (!control->GetVisible() || control->GetRelatedControlHost() != window)
					return false;
				for (auto *parent = control->GetParent(); parent; parent = parent->GetParent())
					if (!parent->GetVisible())
						return false;
				return true;
			};
			std::set<GuiSinglelineTextBox *> fields;
			GuiButton *accept = nullptr;
			std::vector<GuiGraphicsComposition *> pending{messages.file_window->GetBoundsComposition()};
			while (!pending.empty()) {
				auto *node = pending.back();
				pending.pop_back();
				if (auto *field = dynamic_cast<GuiSinglelineTextBox *>(node->GetAssociatedControl()); field && hosted(field, messages.file_window))
					fields.insert(field);
				if (auto *button = dynamic_cast<GuiButton *>(node->GetAssociatedControl()); button && (button->GetText() == L"Open" || button->GetText() == L"&Open"))
					accept = button;
				for (auto *child : node->Children())
					pending.push_back(child);
			}
			Require(fields.size() == 1 && accept, "SDK FileName/Open controls are not unique");
			emit("fileName", *messages.file_window, *fields.begin());
			emit("fileOpen", *messages.file_window, accept);
		}
		else if (message) {
			std::vector<GuiGraphicsComposition *> pending{messages.message->GetBoundsComposition()};
			GuiButton *ok = nullptr;
			while (!pending.empty()) {
				auto *node = pending.back();
				pending.pop_back();
				if (auto *b = dynamic_cast<GuiButton *>(node->GetAssociatedControl()); b && b->GetText() == L"OK")
					ok = b;
				for (auto *child : node->Children())
					pending.push_back(child);
			}
			Require(ok, "Notification has no hosted OK control");
			emit("message_ok", *messages.message, ok);
		}
		else if (open) {
			for (auto name : {"original", "translation", "lineNumber", "preview", "playAudio", "playVideo", "cancel", "help"})
				emit(name, *dialog->GetWindow(), dialog->GetControl(name));
		}
		else
			for (auto const& [name, control] : commands)
				emit(name, owner, control);
		out << R"(},"geometry_ready":)" << (geometry ? "true" : "false") << '}';
		if (out.str() != last) {
			last = out.str();
			PublishObservation(sequence++, last);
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
	void Run(bool media) {
		std::filesystem::create_directories("profile/user");
		std::filesystem::create_directories("profile/local");
		AppRuntimeInitOptions options;
		options.shell_mode = RuntimeShellMode::Gui;
		options.path_overrides.user_directory = std::make_shared<agi::fs::path>(std::filesystem::current_path() / "profile/user");
		options.path_overrides.local_directory = std::make_shared<agi::fs::path>(std::filesystem::current_path() / "profile/local");
		options.path_overrides.allow_portable_config = false;
		options.main_queue_hooks = queue.Hooks();
		options.ui_timer_host = CreateUiTimerHost([this](auto const& e) { error = FailureText(e); });
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string failure;
		Require(runtime.Initialize(std::move(options), failure), failure.c_str());
		loaded_media = media;
		OPT_SET("Audio/Medusa Timing Hotkeys")->SetBool(false);
		OPT_SET("Video/Subtitle Sync")->SetBool(false);
		OPT_SET("Video/Open Audio")->SetBool(false);
		OPT_SET("Audio/Player")->SetString("XAudio2");
		OPT_SET("Path/Last/Video")->SetString(agi::fs::PathToString(std::filesystem::current_path()));
		OPT_SET("Path/Last/Audio")->SetString(agi::fs::PathToString(std::filesystem::current_path()));
		if (loaded_media) {
			std::ofstream video("translation.y4m", std::ios::binary);
			video << "YUV4MPEG2 W320 H180 F25:1 Ip A1:1 C420jpeg\n";
			std::string y(320 * 180, 16), uv(320 * 180 / 2, static_cast<char>(128));
			for (int frame = 0; frame < 250; ++frame)
				video << "FRAME\n"
					  << y << uv;
			video.close();
			Require(static_cast<bool>(video), "Y4M generation failed");
			std::ofstream audio("translation.wav", std::ios::binary);
			auto number = [&](std::uint32_t value, int bytes) { for (int i = 0; i < bytes; ++i) audio.put(static_cast<char>((value >> (i * 8)) & 255)); };
			audio.write("RIFF", 4);
			number(36 + 480000 * 2, 4);
			audio.write("WAVEfmt ", 8);
			number(16, 4);
			number(1, 2);
			number(1, 2);
			number(48000, 4);
			number(96000, 4);
			number(2, 2);
			number(16, 2);
			audio.write("data", 4);
			number(480000 * 2, 4);
			for (int sample = 0; sample < 480000; ++sample)
				number(0, 2);
			audio.close();
			Require(static_cast<bool>(audio), "PCM WAV generation failed");
		}
		document.Load("input.ass");
		document.SelectMouse(0);
		document.SelectMouse(2, {.ctrl = true});
		document.SelectMouse(0, {.ctrl = true});
		Require(document.ActiveRow() == 0 && document.SelectedRows() == std::vector<int>{2}, "Active-outside-selection seed failed");
		owner.SetText(L"Automation translation assistant owner");
		owner.SetClientSize(Size(1200, 1000));
		auto hotkeys = std::make_shared<agi::hotkey::Hotkey>(agi::fs::path{}, R"({"Always":{"tool/translation_assistant/preview":["Ctrl-P"]},"Default":{"edit/undo":["Ctrl-Z"],"edit/redo":["Ctrl-Shift-Z"],"subtitle/save":["Ctrl-S"],"edit/line/delete":["Ctrl-D"],"app/toggle/global_hotkeys":["Ctrl-G"]},"Translation Assistant":{"tool/translation_assistant/commit":["Enter"],"tool/translation_assistant/preview":["F8"],"tool/translation_assistant/prev":["PageUp"],"tool/translation_assistant/next":["PageDown","Ctrl-P"],"tool/translation_assistant/insert_original":["Insert","Shift-A"],"audio/play/selection":["End"],"video/play/line":["Home"]}})");
		workspace = std::make_unique<WorkspaceWindow>(owner, document, loader, CreateFileDialogService(owner, activation.GetLifetime()), CreateInteractionSink(owner, activation.GetLifetime()), [this](auto const& e) { error = FailureText(e); }, AudioSessionSourceFactory{}, AudioSessionPlayerFactory{}, VideoSessionSourceFactory{}, PlaybackClock{}, std::shared_ptr<UiTimerHost>{}, std::shared_ptr<RowClipboard>{}, hotkeys);
		editor = &workspace->Editor();
		int x = 10;
		for (auto name : {"open", "undo", "redo", "finish", "whitespace", "deleteSeed", "videoLoad", "audioLoad", "seekZero", "skipOn"}) {
			auto *button = new GuiButton(theme::ThemeName::Button);
			button->SetText(Wide(name));
			button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(x, 950), Size(110, 32)));
			x += 120;
			owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
			commands[name] = button;
		}
		commands["open"]->Clicked.AttachLambda([this](auto *, auto&) {
			editor->ExecuteCommand("tool/translation_assistant");
			auto *dialog = editor->GetTranslationAssistant();
			Require(dialog && dialog->IsOpen(), "Production assistant did not open");
			++generation;
			CaptureKey(*dialog->GetWindow());
			dialog->GetWindow()->GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([this](auto *, GuiKeyEventArgs& args) {
				if (loaded_media && args.code == VKEY::KEY_F9 && !args.ctrl && !args.alt && !args.shift) {
					args.handled = true;
					workspace->Video().Close();
					workspace->Audio().Close();
				}
			});
		});
		commands["undo"]->Clicked.AttachLambda([this](auto *, auto&) { editor->ExecuteCommand("edit/undo"); });
		commands["redo"]->Clicked.AttachLambda([this](auto *, auto&) { editor->ExecuteCommand("edit/redo"); });
		commands["whitespace"]->Clicked.AttachLambda([this](auto *, auto&) { OPT_SET("Tool/Translation Assistant/Skip Whitespace")->SetBool(false); document.SelectMouse(0); });
		commands["finish"]->Clicked.AttachLambda([this](auto *, auto&) { document.SaveAs("final.ass"); owner.Close(); });
		commands["skipOn"]->Clicked.AttachLambda([](auto *, auto&) { OPT_SET("Tool/Translation Assistant/Skip Whitespace")->SetBool(true); });
		commands["deleteSeed"]->Clicked.AttachLambda([this](auto *, auto&) { document.SelectMouse(0); document.SelectMouse(1, {.ctrl = true}); document.SelectMouse(0, {.ctrl = true}); });
		commands["videoLoad"]->Clicked.AttachLambda([this](auto *, auto&) { workspace->Video().Open(); });
		commands["audioLoad"]->Clicked.AttachLambda([this](auto *, auto&) { workspace->Audio().Open(); });
		commands["seekZero"]->Clicked.AttachLambda([this](auto *, auto&) { workspace->Video().Seek(0); });
		CaptureKey(owner);
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) { running = false; workspace.reset(); editor = nullptr; activation.Deactivate(); loader.CancelAndWait(); queue.Flush(); });
		GetCurrentController()->CallbackService()->InstallListener(this);
		auto cleanup = agi::make_scope_exit([this] { running = false; GetCurrentController()->CallbackService()->UninstallListener(this); });
		running = true;
		GetApplication()->Run(&owner);
		queue.Flush();
		Require(error.empty(), error.c_str());
		std::ofstream("state.json") << last;
		runtime.Shutdown();
		std::ofstream("fixture-result.txt") << "STATUS passed\nnormal_exit=true\n";
	}
};
}
void GuiMain() {
	try {
		RequireIsolatedKeyDesktop();
		Require(AutomationFixturePlugin::instance && TranslationDialogsPlugin::instance, "Owned automation/dialog service missing");
		std::ifstream settings("transport.txt");
		std::string mode;
		int port = 0;
		std::string scenario;
		settings >> mode >> port >> scenario;
		Require(mode == "http", "Translation assistant requires HTTP automation");
		bool started = false;
		auto cleanup = agi::make_scope_exit([&] { if (started) windows::StopWindowsHttpAutomationService(); });
		windows::StartWindowsHttpAutomationService(L"Automation/AegisubColourFixture", port);
		started = true;
		Fixture fixture;
		fixture.Run(scenario == "loaded-media");
	}
	catch (...) {
		std::ofstream("fixture-result.txt", std::ios::app) << "STATUS failed\n"
														   << FailureText(std::current_exception()) << '\n';
	}
}
