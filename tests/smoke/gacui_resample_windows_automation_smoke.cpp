#include "gacui_automation_fixture.h"
#include <algorithm>
#include <string_view>
#include <set>
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "options.h"
#include <libaegisub/fs.h>
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_info.h"
#include "ass_style.h"
#include <libaegisub/exception.h>
#include "ui/gacui/editor_window.h"
#include "ui/gacui/resample_dialog.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/workspace_window.h"
#include "ui/gacui/workspace_media_commands.h"
#include "ui/gacui/video_window.h"
#include "ui/gacui/playback_controller.h"
#include "ui/gacui/ui_services.h"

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
		++file_created;
		auto *created_window = file_window;
		file_window->WindowClosed.AttachLambda([this, created_window](auto *, auto&) { if (file_window == created_window) file_window = nullptr; });
		return file_window;
	}
	GuiWindow *CreateMessageBoxDialog(Ptr<IMessageBoxDialogViewModel> model) override {
		message_model = model;
		message = FakeDialogService::CreateMessageBoxDialog(model);
		++created;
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
	GuiWindow *file_window = nullptr;
	Ptr<IFileDialogViewModel> file_model;
	bool file_request_active = false, file_accepted = false;
	int file_created = 0, file_returned = 0;
	std::vector<std::string> selected_names;
	bool ShowFileDialog(INativeWindow *window, collections::List<WString>& selection, vint& filter_index, FileDialogTypes type,
						WString const& title, WString const& initial_name, WString const& initial_directory, WString const& default_extension,
						WString const& filter, FileDialogOptions options) override {
		file_request_active = true;
		file_accepted = false;
		selected_names.clear();
		auto finish = agi::make_scope_exit([this] { file_request_active = false; });
		file_accepted = FakeDialogService::ShowFileDialog(window, selection, filter_index, type, title, initial_name, initial_directory, default_extension, filter, options);
		++file_returned;
		for (auto const& name : selection)
			selected_names.push_back(Narrow(name));
		return file_accepted;
	}
	Ptr<IMessageBoxDialogViewModel> message_model;
	bool request_active = false;
	int created = 0, returned = 0;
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

class ResampleDialogsPlugin : public Object, public IGuiPlugin {
	public:
	inline static ResampleDialogsPlugin *instance = nullptr;
	ObservedDialogs dialogs;
	GUI_PLUGIN_NAME(Custom_ResampleDialogsPlugin) {
		GUI_PLUGIN_DEPEND(Custom_AutomationFixturePlugin);
	}
	void Load(bool, bool) override {
		instance = this;
		GetNativeServiceSubstitution()->Substitute(&dialogs, false);
	}
	void Unload(bool, bool) override { GetNativeServiceSubstitution()->Unsubstitute(&dialogs); }
};
GUI_REGISTER_PLUGIN(ResampleDialogsPlugin)

std::string ErrorText(std::exception_ptr const& failure) {
	try {
		std::rethrow_exception(failure);
	}
	catch (agi::Exception const& error) {
		return error.GetMessage();
	}
	catch (vl::Exception const& error) {
		return Narrow(error.Message());
	}
	catch (...) {
		return FailureText(failure);
	}
}
class Fixture final : public INativeControllerListener {
	std::string fatal, last_observation, capture_error;
	MainQueue queue{[this](auto const& failure) { fatal = ErrorText(failure); }};
	AppRuntime runtime;
	SubtitleDocument document;
	SubtitleLoader loader;
	GuiWindow owner{theme::ThemeName::Window};
	agi::ui::UiActivationScope owner_activation;
	std::unique_ptr<WorkspaceWindow> workspace;
	ObservedDialogs& dialogs;
	std::vector<std::string> errors, captures;
	std::vector<int> baseline_ids;
	aegisub::presentation::Revision baseline_revision = 0;
	int sequence = 0, generations = 0, external_edits = 0, external_video_changes = 0;
	bool running = false, observing = false;
	GuiButton *ResampleButton() const {
		for (auto const& [name, button] : workspace->Editor().GetMainToolbarButtons())
			if (name == "tool/resampleres")
				return button;
		throw std::runtime_error("Actual production Resample toolbar binding is absent");
	}
	void Strings(std::ostream& output, std::vector<std::string> const& values) const {
		output << '[';
		for (std::size_t i = 0; i < values.size(); ++i) {
			if (i)
				output << ',';
			output << Json(values[i]);
		}
		output << ']';
	}
	void Document(std::ostream& output) const {
		std::vector<std::string> info, styles, events, extradata, event_extradata, addresses;
		for (auto const& value : document.ReadOnlyFile()->Info)
			info.push_back(value.GetEntryData());
		for (auto const& value : document.ReadOnlyFile()->Styles)
			styles.push_back(value.GetEntryData());
		for (auto const& value : document.ReadOnlyFile()->Events) {
			events.push_back(value.GetEntryData());
			std::string references;
			for (auto id : value.ExtradataIds.get()) {
				if (!references.empty())
					references += ',';
				references += std::to_string(id);
			}
			event_extradata.push_back(references);
			addresses.push_back(std::to_string(reinterpret_cast<std::uintptr_t>(&value)));
		}
		for (auto const& entry : document.ReadOnlyFile()->Extradata)
			extradata.push_back(std::to_string(entry.id) + '|' + entry.key + '|' + entry.value);
		output << R"("revision":)" << document.Revision() << R"(,"baseline_revision":)" << baseline_revision
			   << R"(,"can_undo":)" << (document.CanUndo() ? "true" : "false") << R"(,"can_redo":)" << (document.CanRedo() ? "true" : "false")
			   << R"(,"modified":)" << (document.IsModified() ? "true" : "false") << R"(,"info":)";
		Strings(output, info);
		output << R"(,"styles":)";
		Strings(output, styles);
		output << R"(,"events":)";
		Strings(output, events);
		output << R"(,"extradata":)";
		Strings(output, extradata);
		output << R"(,"event_extradata":)";
		Strings(output, event_extradata);
		output << R"(,"event_addresses":)";
		Strings(output, addresses);
		output << R"(,"rows":[)";
		bool first_row = true;
		for (auto const& event : document.ReadOnlyFile()->Events) {
			if (!first_row)
				output << ',';
			output << event.Row;
			first_row = false;
		}
		output << R"(],"ids":[)";
		bool first = true;
		for (auto const& event : document.ReadOnlyFile()->Events) {
			if (!first)
				output << ',';
			output << event.Id;
			first = false;
		}
		output << R"(],"active_row":)" << document.ActiveRow() << R"(,"anchor_row":)" << document.AnchorRow() << R"(,"selected_rows":[)";
		for (std::size_t i = 0; i < document.SelectedRows().size(); ++i) {
			if (i)
				output << ',';
			output << document.SelectedRows()[i];
		}
		auto selection = document.TextSelection();
		output << R"(],"text_selection":[)" << selection.insertion_point << ',' << selection.selection_start << ',' << selection.selection_end << ']';
	}
	void Target(std::ostream& output, char const *name, GuiWindow& window, GuiGraphicsComposition *node) const {
		Require(node != nullptr, "Actual target composition is absent");
		Require(window.GetOpening() && window.GetNativeWindow() && window.GetNativeWindow()->IsVisible() && node->GetRelatedControlHost() == &window, "Target is not in its actual open native host");
		auto b = node->GetGlobalBounds();
		Require(b.Width() > 0 && b.Height() > 0, "Actual target geometry is empty");
		output << Json(name) << R"(:{"window_title":)" << Json(Narrow(window.GetText())) << R"(,"window_id":)" << Json(std::to_string(reinterpret_cast<std::uintptr_t>(window.GetNativeWindow()))) << R"(,"kind":"control","center":[)"
			   << (b.x1 + b.x2) / 2 << ',' << (b.y1 + b.y2) / 2 << R"(],"bounds":{"x1":)" << b.x1 << R"(,"y1":)" << b.y1 << R"(,"x2":)" << b.x2 << R"(,"y2":)" << b.y2 << "}}";
	}
	GuiButton *WindowButton(GuiWindow& window, char const *text) const {
		std::vector<GuiGraphicsComposition *> pending{window.GetBoundsComposition()};
		while (!pending.empty()) {
			auto *node = pending.back();
			pending.pop_back();
			if (auto *button = dynamic_cast<GuiButton *>(node->GetAssociatedControl())) {
				auto label = Narrow(button->GetText());
				if (label == text || label == std::string("&") + text)
					return button;
			}
			for (auto *child : node->Children())
				pending.push_back(child);
		}
		return nullptr;
	}
	GuiWindow *Hosted(GuiControl *control) const {
		if (!control || !control->GetVisible())
			return nullptr;
		for (auto *parent = control->GetParent(); parent; parent = parent->GetParent())
			if (!parent->GetVisible())
				return nullptr;
		auto *host = dynamic_cast<GuiWindow *>(control->GetRelatedControlHost());
		return host && host->GetOpening() && host->GetNativeWindow() && host->GetNativeWindow()->IsVisible() ? host : nullptr;
	}
	GuiSinglelineTextBox *FileNameBox() const {
		std::set<GuiSinglelineTextBox *> fields;
		std::vector<GuiGraphicsComposition *> pending{dialogs.file_window->GetBoundsComposition()};
		while (!pending.empty()) {
			auto *node = pending.back();
			pending.pop_back();
			if (auto *field = dynamic_cast<GuiSinglelineTextBox *>(node->GetAssociatedControl()); field && Hosted(field) == dialogs.file_window)
				fields.insert(field);
			for (auto *child : node->Children())
				pending.push_back(child);
		}
		Require(fields.size() == 1, "Stock SDK file picker did not uniquely expose its actual FileName text control");
		return *fields.begin();
	}

	void HookDialog() {
		auto *dialog = workspace->Editor().GetResampleDialog();
		if (!dialog || !dialog->GetWindow()->GetOpening())
			return;
		int const generation = ++generations;
		auto *window = dialog->GetWindow();
		window->GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([this, window, generation](auto *, GuiKeyEventArgs& args) {
			if (args.ctrl || args.alt || args.shift || args.osSuper || args.handled)
				return;
			if (args.code == VKEY::KEY_F8) {
				args.handled = true;
				if (++external_video_changes != 1) {
					fatal = "Duplicate external video close";
					return;
				}
				workspace->Video().Close();
			}
			if (args.code == VKEY::KEY_F9) {
				args.handled = true;
				if (++external_edits != 1) {
					fatal = "Duplicate external fixture commit";
					return;
				}
				document.ApplyScriptProperties({{"Title", "External revision guard"}});
			}
			if (args.code == VKEY::KEY_F10) {
				args.handled = true;
				try {
					auto path = "resample-" + std::to_string(generation) + ".bmp";
					CaptureWindow(*window, path);
					captures.push_back(path);
				}
				catch (...) {
					capture_error = FailureText(std::current_exception());
				}
			}
		});
	}

	void Observe() {
		Require(fatal.empty(), fatal.c_str());
		auto *dialog = workspace->Editor().GetResampleDialog();
		bool const form_open = dialog && dialog->GetWindow()->GetOpening();
		bool const message_open = dialogs.message && dialogs.message->GetOpening();
		bool const file_open = dialogs.file_window && dialogs.file_window->GetOpening();
		auto *video_item = workspace->MediaCommands().GetMenuItem("video/open");
		auto *video_popup = Hosted(video_item);
		auto& window = message_open ? *dialogs.message : file_open ? *dialogs.file_window
													 : form_open   ? *dialog->GetWindow()
													 : video_popup ? *video_popup
																   : owner;
		auto *native = window.GetNativeWindow();
		auto minimum = native->Convert(window.GetBoundsComposition()->GetCachedMinSize());
		auto client = native->GetClientSize();
		bool const ready = client.x.value >= minimum.x.value && client.y.value >= minimum.y.value;
		bool const file_loading = file_open && dialogs.file_model->GetIsLoadingFiles();
		auto *file_name = file_open && ready && !file_loading ? FileNameBox() : nullptr;
		auto *file_accept = file_open && ready && !file_loading ? WindowButton(*dialogs.file_window, "Open") : nullptr;
		std::ostringstream output;
		output << R"({"open":false,"style_open":false,"resample_open":)" << (form_open ? "true" : "false")
			   << R"(,"resample_pending":)" << (dialog && dialog->IsOpen() && !form_open ? "true" : "false")
			   << R"(,"generation":)" << generations << R"(,"external_edits":)" << external_edits << R"(,"external_video_changes":)" << external_video_changes
			   << R"(,"owner_enabled":)" << (owner.GetEnabled() ? "true" : "false")
			   << R"(,"video_menu_open":)" << (video_popup ? "true" : "false")
			   << R"(,"file_open":)" << (file_open ? "true" : "false") << R"(,"file_request_active":)" << (dialogs.file_request_active ? "true" : "false")
			   << R"(,"file_created":)" << dialogs.file_created << R"(,"file_returned":)" << dialogs.file_returned
			   << R"(,"file_accepted":)" << (dialogs.file_accepted ? "true" : "false") << R"(,"file_loading":)" << (file_loading ? "true" : "false")
			   << R"(,"file_can_open":)" << (file_accept && file_accept->GetEnabled() ? "true" : "false")
			   << R"(,"file_name_text":)" << Json(file_name ? Narrow(file_name->GetText()) : std::string{})
			   << R"(,"geometry_ready":)" << (ready ? "true" : "false") << R"(,"native_client_size":[)" << client.x.value << ',' << client.y.value
			   << R"(],"native_minimum_size":[)" << minimum.x.value << ',' << minimum.y.value << R"(],"video_loaded":)" << (workspace->Video().Snapshot().loaded ? "true" : "false")
			   << R"(,"video_ready":)" << (workspace->Video().Snapshot().loaded && workspace->Video().Snapshot().subtitles_ready && !workspace->Video().Snapshot().frame_pending && !workspace->Video().Snapshot().subtitles_pending ? "true" : "false")
			   << R"(,"video_decoder":)" << Json(workspace->Video().Snapshot().decoder_name)
			   << R"(,"video_generation":)" << workspace->Video().Snapshot().source_generation
			   << R"(,"video_width":)" << workspace->Video().Snapshot().width << R"(,"video_height":)" << workspace->Video().Snapshot().height
			   << R"(,"playback_phase":)" << static_cast<int>(workspace->Playback().Snapshot().phase) << R"(,"video_source_matrix":)";
		auto details = workspace->Video().Details();
		output << Json(details ? details->source_matrix : std::string{}) << ',';
		Document(output);
		output << R"(,"errors":)";
		Strings(output, errors);
		auto folder = dialogs.file_model ? dialogs.file_model->GetSelectedFolder() : nullptr;
		output << R"(,"file_directory":)" << Json(folder ? Narrow(folder->GetFullPath()) : std::string{});
		output << R"(,"file_names":)";
		Strings(output, dialogs.selected_names);
		output << R"(,"captures":)";
		Strings(output, captures);
		output << R"(,"capture_error":)" << Json(capture_error) << R"(,"message_open":)" << (message_open ? "true" : "false")
			   << R"(,"request_active":)" << (dialogs.request_active ? "true" : "false") << R"(,"message_created":)" << dialogs.created << R"(,"message_returned":)" << dialogs.returned
			   << R"(,"message_title":)" << Json(dialogs.message_model ? Narrow(dialogs.message_model->GetTitle()) : std::string{});
		if (form_open) {
			auto const& value = dialog->Settings();
			output << R"(,"settings":{"source_x":)" << value.source_x << R"(,"source_y":)" << value.source_y << R"(,"dest_x":)" << value.dest_x << R"(,"dest_y":)" << value.dest_y
				   << R"(,"source_matrix":)" << static_cast<int>(value.source_matrix) << R"(,"dest_matrix":)" << static_cast<int>(value.dest_matrix) << R"(,"ar_mode":)" << static_cast<int>(value.ar_mode)
				   << R"(,"margins":[)" << value.margin[0] << ',' << value.margin[1] << ',' << value.margin[2] << ',' << value.margin[3] << R"(]},"controls":{)";
			bool first = true;
			for (auto name : {"sourceX", "sourceY", "destX", "destY", "marginLeft", "marginRight", "marginTop", "marginBottom", "sourceMatrix", "destMatrix", "stretch", "addBorder", "removeBorder", "manual", "symmetrical", "fromScript", "fromVideo", "accept", "cancel", "help"}) {
				if (!first)
					output << ',';
				first = false;
				auto *control = dialog->GetControl(name);
				output << Json(name) << R"(:{"text":)" << Json(Narrow(control->GetText())) << R"(,"enabled":)" << (control->GetEnabled() ? "true" : "false");
				if (auto *select = dynamic_cast<GuiSelectableButton *>(control))
					output << R"(,"selected":)" << (select->GetSelected() ? "true" : "false");
				output << '}';
			}
			output << '}';
		}
		output << R"(,"targets":{)";
		if (ready && message_open) {
			auto *no = WindowButton(window, "No");
			Require(no != nullptr, "Real SDK discard No target is absent");
			Target(output, "message_no", window, no->GetBoundsComposition());
		}
		else if (ready && file_open && !file_loading) {
			Require(file_name && file_accept, "Stock SDK file dialog did not expose actual FileName/Open controls");
			Target(output, "fileName", window, file_name->GetBoundsComposition());
			output << ',';
			Target(output, "fileOpen", window, file_accept->GetBoundsComposition());
		}
		else if (ready && form_open) {
			bool first = true;
			for (auto name : {"sourceX", "sourceY", "destX", "destY", "marginLeft", "marginRight", "marginTop", "marginBottom", "sourceMatrix", "destMatrix", "stretch", "addBorder", "removeBorder", "manual", "symmetrical", "fromScript", "fromVideo", "accept", "cancel", "help", "up0"}) {
				if (!first)
					output << ',';
				first = false;
				Target(output, name, window, dialog->GetControl(name)->GetBoundsComposition());
			}
		}
		else if (ready && !file_open) {
			bool first = true;
			auto emit = [&](char const *name, GuiControl *control) { if (auto *host = Hosted(control)) { if (!first) output << ','; first = false; Target(output, name, *host, control->GetBoundsComposition()); } };
			emit("resample", ResampleButton());
			emit("videoMenu", workspace->MediaCommands().GetMenuButton(false));
			if (video_popup)
				emit("videoOpen", video_item);
			emit("videoPlay", workspace->Video().GetButton(VideoAction::Play));
		}
		output << "}}";
		auto snapshot = output.str();
		if (snapshot != last_observation) {
			PublishObservation(sequence++, snapshot);
			last_observation = std::move(snapshot);
		}
	}
	void GlobalTimer() override {
		if (!running || observing)
			return;
		observing = true;
		auto finish = agi::make_scope_exit([this] { observing = false; });
		try {
			Observe();
		}
		catch (...) {
			fatal = ErrorText(std::current_exception());
			std::ofstream("fixture-result.txt") << "STATUS failed\n"
												<< fatal << '\n';
			if (dialogs.request_active || dialogs.file_request_active)
				std::terminate();
			owner.Close();
		}
	}

	public:
	explicit Fixture(ObservedDialogs& dialogs) : dialogs(dialogs) {}
	void Run() {
		std::filesystem::create_directories("profile/user");
		std::filesystem::create_directories("profile/local");
		AppRuntimeInitOptions options;
		options.shell_mode = RuntimeShellMode::Gui;
		options.path_overrides.user_directory = std::make_shared<agi::fs::path>(std::filesystem::current_path() / "profile/user");
		options.path_overrides.local_directory = std::make_shared<agi::fs::path>(std::filesystem::current_path() / "profile/local");
		options.path_overrides.allow_portable_config = false;
		options.main_queue_hooks = queue.Hooks();
		options.ui_timer_host = CreateUiTimerHost([this](auto const& error) { fatal = ErrorText(error); });
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string failure;
		Require(runtime.Initialize(std::move(options), failure), failure.c_str());
		OPT_SET("Video/Script Resolution Mismatch")->SetInt(0);
		OPT_SET("Path/Last/Video")->SetString(agi::fs::PathToString(std::filesystem::current_path()));
		std::ofstream video("resample.y4m", std::ios::binary);
		video << "YUV4MPEG2 W320 H180 F25:1 Ip A1:1 C420jpeg\n";
		std::string y(320 * 180, 16), uv(320 * 180 / 2, static_cast<char>(128));
		for (int frame = 0; frame < 600; ++frame)
			video << "FRAME\n"
				  << y << uv;
		video.close();
		Require(static_cast<bool>(video), "Failed to prepare independent YUV4MPEG fixture");
		document.Load("resample-input.ass");
		document.SelectMouse(2, {.ctrl = true});
		document.SetTextSelection({.insertion_point = 22, .selection_start = 17, .selection_end = 22});
		owner.SetText(L"Automation resample owner");
		owner.SetClientSize(Size(1200, 1000));
		auto files = CreateFileDialogService(owner, owner_activation.GetLifetime());
		workspace = std::make_unique<WorkspaceWindow>(owner, document, loader, files, CreateInteractionSink(owner, owner_activation.GetLifetime()), [this](auto const& error) { errors.push_back(ErrorText(error)); });
		workspace->SetDisplayMode(true, false);
		baseline_revision = document.Revision();
		for (auto const& event : document.ReadOnlyFile()->Events)
			baseline_ids.push_back(event.Id);
		Require(baseline_ids.size() == 3 && !document.CanUndo() && !document.CanRedo() && !document.IsModified(), "Independent resample fixture is not a clean three-event baseline");
		std::ostringstream baseline;
		baseline << '{';
		Document(baseline);
		baseline << '}';
		std::ofstream("resample-baseline.json") << baseline.str();
		ResampleButton()->Clicked.AttachLambda([this](auto *, auto&) { HookDialog(); });
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) {
			running = false;
			if (dialogs.request_active || dialogs.file_request_active) {
				std::ofstream("fixture-result.txt") << "STATUS failed\nOwner closed with live synchronous request\n";
				std::terminate();
			}
			workspace.reset();
			owner_activation.Deactivate();
			loader.CancelAndWait();
			queue.Flush();
		});
		GetCurrentController()->CallbackService()->InstallListener(this);
		auto uninstall = agi::make_scope_exit([this] { running=false; GetCurrentController()->CallbackService()->UninstallListener(this); });
		running = true;
		GetApplication()->Run(&owner);
		queue.Flush();
		Require(fatal.empty(), fatal.c_str());
		Require(errors.size() == 2 && std::ranges::all_of(errors, [](auto const& error) { return error.find("Subtitle or video state changed") != std::string::npos; }), "Expected document/video guarded rejections and no unrelated errors");
		std::vector<int> ids;
		for (auto const& event : document.ReadOnlyFile()->Events)
			ids.push_back(event.Id);
		Require(ids == baseline_ids && document.Revision() == baseline_revision + 5 && document.CanUndo() && !document.CanRedo() && document.IsModified() && external_edits == 1 && external_video_changes == 1 && generations == 9, "Final real resample transaction/history/IDs mismatch");
		Require(dialogs.file_created == 2 && dialogs.file_returned == 2 && dialogs.file_accepted && !dialogs.file_request_active && dialogs.selected_names.size() == 1 && std::filesystem::path(dialogs.selected_names.front()).filename() == "resample.y4m", "Real SDK file selection requests did not return the independently prepared video");
		Require(dialogs.created == 1 && dialogs.returned == 1 && dialogs.last_result == INativeDialogService::SelectNo && !dialogs.request_active, "Dirty owner did not return its real SDK discard No decision");
		std::ostringstream final;
		final << R"({"normal_exit":true,"message_created":)" << dialogs.created << R"(,"message_returned":)" << dialogs.returned << R"(,"file_created":)" << dialogs.file_created << R"(,"file_returned":)" << dialogs.file_returned << R"(,"file_accepted":)" << (dialogs.file_accepted ? "true" : "false") << R"(,"file_request_active":)" << (dialogs.file_request_active ? "true" : "false") << R"(,"file_names":)";
		Strings(final, dialogs.selected_names);
		final << ',';
		Document(final);
		final << '}';
		std::ofstream("final-summary.json") << final.str();
		std::ofstream("state.json") << last_observation;
		runtime.Shutdown();
		std::ofstream("fixture-result.txt") << "STATUS passed\nscope=resample_representative_http\nnormal_exit=true\n";
	}
};
}
void GuiMain() {
	try {
		RequireIsolatedKeyDesktop();
		auto *automation = AutomationFixturePlugin::instance;
		auto *plugin = ResampleDialogsPlugin::instance;
		Require(automation && plugin, "Resample automation plugins are missing");
		Require(GetCurrentController()->AutomationService() == &automation->automation && automation->automation.Available() && GetCurrentController()->ClipboardService() == &automation->clipboard && GetCurrentController()->DialogService() == &plugin->dialogs, "Mandatory owned resample HTTP/clipboard/dialog service identities mismatch");
		std::ifstream settings("transport.txt");
		std::string mode;
		int port = 0;
		settings >> mode >> port;
		Require(mode == "http", "Resample smoke requires real HTTP");
		bool started = false;
		std::unique_ptr<Fixture> fixture;
		auto stop = agi::make_scope_exit([&] { if(started)windows::StopWindowsHttpAutomationService(); });
		windows::StartWindowsHttpAutomationService(L"Automation/AegisubColourFixture", port);
		started = true;
		fixture = std::make_unique<Fixture>(plugin->dialogs);
		fixture->Run();
	}
	catch (...) {
		std::ofstream("fixture-result.txt", std::ios::app) << "STATUS failed\n"
														   << ErrorText(std::current_exception()) << '\n';
	}
}
