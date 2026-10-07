#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_file_app.h"
#include "ass_style_storage.h"
#include "options.h"
#include "subtitle_format.h"
#include <libaegisub/vfr.h>
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/style_manager_dialog.h"
#include "ui/gacui/text_import_options_dialog.h"
#include <libaegisub/scope_exit.h>
#include <algorithm>
#include <optional>

namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using namespace aegisub::gacui;
using namespace aegisub::gacui::smoke;
std::string Narrow(WString const& text) {
	auto bytes = wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
std::string Json(std::string const& text) {
	std::string result = "\"";
	for (char c : text) {
		if (c == '"' || c == '\\')
			result += '\\';
		if (c == '\n')
			result += "\\n";
		else if (c == '\r')
			result += "\\r";
		else if (c == '\t')
			result += "\\t";
		else
			result += c;
	}
	return result + '"';
}
void Strings(std::ostream& out, std::vector<std::string> const& values) {
	out << '[';
	bool first = true;
	for (auto const& value : values) {
		if (!first)
			out << ',';
		out << Json(value);
		first = false;
	}
	out << ']';
}
class Dialogs final : public FakeDialogService {
	GuiWindow *CreateOpenFileDialog(Ptr<IFileDialogViewModel> model, WString const& initial) override {
		view_model = model;
		chooser = FakeDialogService::CreateOpenFileDialog(model, initial);
		chooser->WindowClosed.AttachLambda([this](auto *, auto&) { chooser = nullptr; view_model = nullptr; });
		return chooser;
	}

	public:
	GuiWindow *chooser = nullptr;
	Ptr<IFileDialogViewModel> view_model;
	bool request_active = false;
	std::optional<bool> file_result;
	std::function<void(char const *)> trace;
	bool ShowFileDialog(INativeWindow *window, collections::List<WString>& selections, vint& filter_index,
						FileDialogTypes type, WString const& title, WString const& initial_filename,
						WString const& initial_directory, WString const& extension, WString const& filter,
						FileDialogOptions options) override {
		bool const previous = request_active;
		request_active = true;
		file_result.reset();
		if (trace)
			trace("file-request-enter");
		auto restore = agi::make_scope_exit([this, previous] {
			request_active = previous;
			if (trace)
				trace("file-request-return");
		});
		auto accepted = FakeDialogService::ShowFileDialog(window, selections, filter_index, type, title,
														  initial_filename, initial_directory, extension, filter, options);
		file_result = accepted;
		return accepted;
	}
};
class DialogPlugin final : public Object, public IGuiPlugin {
	public:
	inline static DialogPlugin *instance = nullptr;
	Dialogs dialogs;
	GUI_PLUGIN_NAME(Custom_TxtImportDialogs) { GUI_PLUGIN_DEPEND(Custom_AutomationFixturePlugin); }
	void Load(bool, bool) override {
		instance = this;
		GetNativeServiceSubstitution()->Substitute(&dialogs, false);
	}
	void Unload(bool, bool) override { GetNativeServiceSubstitution()->Unsubstitute(&dialogs); }
};
GUI_REGISTER_PLUGIN(DialogPlugin)
class Fixture final : public INativeControllerListener {
	std::string error, observation;
	MainQueue queue{[this](auto const& failure) { error = FailureText(failure); }};
	AppRuntime runtime;
	SubtitleDocument document;
	GuiWindow owner{theme::ThemeName::Window};
	std::unique_ptr<StyleManagerDialog> manager;
	agi::ui::UiActivationScope activation;
	Dialogs& dialogs;
	std::vector<std::string> baseline_events, baseline_styles;
	std::map<std::string, GuiButton *> controls;
	bool running = false, observing = false;
	int sequence = 0, generations = 0, captures = 0, text_captures = 0, input_sequence = 0;
	GuiWindow *capture_window = nullptr;
	std::vector<std::string> Events() const {
		std::vector<std::string> values;
		for (auto const& line : document.ReadOnlyFile()->Events)
			values.push_back(std::to_string(line.Id) + " " + line.GetEntryData());
		return values;
	}
	std::vector<std::string> Styles() const {
		std::vector<std::string> values;
		for (auto const& style : document.ReadOnlyFile()->Styles)
			values.push_back(style.GetEntryData());
		return values;
	}
	void Trace(char const *event) {
		auto *button = manager ? manager->GetButton("currentImport") : nullptr;
		std::ofstream output("import-input-trace.jsonl", std::ios::app);
		output << R"({"sequence":)" << input_sequence++ << R"(,"tick_ms":)" << GetTickCount64() << R"(,"event":)" << Json(event)
			   << R"(,"file_request_active":)" << (dialogs.request_active ? "true" : "false")
			   << R"(,"file_result":)" << (dialogs.file_result ? (*dialogs.file_result ? "true" : "false") : "null")
			   << R"(,"chooser":)" << (dialogs.chooser ? "true" : "false")
			   << R"(,"manager_enabled":)" << (manager && manager->GetWindow()->GetEnabled() ? "true" : "false")
			   << R"(,"manager_native_enabled":)" << (manager && manager->GetWindow()->GetNativeWindow()->IsEnabled() ? "true" : "false")
			   << R"(,"import_enabled":)" << (button && button->GetVisuallyEnabled() ? "true" : "false")
			   << R"(,"importing":)" << (manager && manager->IsImporting() ? "true" : "false")
			   << R"(,"blocking":)" << (manager && manager->IsBlockingOwner() ? "true" : "false") << "}\n";
	}
	void InstallTextCapture() {
		auto *dialog = manager ? manager->GetTextImportOptionsDialog() : nullptr;
		auto *target = dialog && dialog->GetWindow()->GetOpening() ? dialog->GetWindow() : nullptr;
		if (!target) {
			capture_window = nullptr;
			return;
		}
		if (capture_window == target)
			return;
		capture_window = target;
		target->GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([this, target](auto *, GuiKeyEventArgs& args) {
			if (args.code != VKEY::KEY_F10 || args.ctrl || args.alt || args.shift || args.osSuper)
				return;
			args.handled = true;
			try {
				CaptureWindow(*target, text_captures == 0 ? "txt-options.bmp" : "txt-draft.bmp");
				++text_captures;
			}
			catch (...) {
				error = FailureText(std::current_exception());
				std::ofstream("capture-error.txt") << error << '\n';
			}
		});
	}
	void Observe() {
		Require(error.empty(), error.c_str());
		auto *txt = manager ? manager->GetTextImportOptionsDialog() : nullptr;
		bool txt_open = txt && txt->GetWindow()->GetOpening();
		auto *prompt = manager ? manager->GetPromptWindow() : nullptr;
		bool manager_open = manager && manager->GetWindow()->GetOpening();
		auto& window = dialogs.chooser ? *dialogs.chooser : txt_open   ? *txt->GetWindow()
														: prompt       ? *prompt
														: manager_open ? *manager->GetWindow()
																	   : owner;
		auto const minimum = window.GetBoundsComposition()->GetCachedMinSize();
		auto *native = window.GetNativeWindow();
		auto const actual = native->GetClientSize();
		auto const requested = native->Convert(minimum);
		bool geometry_ready = minimum.x > 0 && minimum.y > 0 && actual.x.value >= requested.x.value && actual.y.value >= requested.y.value;
		bool const chooser_loading = dialogs.view_model && dialogs.view_model->GetIsLoadingFiles();
		bool file_accept_enabled = false;
		std::string file_name_text, chooser_folder;
		if (auto folder = dialogs.view_model ? dialogs.view_model->GetSelectedFolder() : Ptr<IFileDialogFolder>{}) {
			auto relative = std::filesystem::path(folder->GetFullPath().Buffer()).lexically_relative(std::filesystem::current_path());
			chooser_folder = Narrow(WString(relative.c_str()));
		}
		std::ostringstream out;
		out << "{\"open\":" << (txt_open ? "true" : "false") << ",\"chooser\":" << (dialogs.chooser ? "true" : "false")
			<< R"(,"file_request_active":)" << (dialogs.request_active ? "true" : "false")
			<< R"(,"text_captures":)" << text_captures
			<< ",\"manager_open\":" << (manager_open ? "true" : "false") << ",\"prompt\":" << (prompt ? "true" : "false")
			<< ",\"importing\":" << (manager && manager->IsImporting() ? "true" : "false") << ",\"blocking\":" << (manager && manager->IsBlockingOwner() ? "true" : "false")
			<< ",\"owner_enabled\":" << (owner.GetEnabled() ? "true" : "false") << ",\"manager_enabled\":" << (manager_open && manager->GetWindow()->GetEnabled() ? "true" : "false")
			<< ",\"separator\":" << Json(GetTextImportActorSeparator()) << ",\"comment\":" << Json(GetTextImportCommentStarter())
			<< ",\"blank\":" << (GetTextImportIncludeBlank() ? "true" : "false")
			<< ",\"field_separator\":" << Json(txt_open ? Narrow(txt->GetActorSeparator()->GetText()) : "")
			<< ",\"field_comment\":" << Json(txt_open ? Narrow(txt->GetCommentStarter()->GetText()) : "")
			<< ",\"field_blank\":" << (txt_open && txt->GetIncludeBlank()->GetSelected() ? "true" : "false")
			<< ",\"revision\":" << document.Revision() << ",\"can_undo\":" << (document.CanUndo() ? "true" : "false") << ",\"can_redo\":" << (document.CanRedo() ? "true" : "false")
			<< ",\"modified\":" << (document.IsModified() ? "true" : "false") << ",\"generations\":" << generations << ",\"captures\":" << captures << ",\"styles\":";
		Strings(out, Styles());
		out << ",\"events\":";
		Strings(out, Events());
		std::vector<std::string> names;
		if (prompt)
			for (auto const& item : manager->GetImportList()->GetItems())
				names.push_back(Narrow(item->GetText()));
		out << ",\"choices\":";
		Strings(out, names);
		out << R"(,"targets":{)";
		bool first = true;
		auto target = [&](char const *name, GuiWindow& window, GuiGraphicsComposition *node) {
			auto b = node->GetGlobalBounds();
			auto const size = window.GetClientSize();
			geometry_ready = geometry_ready && b.Width() > 0 && b.Height() > 0 && b.x1 >= 0 && b.y1 >= 0 && b.x2 <= size.x && b.y2 <= size.y;
			if (!first)
				out << ',';
			first = false;
			out << Json(name) << ":{\"window_title\":" << Json(Narrow(window.GetText())) << ",\"center\":[" << (b.x1 + b.x2) / 2 << ',' << (b.y1 + b.y2) / 2 << R"(],"bounds":{"x1":)" << b.x1 << ",\"y1\":" << b.y1 << ",\"x2\":" << b.x2 << ",\"y2\":" << b.y2 << "}}";
		};
		if (dialogs.chooser) {
			std::vector<GuiGraphicsComposition *> pending{window.GetBoundsComposition()};
			std::vector<GuiSinglelineTextBox *> fields;
			GuiButton *accept = nullptr, *cancel = nullptr;
			while (!pending.empty()) {
				auto *node = pending.back();
				pending.pop_back();
				if (auto *button = dynamic_cast<GuiButton *>(node->GetAssociatedControl())) {
					if (button->GetText() == L"Open")
						accept = button;
					if (button->GetText() == L"Cancel")
						cancel = button;
				}
				if (auto *field = dynamic_cast<GuiSinglelineTextBox *>(node->GetAssociatedControl()))
					if (std::ranges::find(fields, field) == fields.end())
						fields.push_back(field);
				for (auto *child : node->Children())
					pending.push_back(child);
			}
			Require(accept && cancel && fields.size() == 1, "SDK file chooser targets are not unique");
			file_accept_enabled = accept->GetVisuallyEnabled();
			file_name_text = Narrow(fields.front()->GetText());
			target("file_accept", window, accept->GetBoundsComposition());
			target("file_cancel", window, cancel->GetBoundsComposition());
			target("file_name", window, fields.front()->GetBoundsComposition());
		}
		else if (txt_open) {
			target("separator", window, txt->GetActorSeparator()->GetBoundsComposition());
			target("comment", window, txt->GetCommentStarter()->GetBoundsComposition());
			target("blank", window, txt->GetIncludeBlank()->GetBoundsComposition());
			target("accept", window, txt->GetAcceptButton()->GetBoundsComposition());
			target("cancel", window, txt->GetCancelButton()->GetBoundsComposition());
		}
		else if (prompt) {
			target("prompt_accept", window, manager->GetPromptAcceptButton()->GetBoundsComposition());
			target("prompt_cancel", window, manager->GetPromptCancelButton()->GetBoundsComposition());
			for (vint i = 0; i < manager->GetImportList()->GetItems().Count(); ++i)
				if (auto *node = manager->GetImportList()->GetArranger()->GetVisibleStyle(i))
					target(("choice" + std::to_string(i)).c_str(), window, node);
		}
		else {
			if (manager_open) {
				target("import", window, manager->GetButton("currentImport")->GetBoundsComposition());
				target("close", window, manager->GetButton("close")->GetBoundsComposition());
			}
			for (auto const& [name, control] : controls)
				target(name.c_str(), owner, control->GetBoundsComposition());
		}
		out << R"(},"geometry_ready":)" << (geometry_ready ? "true" : "false")
			<< R"(,"chooser_loading":)" << (chooser_loading ? "true" : "false")
			<< R"(,"file_accept_enabled":)" << (file_accept_enabled ? "true" : "false")
			<< R"(,"file_name_text":)" << Json(file_name_text)
			<< R"(,"chooser_folder":)" << Json(chooser_folder) << "}";
		if (out.str() != observation) {
			observation = out.str();
			PublishObservation(sequence++, observation);
		}
	}
	void GlobalTimer() override {
		if (!running || observing)
			return;
		observing = true;
		auto reset = agi::make_scope_exit([this] { observing = false; });
		try {
			InstallTextCapture();
			Observe();
		}
		catch (...) {
			error = FailureText(std::current_exception());
			std::ofstream("observer-fatal.txt") << error << '\n';
			owner.Close();
		}
	}
	void ParserResult() {
		AssFile parsed;
		auto *reader = SubtitleFormat::GetReader("source.txt", "UTF-8");
		reader->ReadFile(&parsed, "source.txt", {}, "UTF-8", {});
		std::ofstream result("parser-result.json");
		result << '[';
		bool first = true;
		for (auto const& line : parsed.Events) {
			if (!first)
				result << ',';
			first = false;
			result << "{\"actor\":" << Json(line.Actor.get()) << ",\"text\":" << Json(line.Text.get()) << ",\"comment\":" << (line.Comment ? "true" : "false") << '}';
		}
		result << ']';
	}

	public:
	explicit Fixture(Dialogs& dialogs) : dialogs(dialogs) {}
	~Fixture() override { dialogs.trace = {}; }
	void Run() {
		dialogs.trace = [this](char const *event) { Trace(event); };
		AppRuntimeInitOptions opts;
		opts.shell_mode = RuntimeShellMode::Gui;
		opts.path_overrides.user_directory = std::make_shared<agi::fs::path>(std::filesystem::current_path() / "profile/user");
		opts.path_overrides.local_directory = std::make_shared<agi::fs::path>(std::filesystem::current_path() / "profile/local");
		opts.path_overrides.allow_portable_config = false;
		opts.main_queue_hooks = queue.Hooks();
		opts.ui_timer_host = CreateUiTimerHost([this](auto const& e) { error = FailureText(e); });
		opts.initialize_commands = opts.initialize_ui_locale = opts.register_automation_script_factory = opts.warm_subtitles_provider_font_cache = opts.register_export_filters = opts.install_png_handler = false;
		std::string failure;
		Require(runtime.Initialize(std::move(opts), failure), failure.c_str());
		document.Load("input.ass");
		baseline_events = Events();
		baseline_styles = Styles();
		AssStyleStorage storage;
		storage.LoadCatalog("TXT");
		storage.clear();
		auto imported = document.ReadOnlyFile()->Styles.front();
		imported.name = "TXT imported";
		imported.fontsize = 47;
		imported.UpdateData();
		storage.push_back(std::make_unique<AssStyle>(imported));
		storage.Save();
		OPT_SET("Subtitle Format/TXT/Default Style Catalog")->SetString("Default");
		owner.SetText(L"TXT import owner");
		owner.SetClientSize(Size(1050, 780));
		int x = 10;
		for (auto name : {"open", "undo", "redo", "txt_catalog", "finish"}) {
			auto *button = new GuiButton(theme::ThemeName::Button);
			button->SetText(Wide(name));
			button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(x, 10), Size(95, 32)));
			x += 105;
			owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
			controls[name] = button;
		}
		controls["open"]->Clicked.AttachLambda([this](auto *, auto&) {
			if (manager && manager->IsOpen())
				return;
			manager = std::make_unique<StyleManagerDialog>(document, BuildFontFamilySelectionModel({}, true, {"Arial"}), CreateFileDialogService(owner, activation.GetLifetime()), CreateInteractionSink(owner, activation.GetLifetime()), CreateNotificationSink(owner, activation.GetLifetime()), [] {});
			auto *receiver = manager->GetButton("currentImport")->GetBoundsComposition()->GetEventReceiver();
			receiver->mouseEnter.AttachLambda([this](auto *, auto&) { Trace("import-enter"); });
			receiver->mouseLeave.AttachLambda([this](auto *, auto&) { Trace("import-leave"); });
			receiver->mouseDown.AttachLambda([this](auto *, auto&) { Trace("import-down"); });
			receiver->mouseUp.AttachLambda([this](auto *, auto&) { Trace("import-up"); });
			manager->GetButton("currentImport")->Clicked.AttachLambda([this](auto *, auto&) { Trace("import-clicked"); });
			++generations;
			manager->Show(owner);
			manager->GetWindow()->GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([this](auto *, GuiKeyEventArgs& e) {
				if (e.code == VKEY::KEY_F10) {
					CaptureWindow(*manager->GetWindow(), "manager.bmp");
					++captures;
				}
			});
		});
		controls["txt_catalog"]->Clicked.AttachLambda([](auto *, auto&) { OPT_SET("Subtitle Format/TXT/Default Style Catalog")->SetString("TXT"); });
		controls["undo"]->Clicked.AttachLambda([this](auto *, auto&) { document.Undo(); });
		controls["redo"]->Clicked.AttachLambda([this](auto *, auto&) { document.Redo(); });
		controls["finish"]->Clicked.AttachLambda([this](auto *, auto&) { owner.Close(); });
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) { running = false; manager.reset(); activation.Deactivate(); queue.Flush(); });
		GetCurrentController()->CallbackService()->InstallListener(this);
		auto uninstall = agi::make_scope_exit([this] { GetCurrentController()->CallbackService()->UninstallListener(this); });
		running = true;
		GetApplication()->Run(&owner);
		queue.Flush();
		Require(error.empty(), error.c_str());
		Require(Events() == baseline_events && document.CanUndo() && !document.CanRedo() && document.IsModified(), "TXT import changed original events or final history");
		ParserResult();
		document.SaveAs("final.ass");
		std::ofstream("final-state.json") << observation;
		runtime.Shutdown();
		std::ofstream("fixture-result.txt") << "STATUS passed\nnormal_exit=true\n";
	}
};
}
void GuiMain() {
	try {
		RequireIsolatedKeyDesktop();
		auto *plugin = AutomationFixturePlugin::instance;
		auto *dialogs = DialogPlugin::instance;
		Require(plugin && dialogs && GetCurrentController()->AutomationService() == &plugin->automation && GetCurrentController()->ClipboardService() == &plugin->clipboard && GetCurrentController()->DialogService() == &dialogs->dialogs, "TXT fixture service identity mismatch");
		std::ifstream transport("transport.txt");
		std::string mode;
		int port;
		transport >> mode >> port;
		Require(mode == "http", "TXT fixture requires HTTP");
		windows::StartWindowsHttpAutomationService(L"Automation/AegisubColourFixture", port);
		auto stop = agi::make_scope_exit([] { windows::StopWindowsHttpAutomationService(); });
		Fixture fixture(dialogs->dialogs);
		fixture.Run();
	}
	catch (...) {
		std::ofstream("fixture-result.txt") << "STATUS failed\n"
											<< FailureText(std::current_exception()) << '\n';
	}
}
