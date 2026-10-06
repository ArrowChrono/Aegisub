#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style_storage.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/style_manager_dialog.h"
#include "ui/gacui/style_editor_dialog.h"
#include "ui/gacui/subtitle_loader.h"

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

class ManagerDialogsPlugin : public Object, public IGuiPlugin {
	public:
	inline static ManagerDialogsPlugin *instance = nullptr;
	ObservedDialogs dialogs;
	GUI_PLUGIN_NAME(Custom_ManagerDialogsPlugin) {
		GUI_PLUGIN_DEPEND(Custom_AutomationFixturePlugin);
	}
	void Load(bool, bool) override {
		instance = this;
		GetNativeServiceSubstitution()->Substitute(&dialogs, false);
	}
	void Unload(bool, bool) override { GetNativeServiceSubstitution()->Unsubstitute(&dialogs); }
};
GUI_REGISTER_PLUGIN(ManagerDialogsPlugin)

class Fixture final : public INativeControllerListener {
	std::string error, last_observation;
	MainQueue queue{[this](std::exception_ptr const& failure) { error = FailureText(failure); }};
	AppRuntime runtime;
	agi::ui::UiActivationScope owner_activation;
	SubtitleDocument document;
	SubtitleLoader loader;
	GuiWindow owner{theme::ThemeName::Window};
	GuiButton *open = nullptr;
	std::unique_ptr<EditorWindow> editor;
	ObservedDialogs& dialogs;
	std::vector<std::string> baseline_styles, baseline_events, expected_storage;
	std::size_t baseline_revision = 0;
	static constexpr bool expected_can_redo = false;
	static constexpr double expected_current_fontsize = 24, expected_storage_fontsize = 36;
	double baseline_current_fontsize = 0, baseline_storage_fontsize = 0;
	bool running = false, in_observation = false;
	int sequence = 0, opens = 0, generations = 0;
	bool full = false, singleton = true;
	std::vector<std::string> full_final;

	std::vector<std::string> Styles() const {
		std::vector<std::string> values;
		for (auto const& style : document.ReadOnlyFile()->Styles)
			values.push_back(style.GetEntryData());
		return values;
	}
	std::vector<std::string> Events() const {
		std::vector<std::string> values;
		for (auto const& line : document.ReadOnlyFile()->Events)
			values.push_back(std::to_string(line.Id) + ' ' + line.GetEntryData());
		return values;
	}
	std::vector<std::string> Storage(std::string const& name = {}) const {
		AssStyleStorage stored;
		stored.LoadCatalog(name.empty() ? document.StyleManagerCatalog() : name);
		std::vector<std::string> values;
		for (auto const& style : stored)
			values.push_back(style->GetEntryData());
		return values;
	}
	void Strings(std::ostream& output, std::vector<std::string> const& values) {
		output << '[';
		for (std::size_t i = 0; i < values.size(); ++i) {
			if (i)
				output << ',';
			output << Json(values[i]);
		}
		output << ']';
	}
	void Target(std::ostream& output, char const *name, GuiWindow& window, GuiGraphicsComposition *composition, bool item = false) {
		Require(composition != nullptr, "Actual Manager target composition is missing");
		auto bounds = composition->GetGlobalBounds();
		Require(bounds.Width() > 0 && bounds.Height() > 0, "Actual Manager target bounds are empty");
		output << Json(name) << R"(:{"window_title":)" << Json(Narrow(window.GetText()))
			   << R"(,"kind":")" << (item ? "composition" : "control") << R"(","center":[)"
			   << (bounds.x1 + bounds.x2) / 2 << ',' << (bounds.y1 + bounds.y2) / 2 << R"(],"bounds":{"x1":)"
			   << bounds.x1 << R"(,"y1":)" << bounds.y1 << R"(,"x2":)" << bounds.x2 << R"(,"y2":)" << bounds.y2 << "}}";
	}
	GuiButton *MessageButton(char const *label) {
		std::vector<GuiGraphicsComposition *> pending{dialogs.message->GetBoundsComposition()};
		while (!pending.empty()) {
			auto *node = pending.back();
			pending.pop_back();
			if (auto *button = dynamic_cast<GuiButton *>(node->GetAssociatedControl())) {
				auto text = Narrow(button->GetText());
				if (text == label || text == std::string("&") + label)
					return button;
			}
			for (auto *child : node->Children())
				pending.push_back(child);
		}
		return nullptr;
	}
	void Observe() {
		Require(error.empty(), error.c_str());
		auto *manager = editor->GetStyleManagerDialog();
		bool const manager_open = manager && manager->GetWindow()->GetOpening();
		bool const message_open = dialogs.message && dialogs.message->GetOpening();
		auto *prompt = manager_open ? manager->GetPromptWindow() : nullptr;
		auto *style = manager_open ? manager->GetStyleEditor() : nullptr;
		bool const style_open = style && style->GetWindow()->GetOpening();
		auto& window = message_open ? *dialogs.message : prompt     ? *prompt
													 : style_open   ? *style->GetWindow()
													 : manager_open ? *manager->GetWindow()
																	: owner;
		window.ForceCalculateSizeImmediately();
		auto client = window.GetClientSize();
		auto minimum = window.GetBoundsComposition()->GetCachedMinSize();
		auto *native = window.GetNativeWindow();
		auto native_client = native->GetClientSize();
		auto native_minimum = native->Convert(minimum);
		bool const geometry_ready = native_client.x.value >= native_minimum.x.value && native_client.y.value >= native_minimum.y.value;
		std::ostringstream output;
		output << R"({"open":false,"style_open":)" << (style_open ? "true" : "false") << R"(,"prompt_open":)" << (prompt ? "true" : "false") << R"(,"manager_open":)" << (manager_open ? "true" : "false")
			   << R"(,"message_open":)" << (message_open ? "true" : "false") << R"(,"request_active":)" << (dialogs.request_active ? "true" : "false")
			   << R"(,"geometry_ready":)" << (geometry_ready ? "true" : "false") << R"(,"client_size":[)" << client.x << ',' << client.y
			   << R"(],"minimum_size":[)" << minimum.x << ',' << minimum.y << ']'
			   << R"(,"native_client_size":[)" << native_client.x.value << ',' << native_client.y.value
			   << R"(],"native_minimum_size":[)" << native_minimum.x.value << ',' << native_minimum.y.value << ']'
			   << R"(,"message_created":)" << dialogs.created << R"(,"message_returned":)" << dialogs.returned
			   << R"(,"capture_error":)" << Json(dialogs.capture_error) << R"(,"captures":)";
		Strings(output, dialogs.captures);
		output << R"(,"message_title":)" << Json(dialogs.message_model ? Narrow(dialogs.message_model->GetTitle()) : std::string{})
			   << R"(,"message_text":)" << Json(dialogs.message_model ? Narrow(dialogs.message_model->GetText()) : std::string{})
			   << R"(,"last_result":)" << static_cast<int>(dialogs.last_result) << R"(,"owner_enabled":)" << (owner.GetEnabled() ? "true" : "false")
			   << R"(,"manager_enabled":)" << (manager_open && manager->GetWindow()->GetEnabled() ? "true" : "false")
			   << R"(,"blocking":)" << (manager_open && manager->IsBlockingOwner() ? "true" : "false")
			   << R"(,"manager_absent":)" << (!manager ? "true" : "false") << R"(,"opens":)" << opens << R"(,"generations":)" << generations << R"(,"singleton":)" << (singleton ? "true" : "false")
			   << R"(,"catalog":)" << Json(document.StyleManagerCatalog()) << R"(,"catalogs":)";
		Strings(output, AssStyleStorage::GetCatalogs());
		output << R"(,"default_storage":)";
		Strings(output, Storage("Default"));
		output << R"(,"review_storage":)";
		Strings(output, Storage("HTTP Review"));
		output << R"(,"draft_fontsize":)" << (style_open ? style->Draft().fontsize : 0)
			   << R"(,"prompt_text":)" << Json(prompt ? Narrow(manager->GetCatalogNameEditor()->GetText()) : std::string{})
			   << R"(,"revision":)" << document.Revision() << R"(,"baseline_revision":)" << baseline_revision
			   << R"(,"baseline_current_fontsize":)" << baseline_current_fontsize << R"(,"baseline_storage_fontsize":)" << baseline_storage_fontsize
			   << R"(,"can_undo":)" << (document.CanUndo() ? "true" : "false") << R"(,"modified":)" << (document.IsModified() ? "true" : "false")
			   << R"(,"can_redo":)" << (document.CanRedo() ? "true" : "false")
			   << R"(,"styles":)";
		Strings(output, Styles());
		output << R"(,"storage":)";
		Strings(output, Storage());
		output << R"(,"events":)";
		Strings(output, Events());
		output << R"(,"current_items":)";
		std::vector<std::string> items;
		if (manager_open)
			for (auto const& item : manager->GetCurrentList()->GetItems())
				items.push_back(Narrow(item->GetText()));
		Strings(output, items);
		output << R"(,"current_selected":[)";
		if (manager_open) {
			bool first = true;
			for (auto index : manager->GetCurrentList()->GetSelectedItems()) {
				if (!first)
					output << ',';
				output << index;
				first = false;
			}
		}
		output << R"(],"storage_selected":[)";
		if (manager_open) {
			bool first = true;
			for (auto index : manager->GetStorageList()->GetSelectedItems()) {
				if (!first)
					output << ',';
				output << index;
				first = false;
			}
		}
		output << R"(],"events_unchanged":)" << (Events() == baseline_events ? "true" : "false") << R"(,"targets":{)";
		if (message_open && geometry_ready) {
			auto *yes = MessageButton("Yes"), *no = MessageButton("No");
			Require(yes && no, "SDK MessageBox did not expose actual Yes/No controls");
			Target(output, "message_yes", window, yes->GetBoundsComposition());
			output << ',';
			Target(output, "message_no", window, no->GetBoundsComposition());
		}
		else if (prompt && geometry_ready) {
			Target(output, "prompt_entry", window, manager->GetCatalogNameEditor()->GetBoundsComposition());
			output << ',';
			Target(output, "prompt_accept", window, manager->GetPromptAcceptButton()->GetBoundsComposition());
			output << ',';
			Target(output, "prompt_cancel", window, manager->GetPromptCancelButton()->GetBoundsComposition());
		}
		else if (style_open && geometry_ready) {
			Target(output, "fontsize", window, style->GetControl("fontsize")->GetBoundsComposition());
			output << ',';
			Target(output, "style_cancel", window, style->GetControl("cancel")->GetBoundsComposition());
		}
		else if (manager_open && geometry_ready) {
			bool first = true;
			auto emit = [&](char const *name, GuiGraphicsComposition *node, bool item = false) { if (!first) output << ','; Target(output, name, window, node, item); first = false; };
			for (vint i = 0; i < manager->GetCurrentList()->GetItems().Count(); ++i)
				emit(("current" + std::to_string(i)).c_str(), manager->GetCurrentList()->GetArranger()->GetVisibleStyle(i), true);
			for (vint i = 0; i < manager->GetStorageList()->GetItems().Count(); ++i)
				emit(("storage" + std::to_string(i)).c_str(), manager->GetStorageList()->GetArranger()->GetVisibleStyle(i), true);
			for (auto name : {"currentTransfer", "storageTransfer", "currentTop", "currentEdit", "catalogNew", "close"})
				emit(name, manager->GetButton(name)->GetBoundsComposition());
			emit("catalog", manager->GetCatalogControl()->GetBoundsComposition());
			output << ',';
			Target(output, "open", owner, open->GetBoundsComposition());
			output << ',';
			Target(output, "undo", owner, editor->GetButton(EditorAction::Undo)->GetBoundsComposition());
			output << ',';
			Target(output, "redo", owner, editor->GetButton(EditorAction::Redo)->GetBoundsComposition());
		}
		else if (geometry_ready)
			Target(output, "open", owner, open->GetBoundsComposition());
		output << "}}";
		auto snapshot = output.str();
		if (snapshot != last_observation) {
			PublishObservation(sequence, snapshot);
			last_observation = snapshot;
			++sequence;
		}
	}
	void GlobalTimer() override {
		if (!running || in_observation)
			return;
		in_observation = true;
		auto finish = agi::make_scope_exit([this] { in_observation = false; });
		try {
			Observe();
		}
		catch (...) {
			error = FailureText(std::current_exception());
			std::ofstream("fixture-result.txt") << "STATUS failed\nmanager-observation=" << error << '\n';
			if (dialogs.request_active)
				std::terminate();
			owner.Close();
		}
	}

	public:
	explicit Fixture(ObservedDialogs& dialogs) : dialogs(dialogs) {}
	void Run() {
		std::ifstream scenario("scenario.txt");
		std::string kind;
		scenario >> kind;
		full = kind == "full";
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
		document.Load("manager-input.ass");
		document.SelectMouse(2);
		auto current_style = document.ActiveStyle();
		Require(current_style && current_style->name == "Default" && current_style->fontsize == expected_current_fontsize,
				"Repository pilot seed did not select the independently expected 24-point Default style");
		baseline_current_fontsize = current_style->fontsize;
		baseline_styles = Styles();
		baseline_events = Events();
		baseline_revision = document.Revision();
		Require(document.CanRedo() == expected_can_redo, "Freshly loaded pilot document unexpectedly has redo history");
		AssStyleStorage storage;
		storage.LoadCatalog("Default");
		storage.clear();
		auto stored = *current_style;
		stored.fontsize = expected_storage_fontsize;
		stored.UpdateData();
		baseline_storage_fontsize = stored.fontsize;
		std::ofstream("pilot-baseline.json") << R"({"current_style_name":"Default","current_fontsize":)" << baseline_current_fontsize
											 << R"(,"storage_fontsize":)" << baseline_storage_fontsize << R"(,"can_redo":false,"revision":)" << baseline_revision << '}';
		expected_storage = {stored.GetEntryData()};
		storage.push_back(std::make_unique<AssStyle>(stored));
		if (full) {
			AssStyle spare("Style: HTTP Spare,Arial,42,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,2,10,10,10,1");
			storage.push_back(std::make_unique<AssStyle>(spare));
			expected_storage.push_back(spare.GetEntryData());
			Require(baseline_styles.size() == 3 && document.ReadOnlyFile()->Styles.back().name == "HTTP Spare" && document.ReadOnlyFile()->Styles.back().fontsize == 28, "Full scenario independent Spare seed is absent");
			full_final = {spare.GetEntryData(), baseline_styles[0], baseline_styles[1]};
		}
		storage.Save();
		owner.SetText(L"Automation manager owner");
		owner.SetClientSize(Size(1100, 850));
		open = new GuiButton(theme::ThemeName::Button);
		open->SetText(L"Open manager");
		open->GetBoundsComposition()->SetExpectedBounds(Rect(Point(20, 20), Size(160, 40)));
		owner.GetContainerComposition()->AddChild(open->GetBoundsComposition());
		auto *panel = new GuiCustomControl(theme::ThemeName::CustomControl);
		panel->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 80, 0, 0));
		owner.GetContainerComposition()->AddChild(panel->GetBoundsComposition());
		editor = std::make_unique<EditorWindow>(owner, document, loader, nullptr, CreateInteractionSink(owner, owner_activation.GetLifetime()), [this](auto const& caught) { error = FailureText(caught); }, panel);
		open->Clicked.AttachLambda([this](auto *, auto&) {
			try {
				auto *before = editor->GetStyleManagerDialog();
				bool was_open = before && before->IsOpen();
				Require(editor->OpenStyleManager(BuildFontFamilySelectionModel({}, true, {"Arial"})), "Production Manager entry rejected the pilot document");
				++opens;
				if (was_open)
					singleton = singleton && editor->GetStyleManagerDialog() == before;
				else
					++generations;
			}
			catch (...) {
				error = FailureText(std::current_exception());
				std::ofstream("fixture-result.txt") << "STATUS failed\nopen-manager=" << error << '\n';
				owner.Close();
			}
		});
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) {
			running = false;
			if (dialogs.request_active) {
				std::ofstream("fixture-result.txt") << "STATUS failed\nOwner close while synchronous SDK message request is active\n";
				std::terminate();
			}
			editor.reset();
			owner_activation.Deactivate();
			loader.CancelAndWait();
			queue.Flush();
		});
		GetCurrentController()->CallbackService()->InstallListener(this);
		auto uninstall = agi::make_scope_exit([this] { running = false; GetCurrentController()->CallbackService()->UninstallListener(this); });
		running = true;
		GetApplication()->Run(&owner);
		queue.Flush();
		Require(error.empty(), error.c_str());
		if (full) {
			Require(dialogs.created == 3 && dialogs.returned == 3 && dialogs.last_result == INativeDialogService::SelectNo && !dialogs.request_active, "Full HTTP Manager decisions did not complete");
			Require(Styles() == full_final && Storage("Default") == expected_storage && Storage("HTTP Review") == std::vector<std::string>{baseline_styles[0], baseline_styles[2]} && Events() == baseline_events && document.Revision() == baseline_revision + 6 && document.CanUndo() && !document.CanRedo() && document.IsModified() && generations == 2 && opens == 3 && singleton, "Full Manager final data/history/lifecycle mismatch");
		}
		else {
			Require(dialogs.created == 1 && dialogs.returned == 1 && dialogs.last_result == INativeDialogService::SelectNo && !dialogs.request_active, "HTTP pilot did not complete the real synchronous SDK MessageBox No decision");
			Require(Styles() == baseline_styles && Storage() == expected_storage && Events() == baseline_events && document.Revision() == baseline_revision && !document.CanUndo() && document.CanRedo() == expected_can_redo && !document.IsModified(), "Pilot No decision changed actual storage/document/history");
		}
		std::ostringstream final;
		final << R"({"normal_exit":true,"message_created":)" << dialogs.created << R"(,"message_returned":)" << dialogs.returned
			  << R"(,"request_active":)" << (dialogs.request_active ? "true" : "false") << R"(,"last_result":)" << static_cast<int>(dialogs.last_result)
			  << R"(,"revision":)" << document.Revision() << R"(,"can_undo":)" << (document.CanUndo() ? "true" : "false")
			  << R"(,"can_redo":)" << (document.CanRedo() ? "true" : "false") << R"(,"modified":)" << (document.IsModified() ? "true" : "false")
			  << R"(,"catalog":)" << Json(document.StyleManagerCatalog()) << R"(,"styles":)";
		Strings(final, Styles());
		final << R"(,"default_storage":)";
		Strings(final, Storage("Default"));
		final << R"(,"review_storage":)";
		Strings(final, Storage("HTTP Review"));
		final << R"(,"events":)";
		Strings(final, Events());
		final << R"(,"captures":)";
		Strings(final, dialogs.captures);
		final << R"(,"capture_error":)" << Json(dialogs.capture_error) << '}';
		std::ofstream("final-summary.json") << final.str();
		std::ofstream("state.json") << last_observation;
		runtime.Shutdown();
		std::ofstream("fixture-result.txt") << "STATUS passed\nscope=" << (full ? "manager_representative_http" : "manager_messagebox_boundary_pilot") << "\nnormal_exit=true\n";
	}
};
}

void GuiMain() {
	try {
		RequireIsolatedKeyDesktop();
		auto *plugin = AutomationFixturePlugin::instance;
		auto *manager_plugin = ManagerDialogsPlugin::instance;
		Require(plugin && manager_plugin, "Manager fixture plugins are missing");
		Require(GetCurrentController()->AutomationService() == &plugin->automation && plugin->automation.Available() && GetCurrentController()->ClipboardService() == &plugin->clipboard,
				"Mandatory owned Manager automation/clipboard identity mismatch");
		Require(GetCurrentController()->DialogService() == &manager_plugin->dialogs, "Mandatory Manager-only SDK dialog substitution identity mismatch");
		std::ifstream settings("transport.txt");
		std::string mode;
		int port = 0;
		settings >> mode >> port;
		Require(mode == "http", "Manager MessageBox boundary pilot requires HTTP");
		std::unique_ptr<Fixture> fixture;
		bool started = false;
		auto stop = agi::make_scope_exit([&] { if (started) windows::StopWindowsHttpAutomationService(); });
		windows::StartWindowsHttpAutomationService(L"Automation/AegisubColourFixture", port);
		started = true;
		fixture = std::make_unique<Fixture>(manager_plugin->dialogs);
		fixture->Run();
	}
	catch (...) {
		std::ofstream("fixture-result.txt", std::ios::app) << "STATUS failed\n"
														   << FailureText(std::current_exception()) << '\n';
	}
}
