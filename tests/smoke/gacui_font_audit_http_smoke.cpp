#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style.h"
#include "options.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/font_portability_audit_dialog.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/ui_services.h"
#include "ui/gacui/workspace_window.h"
#include "ui/gacui/workspace_media_commands.h"
#include "font_family_catalog_cache.h"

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
std::string Json(std::string const& text) {
	std::string result = "\"";
	for (unsigned char c : text) {
		if (c == '"' || c == '\\')
			result += '\\';
		if (c == '\n')
			result += "\\n";
		else if (c == '\r')
			result += "\\r";
		else if (c == '\t')
			result += "\\t";
		else
			result += static_cast<char>(c);
	}
	return result + '"';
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
			if (auto *button = dynamic_cast<GuiButton *>(node->GetAssociatedControl()); button && button->GetText() == L"OK") {
				Require(!ok || ok == button, "SDK notification exposed multiple OK controls");
				ok = button;
			}
			for (auto *child : node->Children())
				pending.push_back(child);
		}
		Require(ok, "SDK notification did not construct a hosted OK control");
		ok_control = ok;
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
	GuiButton *ok_control = nullptr;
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

class FontAuditDialogsPlugin : public Object, public IGuiPlugin {
	public:
	inline static FontAuditDialogsPlugin *instance = nullptr;
	ObservedDialogs dialogs;
	GUI_PLUGIN_NAME(Custom_FontAuditDialogsPlugin) {
		GUI_PLUGIN_DEPEND(Custom_AutomationFixturePlugin);
	}
	void Load(bool, bool) override {
		instance = this;
		GetNativeServiceSubstitution()->Substitute(&dialogs, false);
	}
	void Unload(bool, bool) override { GetNativeServiceSubstitution()->Unsubstitute(&dialogs); }
};
GUI_REGISTER_PLUGIN(FontAuditDialogsPlugin)

class PrivateVariantFont {
	bool loaded = false;

	public:
	void Load() {
		Require(!loaded, "Private variant font was already registered");
		Require(AddFontResourceExW(L"variant-bold.ttf", FR_PRIVATE, nullptr) > 0, "prerequisite_missing: actual private bold-only font could not be registered");
		loaded = true;
		GdiFlush();
	}
	void Unload() {
		Require(loaded && RemoveFontResourceExW(L"variant-bold.ttf", FR_PRIVATE, nullptr) != FALSE, "Private variant font could not be unregistered");
		loaded = false;
		GdiFlush();
	}
	~PrivateVariantFont() {
		if (loaded)
			RemoveFontResourceExW(L"variant-bold.ttf", FR_PRIVATE, nullptr);
	}
};
class Fixture final : public INativeControllerListener {
	std::string error, previous;
	MainQueue queue{[this](auto const& e) { error = FailureText(e); }};
	PrivateVariantFont variant_font;
	AppRuntime runtime;
	SubtitleDocument document;
	SubtitleLoader loader;
	GuiWindow owner{theme::ThemeName::Window};
	agi::ui::UiActivationScope activation;
	std::unique_ptr<WorkspaceWindow> workspace;
	EditorWindow *editor = nullptr;
	GuiToolstripButton *file_menu = nullptr;
	std::map<std::string, GuiButton *> commands;
	GuiWindow *hooked = nullptr;
	int sequence = 0, generation = 0, captures = 0, external_edits = 0, audit_check_events = 0;
	bool running = false, observing = false;
	void Target(std::ostream& out, char const *name, GuiWindow& host, GuiControl *control) {
		auto *node = control->GetBoundsComposition();
		auto b = node->GetGlobalBounds();
		Require(host.GetOpening() && node->GetRelatedControlHost() == &host && b.Width() > 0 && b.Height() > 0, "Target has no native geometry");
		out << Json(name) << R"(:{"window_title":)" << Json(Narrow(host.GetText()))
			<< R"(,"center":[)" << (b.x1 + b.x2) / 2 << ',' << (b.y1 + b.y2) / 2
			<< R"(],"bounds":{"x1":)" << b.x1 << R"(,"y1":)" << b.y1 << R"(,"x2":)" << b.x2 << R"(,"y2":)" << b.y2 << "}}";
	}
	void Hook(GuiWindow& host) {
		if (hooked == &host)
			return;
		hooked = &host;
		++generation;
		auto *dialog = editor->GetFontPortabilityAuditDialog();
		Require(dialog && dialog->GetWindow() == &host, "Observed checklist belongs to a different font audit window");
		auto *checklist = dynamic_cast<GuiTextList *>(dialog->GetControl("findings"));
		Require(checklist, "Observed font audit has no native checklist");
		checklist->ItemChecked.AttachLambda([this](auto *, auto&) { ++audit_check_events; });
		host.WindowClosed.AttachLambda([this](auto *, auto&) { hooked = nullptr; });
		host.GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([this, host = &host](auto *, GuiKeyEventArgs& args) {
			if (args.code == VKEY::KEY_F9 && !args.ctrl && !args.alt && !args.shift && !args.osSuper && !args.handled) {
				args.handled = true;
				Require(external_edits == 0 && document.SelectedRows() == std::vector<int>{0, 2, 4}, "Stale-plan external mutation lost its noncontiguous selection authority");
				document.ApplyMetadata({.actor = std::string("External changed actor")});
				++external_edits;
			}
			if (args.code == VKEY::KEY_F12 && !args.ctrl && !args.alt && !args.shift && !args.osSuper && !args.handled) {
				args.handled = true;
				CaptureWindow(*host, "audit-" + std::to_string(++captures) + ".png");
			}
		});
	}
	void Observe() {
		queue.Flush();
		Require(error.empty(), error.c_str());
		auto *dialog = editor->GetFontPortabilityAuditDialog();
		bool open = dialog && dialog->GetWindow()->GetOpening();
		if (open)
			Hook(*dialog->GetWindow());
		auto& dialogs = FontAuditDialogsPlugin::instance->dialogs;
		Require(dialogs.capture_error.empty(), dialogs.capture_error.c_str());
		bool message = dialogs.message && dialogs.message->GetOpening();
		auto *file_item = workspace->MediaCommands().GetMenuItem("tool/font_portability_audit");
		auto *file_popup = file_menu->GetToolstripSubMenu();
		bool menu_open = file_popup && file_popup->GetOpening();
		auto& host = message ? *dialogs.message : open ? *dialog->GetWindow()
													   : owner;
		auto min = host.GetNativeWindow()->Convert(host.GetBoundsComposition()->GetCachedMinSize());
		auto client = host.GetNativeWindow()->GetClientSize();
		bool ready = client.x.value >= min.x.value && client.y.value >= min.y.value;
		std::ostringstream out;
		out << R"({"message":)" << (message ? "true" : "false") << R"(,"message_text":)" << Json(dialogs.message_model ? Narrow(dialogs.message_model->GetText()) : "")
			<< R"(,"message_returned":)" << dialogs.returned << R"(,"message_ok_clicked":)" << dialogs.ok_clicked << R"(,"message_captures":)" << dialogs.captures.size()
			<< R"(,"external_edits":)" << external_edits << R"(,"menu_open":)" << (menu_open ? "true" : "false") << R"(,"open":)" << (open ? "true" : "false") << R"(,"pending":)" << (dialog && dialog->IsOpen() && !open ? "true" : "false")
			<< R"(,"geometry_ready":)" << (ready ? "true" : "false") << R"(,"owner_enabled":)" << (owner.GetEnabled() ? "true" : "false")
			<< R"(,"generation":)" << generation << R"(,"captures":)" << captures << R"(,"audit_check_events":)" << audit_check_events << R"(,"revision":)" << document.Revision()
			<< R"(,"committed_revision":)" << document.CommittedRevision()
			<< R"(,"can_undo":)" << (document.CanUndo() ? "true" : "false") << R"(,"can_redo":)" << (document.CanRedo() ? "true" : "false")
			<< R"(,"modified":)" << (document.IsModified() ? "true" : "false") << R"(,"active":)" << document.ActiveRow()
			<< R"(,"body":)" << Json(Narrow(editor->GetTextEditor()->GetText())) << R"(,"start":)" << Json(Narrow(editor->GetStartEditor()->GetText()))
			<< R"(,"end":)" << Json(Narrow(editor->GetEndEditor()->GetText())) << R"(,"error":)" << Json(error) << R"(,"selected":[)";
		bool first = true;
		for (auto row : document.SelectedRows()) {
			if (!first)
				out << ',';
			first = false;
			out << row;
		}
		out << R"(],"entries":[)";
		first = true;
		for (auto const& style : document.ReadOnlyFile()->Styles) {
			if (!first)
				out << ',';
			first = false;
			out << Json(style.GetEntryData());
		}
		for (auto const& line : document.ReadOnlyFile()->Events) {
			if (!first)
				out << ',';
			first = false;
			out << Json(line.GetEntryData());
		}
		out << ']';
		if (open) {
			out << R"(,"filter":)" << static_cast<int>(dialog->CurrentFilter()) << R"(,"selected_names":)" << dialog->Selection().SelectedNameCount()
				<< R"(,"selected_variants":)" << dialog->Selection().SelectedVariantCount() << R"(,"summary":)" << Json(dialog->SummaryText())
				<< R"(,"details":)" << Json(dialog->DetailsText()) << R"(,"findings":[)";
			first = true;
			for (auto const& row : dialog->FindingsText()) {
				if (!first)
					out << ',';
				first = false;
				out << Json(row);
			}
			auto const& plan = dialog->Plan();
			auto const& selection = dialog->Selection();
			out << R"(],"name_target":)" << Json(plan.options.name_target == FontNameNormalizationTarget::Localized ? "localized" : "english")
				<< R"(,"allow_explicit":)" << (plan.options.variant.allow_replace_explicit ? "true" : "false")
				<< R"(,"details_control_text":)" << Json(Narrow(dialog->GetControl("details")->GetText()))
				<< R"(,"summary_control_text":)" << Json(Narrow(dialog->GetControl("summary")->GetText()))
				<< R"(,"name_findings":[)";
			for (std::size_t index = 0; index < plan.names.changes.size(); ++index) {
				if (index)
					out << ',';
				auto const& change = plan.names.changes[index];
				out << R"({"kind":)" << Json(change.source.kind == FontNameSourceKind::Style ? "style" : "override")
					<< R"(,"entry_index":)" << change.source.entry_index << R"(,"override_index":)" << change.source.override_index
					<< R"(,"style":)" << Json(change.source.style) << R"(,"comment":)" << (change.source.comment ? "true" : "false")
					<< R"(,"current_name":)" << Json(change.current_name) << R"(,"recommended_name":)" << Json(change.recommended_name)
					<< R"(,"safe":)" << (change.safe_to_apply ? "true" : "false") << R"(,"reason":)" << Json(change.reason_code)
					<< R"(,"selected":)" << (selection.IsNameSelected(index) ? "true" : "false") << '}';
			}
			out << R"(],"variant_findings":[)";
			for (std::size_t index = 0; index < plan.variants.findings.size(); ++index) {
				if (index)
					out << ',';
				auto const& finding = plan.variants.findings[index];
				out << R"({"kind":)" << Json(finding.source.kind == FontVariantAuditSourceKind::Style ? "style" : "override")
					<< R"(,"entry_index":)" << finding.source.entry_index << R"(,"override_index":)" << finding.source.fn_override_index
					<< R"(,"style":)" << Json(finding.source.style) << R"(,"comment":)" << (finding.source.comment ? "true" : "false")
					<< R"(,"in_transform":)" << (finding.source.in_transform ? "true" : "false") << R"(,"family":)" << Json(finding.family)
					<< R"(,"safe":)" << (finding.safe_to_apply ? "true" : "false") << R"(,"reason":)" << Json(finding.reason_code)
					<< R"(,"selected":)" << (selection.IsVariantSelected(index) ? "true" : "false") << '}';
			}
			auto *checklist = dynamic_cast<GuiTextList *>(dialog->GetControl("findings"));
			Require(checklist, "Font audit findings are not a native checklist");
			out << R"(],"finding_selected_index":)" << checklist->GetSelectedItemIndex() << R"(,"checklist":[)";
			for (vint index = 0; index < checklist->GetItems().Count(); ++index) {
				if (index)
					out << ',';
				auto const& item = checklist->GetItems().Get(index);
				out << R"({"text":)" << Json(Narrow(item->GetText())) << R"(,"checked":)" << (item->GetChecked() ? "true" : "false") << '}';
			}
			out << R"(],"controls":{)";
			first = true;
			for (auto name : {"localized", "english", "allowExplicit", "selectSafe", "clear", "apply", "cancel"}) {
				if (!first)
					out << ',';
				first = false;
				auto *control = dialog->GetControl(name);
				out << Json(name) << R"(:{"enabled":)" << (control->GetEnabled() ? "true" : "false");
				if (auto *flag = dynamic_cast<GuiSelectableButton *>(control))
					out << R"(,"selected":)" << (flag->GetSelected() ? "true" : "false");
				out << '}';
			}
			out << '}';
		}
		out << R"(,"targets":{)";
		first = true;
		if (ready && message) {
			Target(out, "messageOk", host, dialogs.ok_control);
		}
		else if (ready && menu_open) {
			Target(out, "fileAudit", *file_popup, file_item);
		}
		else if (ready && open) {
			for (auto name : {"filter", "localized", "english", "allowExplicit", "findings", "selectSafe", "clear", "apply", "cancel"}) {
				if (!first)
					out << ',';
				first = false;
				Target(out, name, host, dialog->GetControl(name));
			}
		}
		else if (ready) {
			Target(out, "fileMenu", owner, file_menu);
			out << ',';
			for (auto const& [name, button] : commands) {
				if (!first)
					out << ',';
				first = false;
				Target(out, name.c_str(), owner, button);
			}
			out << ',';
			Target(out, "body", owner, editor->GetTextEditor());
			out << ',';
			Target(out, "start", owner, editor->GetStartEditor());
			out << ',';
			Target(out, "end", owner, editor->GetEndEditor());
		}
		out << "}}";
		auto current = out.str();
		if (current != previous) {
			PublishObservation(sequence++, current);
			previous = std::move(current);
		}
	}

	public:
	void GlobalTimer() override {
		if (!running || observing)
			return;
		observing = true;
		auto finish = agi::make_scope_exit([this] { observing = false; });
		try {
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
		options.ui_timer_host = CreateUiTimerHost([this](auto const& e) { error = FailureText(e); });
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string failure;
		variant_font.Load();
		Require(runtime.Initialize(std::move(options), failure), failure.c_str());
		font_family_catalog_cache::Invalidate();
		OPT_SET("Subtitle/Font/Prefer Localized Family Names")->SetBool(false);
		document.Load("input.ass");
		document.SelectMouse(0);
		document.SelectMouse(2, {.ctrl = true});
		document.SelectMouse(4, {.ctrl = true});
		owner.SetText(L"Automation font audit owner");
		owner.SetClientSize(Size(1100, 900));
		workspace = std::make_unique<WorkspaceWindow>(owner, document, loader, CreateFileDialogService(owner, activation.GetLifetime()), CreateInteractionSink(owner, activation.GetLifetime()), [this](auto const& e) { error = FailureText(e); });
		workspace->SetDisplayMode(false, false);
		editor = &workspace->Editor();
		std::vector<GuiGraphicsComposition *> pending{owner.GetBoundsComposition()};
		while (!pending.empty()) {
			auto *node = pending.back();
			pending.pop_back();
			if (auto *button = dynamic_cast<GuiToolstripButton *>(node->GetAssociatedControl()); button && button->GetText() == L"File") {
				Require(!file_menu || file_menu == button, "Workspace exposed multiple File menu controls");
				file_menu = button;
			}
			for (auto *child : node->Children())
				pending.push_back(child);
		}
		Require(file_menu && workspace->MediaCommands().GetMenuItem("tool/font_portability_audit"), "Production File audit menu is absent");
		int x = 10;
		for (auto name : {"openNames", "openAll", "openVariants", "undo", "redo", "save", "finish"}) {
			auto *button = new GuiButton(theme::ThemeName::Button);
			button->SetText(Wide(name));
			button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(x, 850), Size(120, 32)));
			x += 130;
			owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
			commands[name] = button;
		}
		commands["openNames"]->Clicked.AttachLambda([this](auto *, auto&) { editor->ExecuteCommand("tool/font_collector/normalize"); });
		commands["openAll"]->Clicked.AttachLambda([this](auto *, auto&) { editor->ExecuteCommand("tool/font_portability_audit"); });
		commands["openVariants"]->Clicked.AttachLambda([this](auto *, auto&) { editor->ExecuteCommand("tool/font_variant_audit"); });
		commands["undo"]->Clicked.AttachLambda([this](auto *, auto&) { editor->Undo(); });
		commands["redo"]->Clicked.AttachLambda([this](auto *, auto&) { editor->Redo(); });
		commands["save"]->Clicked.AttachLambda([this](auto *, auto&) { editor->ExecuteCommand("subtitle/save"); });
		commands["finish"]->Clicked.AttachLambda([this](auto *, auto&) { owner.Close(); });
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) { running = false; editor = nullptr; workspace.reset(); activation.Deactivate(); loader.CancelAndWait(); queue.Flush(); });
		GetCurrentController()->CallbackService()->InstallListener(this);
		auto cleanup = agi::make_scope_exit([this] { running = false; GetCurrentController()->CallbackService()->UninstallListener(this); });
		running = true;
		GetApplication()->Run(&owner);
		queue.Flush();
		Require(error.empty(), error.c_str());
		std::ofstream("state.json") << previous;
		runtime.Shutdown();
		variant_font.Unload();
		std::ofstream("private-font-lifetime.json") << R"({"registered":true,"unregistered":true,"process_private":true})";
		std::ofstream("fixture-result.txt") << "STATUS passed\nnormal_exit=true\n";
	}
};
}
void GuiMain() {
	try {
		RequireIsolatedKeyDesktop();
		Require(AutomationFixturePlugin::instance && FontAuditDialogsPlugin::instance && GetCurrentController()->AutomationService() == &AutomationFixturePlugin::instance->automation && GetCurrentController()->ClipboardService() == &AutomationFixturePlugin::instance->clipboard, "Owned font audit automation/clipboard/dialog identity mismatch");
		std::ifstream transport("transport.txt");
		std::string mode;
		int port = 0;
		transport >> mode >> port;
		Require(mode == "http", "Font audit requires real HTTP");
		windows::StartWindowsHttpAutomationService(L"Automation/AegisubColourFixture", port);
		auto stop = agi::make_scope_exit([] { windows::StopWindowsHttpAutomationService(); });
		Fixture fixture;
		fixture.Run();
	}
	catch (...) {
		std::ofstream("fixture-result.txt", std::ios::app) << "STATUS failed\n"
														   << FailureText(std::current_exception());
	}
}
