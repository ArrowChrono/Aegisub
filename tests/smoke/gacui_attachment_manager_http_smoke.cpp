#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_attachment.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_info.h"
#include "ass_style.h"
#include "options.h"
#include "ui/gacui/attachment_manager_dialog.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/subtitle_loader.h"
#include <set>
#include <limits>
#include <locale>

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
	std::ostringstream output;
	output << '"';
	for (unsigned char byte : text) {
		if (byte == '"' || byte == '\\')
			output << '\\' << byte;
		else if (byte < 32)
			output << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<int>(byte) << std::dec;
		else
			output << byte;
	}
	output << '"';
	return output.str();
}
std::string FullModel(AssFile const& file) {
	std::ostringstream output;
	output.imbue(std::locale::classic());
	output << std::setprecision(std::numeric_limits<double>::max_digits10);
	auto entries = [&](auto const& group) {
		output << '[';
		bool first = true;
		for (auto const& entry : group) {
			if (!first)
				output << ',';
			first = false;
			output << Json(entry.GetEntryData());
		}
		output << ']';
	};
	output << R"({"Info":)";
	entries(file.Info);
	output << R"(,"Styles":)";
	entries(file.Styles);
	output << R"(,"Events":)";
	entries(file.Events);
	output << R"(,"Attachments":)";
	entries(file.Attachments);
	output << R"(,"Extradata":[)";
	bool first = true;
	for (auto const& entry : file.Extradata) {
		if (!first)
			output << ',';
		first = false;
		output << R"({"id":)" << entry.id << R"(,"key":)" << Json(entry.key) << R"(,"value":)" << Json(entry.value) << '}';
	}
	output << R"(],"next_extradata_id":)" << file.next_extradata_id << R"(,"Properties":{)";
	auto const& properties = file.Properties;
	output << R"("automation_scripts":)" << Json(properties.automation_scripts)
		   << R"(,"export_filters":)" << Json(properties.export_filters)
		   << R"(,"export_encoding":)" << Json(properties.export_encoding)
		   << R"(,"style_storage":)" << Json(properties.style_storage)
		   << R"(,"audio_file":)" << Json(properties.audio_file)
		   << R"(,"video_file":)" << Json(properties.video_file)
		   << R"(,"timecodes_file":)" << Json(properties.timecodes_file)
		   << R"(,"keyframes_file":)" << Json(properties.keyframes_file)
		   << R"(,"secondary_subtitles_file":)" << Json(properties.secondary_subtitles_file)
		   << R"(,"automation_settings":{)";
	first = true;
	for (auto const& [key, value] : properties.automation_settings) {
		if (!first)
			output << ',';
		first = false;
		output << Json(key) << ':' << Json(value);
	}
	output << R"(},"video_zoom":)" << properties.video_zoom << R"(,"ar_value":)" << properties.ar_value
		   << R"(,"scroll_position":)" << properties.scroll_position << R"(,"active_row":)" << properties.active_row
		   << R"(,"ar_mode":)" << properties.ar_mode << R"(,"video_position":)" << properties.video_position << "}}";
	return output.str();
}
class Dialogs final : public FakeDialogService {
	GuiWindow *Observe(GuiWindow *created, Ptr<IFileDialogViewModel> model) {
		file = created;
		file_model = std::move(model);
		created->WindowClosed.AttachLambda([this, created](auto *, auto&) { if (file == created) file = nullptr; });
		return created;
	}
	GuiWindow *CreateOpenFileDialog(Ptr<IFileDialogViewModel> model, WString const& initial) override {
		return Observe(FakeDialogService::CreateOpenFileDialog(model, initial), model);
	}
	GuiWindow *CreateSaveFileDialog(Ptr<IFileDialogViewModel> model, WString const& initial) override {
		return Observe(FakeDialogService::CreateSaveFileDialog(model, initial), model);
	}

	public:
	GuiWindow *file = nullptr;
	Ptr<IFileDialogViewModel> file_model;
	bool active = false, accepted = false, save = false;
	int returned = 0;
	std::string filter;
	std::vector<std::string> names;
	bool ShowFileDialog(INativeWindow *window, collections::List<WString>& selections, vint& filter_index, FileDialogTypes type,
						WString const& title, WString const& initial_name, WString const& initial_directory,
						WString const& default_extension, WString const& wildcard, FileDialogOptions options) override {
		active = true;
		save = type == FileDialogSave;
		filter = Narrow(wildcard);
		auto finish = agi::make_scope_exit([this] { active = false; });
		accepted = FakeDialogService::ShowFileDialog(window, selections, filter_index, type, title, initial_name, initial_directory, default_extension, wildcard, options);
		names.clear();
		for (auto const& name : selections)
			names.push_back(Narrow(name));
		++returned;
		return accepted;
	}
};
class DialogPlugin final : public Object, public IGuiPlugin {
	public:
	inline static DialogPlugin *instance = nullptr;
	Dialogs dialogs;
	GUI_PLUGIN_NAME(Custom_AttachmentDialogsPlugin) { GUI_PLUGIN_DEPEND(Custom_AutomationFixturePlugin); }
	void Load(bool, bool) override {
		instance = this;
		GetNativeServiceSubstitution()->Substitute(&dialogs, false);
	}
	void Unload(bool, bool) override { GetNativeServiceSubstitution()->Unsubstitute(&dialogs); }
};
GUI_REGISTER_PLUGIN(DialogPlugin)

class Fixture final : public INativeControllerListener {
	std::string error, last;
	MainQueue queue{[this](auto const& failure) { error = FailureText(failure); }};
	AppRuntime runtime;
	agi::ui::UiActivationScope activation;
	SubtitleDocument document;
	SubtitleLoader loader;
	GuiWindow owner{theme::ThemeName::Window};
	std::unique_ptr<EditorWindow> editor;
	std::map<std::string, GuiButton *> commands;
	bool running = false;
	int sequence = 0, captures = 0, open_attempts = 0;
	std::chrono::steady_clock::time_point started;
	std::vector<GuiControl *> Controls(GuiWindow& window) const {
		std::vector<GuiGraphicsComposition *> pending{window.GetBoundsComposition()};
		std::set<GuiControl *> found;
		while (!pending.empty()) {
			auto *node = pending.back();
			pending.pop_back();
			if (auto *control = node->GetAssociatedControl(); control && control->GetRelatedControlHost() == &window)
				found.insert(control);
			for (auto *child : node->Children())
				pending.push_back(child);
		}
		return {found.begin(), found.end()};
	}
	void CaptureKey(GuiWindow& window) {
		window.GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([this, &window](auto *, GuiKeyEventArgs& args) {
			if (args.code != VKEY::KEY_F10 || args.ctrl || args.alt || args.shift || args.handled)
				return;
			args.handled = true;
			try {
				CaptureWindow(window, "attachments-" + std::to_string(++captures) + ".bmp");
			}
			catch (...) {
				error = FailureText(std::current_exception());
			}
		});
	}
	void Observe() {
		auto *dialog = editor->GetAttachmentManagerDialog();
		bool const open = dialog && dialog->GetWindow()->GetOpening();
		auto& dialogs = DialogPlugin::instance->dialogs;
		bool const file_open = dialogs.file && dialogs.file->GetOpening();
		GuiSinglelineTextBox *filename = nullptr;
		std::ostringstream output;
		output << R"({"open":)" << (open ? "true" : "false") << R"(,"file_open":)" << (file_open ? "true" : "false")
			   << R"(,"file_active":)" << (dialogs.active ? "true" : "false") << R"(,"file_accepted":)" << (dialogs.accepted ? "true" : "false")
			   << R"(,"file_returned":)" << dialogs.returned << R"(,"file_filter":)" << Json(dialogs.filter)
			   << R"(,"file_multiple":)" << (file_open && dialogs.file_model->GetEnabledMultipleSelection() ? "true" : "false")
			   << R"(,"file_loading":)" << (file_open && dialogs.file_model->GetIsLoadingFiles() ? "true" : "false")
			   << R"(,"owner_enabled":)" << (owner.GetEnabled() ? "true" : "false") << R"(,"revision":)" << document.Revision()
			   << R"(,"modified":)" << (document.IsModified() ? "true" : "false") << R"(,"can_undo":)" << (document.CanUndo() ? "true" : "false")
			   << R"(,"can_redo":)" << (document.CanRedo() ? "true" : "false") << R"(,"captureDone":)" << captures << R"(,"error":)" << Json(error)
			   << R"(,"open_attempts":)" << open_attempts << R"(,"owner_draft":)" << (editor->HasDraft() ? "true" : "false")
			   << R"(,"attachment_command_enabled":)" << (editor->QueryCommand("subtitle/attachment").enabled ? "true" : "false")
			   << R"(,"owner_start_text":)" << Json(Narrow(editor->GetStartEditor()->GetText()))
			   << R"(,"owner_end_text":)" << Json(Narrow(editor->GetEndEditor()->GetText()))
			   << R"(,"model_start":)" << document.ActiveLine()->Start.GetMillisecond()
			   << R"(,"model_end":)" << document.ActiveLine()->End.GetMillisecond()
			   << R"(,"fonts_destination":)" << Json(OPT_GET("Path/Fonts Collector Destination")->GetString())
			   << R"(,"full_model":)" << Json(FullModel(*document.ReadOnlyFile()))
			   << R"(,"attachments":[)";
		bool first = true;
		for (auto const& attachment : document.ReadOnlyFile()->Attachments) {
			if (!first)
				output << ',';
			first = false;
			output << R"({"name":)" << Json(attachment.GetFileName(true)) << R"(,"extracted_name":)" << Json(attachment.GetFileName())
				   << R"(,"group":)" << Json(attachment.GroupHeader()) << R"(,"size":)" << attachment.GetSize() << R"(,"encoded":)" << Json(attachment.GetEntryData()) << '}';
		}
		output << R"(],"selected":[)";
		if (open)
			for (vint i = 0; i < dialog->GetList()->GetSelectedItems().Count(); ++i) {
				if (i)
					output << ',';
				output << dialog->GetList()->GetSelectedItems()[i];
			}
		output << R"(],"buttons":{)";
		if (open) {
			first = true;
			for (auto name : {"attachFont", "attachGraphics", "extract", "delete", "help", "close"}) {
				if (!first)
					output << ',';
				first = false;
				output << Json(name) << ':' << (dialog->GetButton(name)->GetEnabled() ? "true" : "false");
			}
		}
		output << R"(},"displayed_sizes":[)";
		if (open)
			for (vint i = 0; i < dialog->GetList()->GetItems().Count(); ++i) {
				if (i)
					output << ',';
				output << Json(Narrow(dialog->GetList()->GetItems().Get(i)->GetSubItems().Get(0)));
			}
		output << R"(],"targets":{)";
		first = true;
		bool geometry = true;
		auto target = [&](std::string const& name, GuiWindow& window, GuiGraphicsComposition *node) {
			auto b = node->GetGlobalBounds();
			auto size = window.GetClientSize();
			geometry = geometry && window.GetOpening() && window.GetNativeWindow()->IsVisible() && node->GetRelatedControlHost() == &window && b.Width() > 0 && b.Height() > 0 && b.x1 >= 0 && b.y1 >= 0 && b.x2 <= size.x && b.y2 <= size.y;
			if (b.Width() <= 0 || b.Height() <= 0)
				return;
			if (!first)
				output << ',';
			first = false;
			output << Json(name) << R"(:{"window_title":)" << Json(Narrow(window.GetText())) << R"(,"kind":"control","center":[)" << (b.x1 + b.x2) / 2 << ',' << (b.y1 + b.y2) / 2
				   << R"(],"bounds":{"x1":)" << b.x1 << R"(,"y1":)" << b.y1 << R"(,"x2":)" << b.x2 << R"(,"y2":)" << b.y2 << "}}";
		};
		if (file_open && !dialogs.file_model->GetIsLoadingFiles()) {
			for (auto *control : Controls(*dialogs.file)) {
				if (auto *field = dynamic_cast<GuiSinglelineTextBox *>(control)) {
					Require(!filename, "SDK FileName control is not unique");
					filename = field;
					target("fileName", *dialogs.file, field->GetBoundsComposition());
				}
				if (auto *button = dynamic_cast<GuiButton *>(control)) {
					auto text = Narrow(button->GetText());
					if (text == "Open" || text == "&Open" || text == "Save" || text == "&Save")
						target("fileAccept", *dialogs.file, button->GetBoundsComposition());
					if (text == "Cancel" || text == "&Cancel")
						target("fileCancel", *dialogs.file, button->GetBoundsComposition());
				}
			}
		}
		else if (open) {
			target("list", *dialog->GetWindow(), dialog->GetList()->GetBoundsComposition());
			for (auto name : {"attachFont", "attachGraphics", "extract", "delete", "help", "close"})
				target(name, *dialog->GetWindow(), dialog->GetButton(name)->GetBoundsComposition());
			for (vint i = 0; i < dialog->GetList()->GetItems().Count(); ++i)
				if (auto *row = dialog->GetList()->GetArranger()->GetVisibleStyle(i))
					target("row" + std::to_string(i), *dialog->GetWindow(), row);
		}
		else {
			for (auto const& [name, button] : commands)
				target(name, owner, button->GetBoundsComposition());
			target("ownerBody", owner, editor->GetTextEditor()->GetBoundsComposition());
			target("ownerStart", owner, editor->GetStartEditor()->GetBoundsComposition());
			target("ownerEnd", owner, editor->GetEndEditor()->GetBoundsComposition());
		}
		output << R"(},"file_name_text":)" << Json(filename ? Narrow(filename->GetText()) : "") << R"(,"geometry_ready":)" << (geometry ? "true" : "false") << '}';
		if (output.str() != last) {
			last = output.str();
			PublishObservation(sequence++, last);
		}
	}

	public:
	void GlobalTimer() override {
		if (!running)
			return;
		try {
			Require(std::chrono::steady_clock::now() - started < std::chrono::seconds(80), "Fixture exceeded its total deadline");
			Require(error.empty(), error.c_str());
			Observe();
		}
		catch (...) {
			error = FailureText(std::current_exception());
			std::ofstream("fixture-result.txt") << "STATUS failed\n"
												<< error;
			owner.Close();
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
		OPT_SET("Path/Fonts Collector Destination")->SetString(".");
		document.Load("input.ass");
		owner.SetText(L"Automation attachment manager owner");
		owner.SetClientSize(Size(1100, 850));
		editor = std::make_unique<EditorWindow>(owner, document, loader, nullptr, CreateInteractionSink(owner, activation.GetLifetime()), [this](auto const& e) { error = FailureText(e); });
		int x = 10;
		for (auto name : {"open", "finish"}) {
			auto *button = new GuiButton(theme::ThemeName::Button);
			button->SetText(Wide(name));
			button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(x, 810), Size(110, 32)));
			x += 120;
			owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
			commands[name] = button;
		}
		commands.at("open")->Clicked.AttachLambda([this](auto *, auto&) { ++open_attempts; Require(editor->ExecuteCommand("subtitle/attachment"), "Production attachment command failed"); if (auto *dialog = editor->GetAttachmentManagerDialog(); dialog && dialog->IsOpen()) CaptureKey(*dialog->GetWindow()); });
		commands.at("finish")->Clicked.AttachLambda([this](auto *, auto&) { document.SaveAs("final.ass"); owner.Close(); });
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) { running=false; editor.reset(); activation.Deactivate(); loader.CancelAndWait(); queue.Flush(); });
		GetCurrentController()->CallbackService()->InstallListener(this);
		auto cleanup = agi::make_scope_exit([this] { running=false; GetCurrentController()->CallbackService()->UninstallListener(this); });
		running = true;
		started = std::chrono::steady_clock::now();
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
		Require(AutomationFixturePlugin::instance && DialogPlugin::instance, "Owned attachment fixture plugins missing");
		std::ifstream settings("transport.txt");
		std::string mode;
		int port = 0;
		settings >> mode >> port;
		Require(mode == "http", "Attachment scenario requires real HTTP transport");
		windows::StartWindowsHttpAutomationService(L"Automation/AegisubColourFixture", port);
		auto cleanup = agi::make_scope_exit([] { windows::StopWindowsHttpAutomationService(); });
		Fixture fixture;
		fixture.Run();
	}
	catch (...) {
		std::ofstream("fixture-result.txt", std::ios::app) << "STATUS failed\n"
														   << FailureText(std::current_exception());
	}
}
