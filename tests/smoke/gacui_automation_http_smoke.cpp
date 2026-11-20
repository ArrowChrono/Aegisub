#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"
#include "AegisubIntegerSpinner.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style.h"
#include "options.h"
#include "ui/gacui/automation_session.h"
#include "ui/gacui/automation_parameter_dialog.h"
#include "ui/gacui/color_picker_dialog.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/export_dialog.h"
#include "ui/gacui/preferences_dialog.h"
#include "ui/gacui/preferences_options.h"
#include "ui/gacui/workspace_window.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/runtime_host.h"
#include <libaegisub/fs.h>
#include <libaegisub/hotkey.h>
#include <algorithm>
#include <cstdint>
#include "ui/gacui/subtitle_grid.h"
#include "ui/gacui/video_window.h"
#include "ui/gacui/workspace_media_commands.h"
#include <map>
#include <set>
#include <utility>
namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using namespace aegisub::gacui;
using namespace aegisub::gacui::smoke;
std::string Narrow(WString const& value) {
	auto b = wtou8(value);
	return {reinterpret_cast<char const *>(b.Buffer()), static_cast<size_t>(b.Length())};
}
std::string Json(std::string const& value) {
	std::string result = "\"";
	for (unsigned char c : value) {
		if (c == '\\' || c == '"')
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
std::string ArtifactText(std::string value) {
	auto root = std::filesystem::current_path().string();
	for (auto const& spelling : {root, std::filesystem::current_path().generic_string()}) {
		size_t at = 0;
		while ((at = value.find(spelling, at)) != std::string::npos) {
			value.replace(at, spelling.size(), "<artifacts>");
			at += 11;
		}
	}
	return value;
}
std::string WindowText(GuiWindow *host) {
	if (!host)
		return {};
	std::string result;
	std::set<GuiControl *> seen;
	std::vector<GuiGraphicsComposition *> nodes{host->GetBoundsComposition()};
	while (!nodes.empty()) {
		auto *node = nodes.back();
		nodes.pop_back();
		if (auto *c = node->GetAssociatedControl(); c && seen.insert(c).second && c->GetText().Length() > 0) {
			if (!result.empty())
				result += '\n';
			result += Narrow(c->GetText());
		}
		for (auto *child : node->Children())
			nodes.push_back(child);
	}
	return ArtifactText(result);
}
class ObservedDialogs final : public FakeDialogService {
	GuiWindow *ObserveFileDialog(Ptr<IFileDialogViewModel> model, GuiWindow *dialog) {
		file_model = std::move(model);
		file_name = nullptr;
		file = dialog;
		dialog->WindowClosed.AttachLambda([this, dialog](auto *, auto&) {if(file==dialog){file=nullptr;file_name=nullptr;} });
		return dialog;
	}
	GuiWindow *CreateOpenFileDialog(Ptr<IFileDialogViewModel> model, WString const& initial) override {
		auto *dialog = FakeDialogService::CreateOpenFileDialog(model, initial);
		return ObserveFileDialog(std::move(model), dialog);
	}
	GuiWindow *CreateSaveFileDialog(Ptr<IFileDialogViewModel> model, WString const& initial) override {
		auto *dialog = FakeDialogService::CreateSaveFileDialog(model, initial);
		return ObserveFileDialog(std::move(model), dialog);
	}
	GuiWindow *CreateMessageBoxDialog(Ptr<IMessageBoxDialogViewModel> model) override {
		message = FakeDialogService::CreateMessageBoxDialog(model);
		yes = nullptr;
		no = nullptr;
		std::vector<GuiGraphicsComposition *> pending{message->GetBoundsComposition()};
		while (!pending.empty()) {
			auto *node = pending.back();
			pending.pop_back();
			if (auto *button = dynamic_cast<GuiButton *>(node->GetAssociatedControl())) {
				if (button->GetText() == L"Yes")
					yes = button;
				if (button->GetText() == L"No")
					no = button;
			}
			for (auto *child : node->Children())
				pending.push_back(child);
		}
		message->WindowClosed.AttachLambda([this](auto *, auto&) { message = nullptr; yes = nullptr; no = nullptr; });
		return message;
	}

	public:
	GuiWindow *message = nullptr;
	GuiWindow *file = nullptr;
	GuiSinglelineTextBox *file_name = nullptr;
	Ptr<IFileDialogViewModel> file_model;
	bool file_active = false, file_accepted = false;
	int file_returned = 0;
	std::vector<std::string> file_names;
	bool ShowFileDialog(INativeWindow *window, collections::List<WString>& selections, vint& filter_index, FileDialogTypes type,
						WString const& title, WString const& initial_name, WString const& initial_directory,
						WString const& extension, WString const& wildcard, FileDialogOptions options) override {
		file_active = true;
		auto finish = agi::make_scope_exit([this] { file_active = false; });
		file_accepted = FakeDialogService::ShowFileDialog(window, selections, filter_index, type, title, initial_name, initial_directory, extension, wildcard, options);
		file_names.clear();
		for (auto const& name : selections)
			file_names.push_back(std::filesystem::path(name.Buffer()).filename().string());
		++file_returned;
		return file_accepted;
	}
	GuiButton *yes = nullptr, *no = nullptr;
};
class AutomationDialogsPlugin : public Object, public IGuiPlugin {
	public:
	inline static AutomationDialogsPlugin *instance = nullptr;
	ObservedDialogs dialogs;
	GUI_PLUGIN_NAME(Custom_AutomationDialogsPlugin) { GUI_PLUGIN_DEPEND(Custom_AutomationFixturePlugin); }
	void Load(bool, bool) override {
		instance = this;
		GetNativeServiceSubstitution()->Substitute(&dialogs, false);
	}
	void Unload(bool, bool) override { GetNativeServiceSubstitution()->Unsubstitute(&dialogs); }
};
GUI_REGISTER_PLUGIN(AutomationDialogsPlugin)
class Fixture final : public INativeControllerListener {
	std::string error, last;
	MainQueue queue{[this](auto const& failure) { error = FailureText(failure); }};
	AppRuntime runtime;
	agi::ui::UiActivationScope activation;
	SubtitleDocument document;
	SubtitleLoader loader;
	struct CaptureState {
		std::set<GuiWindow *> windows;
		int count = 0;
		bool active = true;
	};
	std::shared_ptr<CaptureState> capture_state = std::make_shared<CaptureState>();
	vl::Ptr<IGuiGraphicsEventHandler> owner_ready_close_handler;
	GuiWindow owner{theme::ThemeName::Window};
	std::unique_ptr<WorkspaceWindow> workspace;
	std::shared_ptr<Automation4::AutomationRuntimeServices> retired_services;
	int workspace_generation = 0;
	std::map<std::string, GuiButton *> commands;

	bool running = false;
	bool observe_macro_buttons = false;
	int sequence = 0, commands_completed = 0;
	void CreateWorkspace() {
		auto hotkeys = std::make_shared<agi::hotkey::Hotkey>(agi::fs::path{"profile/user/hotkey.json"}, R"({"Default":{"gacui/edit/discard":["Ctrl-Shift-D"]},"Subtitle Edit Box":{"gacui/edit/discard":["Ctrl-Shift-D"]}})");
		workspace = std::make_unique<WorkspaceWindow>(owner, document, loader, CreateFileDialogService(owner, activation.GetLifetime()), CreateInteractionSink(owner, activation.GetLifetime()), [this](auto const& f) { error = FailureText(f); }, AudioSessionSourceFactory{}, AudioSessionPlayerFactory{}, VideoSessionSourceFactory{}, PlaybackClock{}, std::shared_ptr<UiTimerHost>{}, std::shared_ptr<RowClipboard>{}, hotkeys);
		auto const& children = owner.GetContainerComposition()->Children();
		auto *root = dynamic_cast<GuiBoundsComposition *>(children[children.Count() - 1]);
		Require(root, "Workspace root missing");
		root->SetAlignmentToParent(Margin(0, 0, 0, 155));
		++workspace_generation;
	}
	void CaptureKey(GuiWindow& host) {
		auto state = capture_state;
		auto *window = &host;
		if (!state->active || !state->windows.insert(window).second)
			return;
		auto subscribed = std::make_shared<bool>(true);
		host.WindowClosed.AttachLambda([state, window, subscribed](auto *, auto&) {if(std::exchange(*subscribed,false))state->windows.erase(window); });
		host.GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([weak = std::weak_ptr<CaptureState>(state), window, subscribed](auto *, GuiKeyEventArgs& args) {
			auto state = weak.lock();
			if (!state || !state->active || !*subscribed || !state->windows.contains(window))
				return;
			if (args.code == VKEY::KEY_F10 && !args.ctrl && !args.alt && !args.shift && !args.osSuper) {
				args.handled = true;
				CaptureWindow(*window, "automation-" + std::to_string(++state->count) + ".bmp");
			}
		});
	}
	void Target(std::ostream& out, std::string const& name, GuiWindow& host, GuiControl *c, bool& comma) {
		if (!c || !c->GetBoundsComposition()->GetEventuallyVisible())
			return;
		auto b = c->GetBoundsComposition()->GetGlobalBounds();
		if (b.Width() <= 0 || b.Height() <= 0)
			return;
		if (comma)
			out << ',';
		comma = true;
		out << Json(name) << R"(:{"window_title":)" << Json(Narrow(host.GetText())) << R"(,"window_handle":)" << Json(std::to_string(host.GetNativeWindow() ? reinterpret_cast<std::uintptr_t>(windows::GetWindowsForm(host.GetNativeWindow())->GetWindowHandle()) : 0)) << R"(,"center":[)" << (b.x1 + b.x2) / 2 << ',' << (b.y1 + b.y2) / 2 << R"(],"bounds":{"x1":)" << b.x1 << R"(,"y1":)" << b.y1 << R"(,"x2":)" << b.x2 << R"(,"y2":)" << b.y2 << R"(},"enabled":)" << c->GetEnabled() << '}';
	}
	void Target(std::ostream& out, std::string const& name, GuiWindow& host, GuiGraphicsComposition *c, bool& comma) {
		if (!c || !c->GetEventuallyVisible())
			return;
		auto b = c->GetGlobalBounds();
		if (b.Width() <= 0 || b.Height() <= 0)
			return;
		if (comma)
			out << ',';
		comma = true;
		out << Json(name) << R"(:{"window_title":)" << Json(Narrow(host.GetText())) << R"(,"window_handle":)" << Json(std::to_string(host.GetNativeWindow() ? reinterpret_cast<std::uintptr_t>(windows::GetWindowsForm(host.GetNativeWindow())->GetWindowHandle()) : 0)) << R"(,"center":[)" << (b.x1 + b.x2) / 2 << ',' << (b.y1 + b.y2) / 2 << R"(],"bounds":{"x1":)" << b.x1 << R"(,"y1":)" << b.y1 << R"(,"x2":)" << b.x2 << R"(,"y2":)" << b.y2 << R"(},"enabled":)" << true << '}';
	}
	void NativeTargets(std::ostream& out, GuiWindow *host, std::string const& prefix, bool& comma) {
		if (!host || !host->GetOpening())
			return;
		CaptureKey(*host);
		std::vector<GuiGraphicsComposition *> pending{host->GetBoundsComposition()};
		while (!pending.empty()) {
			auto *node = pending.back();
			pending.pop_back();
			if (auto *c = node->GetAssociatedControl(); c && c->GetRelatedControlHost() == host) {
				auto text = Narrow(c->GetText());
				std::erase(text, '&');
				if (dynamic_cast<GuiButton *>(c))
					Target(out, prefix + text, *host, c, comma);
				if (dynamic_cast<GuiSinglelineTextBox *>(c))
					Target(out, prefix + "filename", *host, c, comma);
			}
			for (auto *child : node->Children())
				pending.push_back(child);
		}
	}
	void Observe() {
		Require(error.empty(), error.c_str());
		auto *session = workspace->GetAutomationSession();
		Require(session, "Workspace has no Automation session");
		auto *manager = workspace->GetAutomationManagerDialog();
		auto *parameters = workspace->GetAutomationParameterDialog();
		auto *prefs = workspace->Editor().GetPreferencesDialog();
		bool prefs_open = prefs && prefs->IsOpen();
		bool m = manager && manager->IsOpen(), p = parameters && parameters->IsOpen();
		auto& dialogs = AutomationDialogsPlugin::instance->dialogs;
		std::ostringstream out;
		out << std::boolalpha;
		out << R"({"geometry_ready":true,"initialized":)" << workspace->IsAutomationInitialized() << R"(,"owner_enabled":)" << owner.GetEnabled() << R"(,"automation_menu_open":)" << (workspace->GetAutomationMenu()->GetSubMenuOpening() && workspace->GetAutomationMenu()->GetSubMenu()->GetOpening()) << R"(,"manager_open":)" << m << R"(,"parameter_open":)" << p << R"(,"busy":)" << session->Busy() << R"(,"revision":)" << document.Revision() << R"(,"active":)" << document.ActiveRow() << R"(,"can_undo":)" << document.CanUndo() << R"(,"can_redo":)" << document.CanRedo() << R"(,"modified":)" << document.IsModified() << R"(,"captures":)" << capture_state->count << R"(,"workspace_generation":)" << workspace_generation << R"(,"retired_services_held":)" << static_cast<bool>(retired_services) << R"(,"completed":)" << commands_completed << R"(,"references":)" << Json(document.AutomationScriptReferences()) << R"(,"selection":[)";
		bool comma = false;
		for (auto row : document.SelectedRows()) {
			if (comma)
				out << ',';
			comma = true;
			out << row;
		}
		out << R"(],"events":[)";
		comma = false;
		for (auto const& line : document.ReadOnlyFile()->Events) {
			if (comma)
				out << ',';
			comma = true;
			out << Json(line.GetEntryData());
		}
		out << R"(],"styles":[)";
		comma = false;
		for (auto const& style : document.ReadOnlyFile()->Styles) {
			if (comma)
				out << ',';
			comma = true;
			out << Json(style.GetEntryData());
		}
		out << R"(],"loading":)" << loader.IsLoading() << R"(,"document_file":)" << Json(document.Path().filename().string()) << R"(,"scripts":[)";
		comma = false;
		for (auto const& row : session->Snapshot().rows) {
			if (comma)
				out << ',';
			comma = true;
			out << R"({"name":)" << Json(row.name) << R"(,"filename":)" << Json(std::filesystem::path(row.filename).filename().string()) << R"(,"global":)" << row.is_global << R"(,"loaded":)" << row.loaded << R"(,"engine":)" << Json(row.engine) << R"(,"description":)" << Json(row.description) << R"(,"author":)" << Json(row.author) << R"(,"version":)" << Json(row.version) << '}';
		}
		out << R"(],"manager_filename_texts":[)";
		comma = false;
		if (m) {
			auto *list = manager->GetListView();
			for (vint index = 0; index < list->GetItems().Count(); ++index) {
				if (comma)
					out << ',';
				comma = true;
				out << Json(ArtifactText(Narrow(list->GetItems().Get(index)->GetSubItems().Get(1))));
			}
		}
		out << R"(],"macros":[)";
		comma = false;
		for (auto const& row : workspace->GetAutomationMenuRows()) {
			if (comma)
				out << ',';
			comma = true;
			out << R"({"id":)" << Json(row.id) << R"(,"help":)" << Json(row.help) << R"(,"name":)" << Json(row.name) << R"(,"enabled":)" << row.enabled << R"(,"checked":)" << row.checked << '}';
		}
		out << ']';
		if (observe_macro_buttons) {
			auto& editor = workspace->Editor();
			auto const& toolbar = editor.GetMainToolbarButtons();
			auto const manager_button = std::ranges::find_if(toolbar, [](auto const& entry) { return entry.first == "am/meta"; });
			Require(manager_button != toolbar.end(), "Automation Manager toolbar button is missing");
			out << R"(,"automation_toolbar_enabled":)" << manager_button->second->GetEnabled();
			auto const& bar = editor.GetCommandButtons();
			auto tooltip_text = [](GuiButton *button) {
				auto *tooltip = button->GetTooltipControl();
				return tooltip ? Narrow(tooltip->GetText()) : std::string{};
			};
			auto const macro_button = std::ranges::find_if(bar, [](auto const& entry) { return entry.first == "automation/lua/native/Native success"; });
			out << R"(,"macro_button":)";
			if (macro_button == bar.end())
				out << "null";
			else {
				auto *button = dynamic_cast<GuiSelectableButton *>(macro_button->second);
				Require(button, "Configured macro is not a selectable button");
				out << R"({"enabled":)" << button->GetEnabled() << R"(,"checked":)" << button->GetSelected()
					<< R"(,"help":)" << Json(tooltip_text(button)) << '}';
			}
			auto const no_help = std::ranges::find_if(bar, [](auto const& entry) { return entry.first == "automation/lua/native/Native noop"; });
			out << R"(,"no_help_macro_tooltip":)" << (no_help == bar.end() ? "null" : Json(tooltip_text(no_help->second)));
		}
		out << R"(,"fields":{)";
		comma = false;
		if (p) {
			CaptureKey(*parameters->GetWindow());
			for (auto name : {"single", "multi", "integer", "decimal", "choice", "check", "rgb", "rgba", "default", "roleInteger"})
				if (auto *c = parameters->GetControl(name)) {
					if (comma)
						out << ',';
					comma = true;
					out << Json(name) << ':' << Json(Narrow(c->GetText()));
				}
			if (auto *b = parameters->GetButton(0))
				out << (comma ? "," : "") << R"("accept_enabled":)" << b->GetEnabled();
		}
		out << R"(},"preferences_open":)" << prefs_open << R"(,"preferences_fields":{)";
		if (prefs_open) {
			CaptureKey(*prefs->GetWindow());
			for (auto name : {"automationBasePath", "automationIncludePath", "automationAutoloadPath", "automationTraceLevel", "automationAutoreloadMode"}) {
				if (name != std::string{"automationBasePath"})
					out << ',';
				auto *control = prefs->GetControl(name);
				out << Json(name) << ":{" << R"("enabled":)" << control->GetEnabled() << R"(,"text":)" << Json(Narrow(control->GetText()));
				if (auto *combo = dynamic_cast<GuiComboBoxListControl *>(control))
					out << R"(,"selected":)" << combo->GetSelectedIndex();
				out << '}';
			}
			out << R"(,"apply_enabled":)" << prefs->GetControl("apply")->GetEnabled() << R"(,"accept_enabled":)" << prefs->GetControl("accept")->GetEnabled() << R"(,"page":)" << prefs->SelectedPage();
		}
		out << '}';
		bool positive_progress = false;
		std::string progress_log;
		for (auto *host : GetApplication()->GetWindows())
			if (host->GetOpening() && host != &owner && (!manager || host != manager->GetWindow()) && (!parameters || host != parameters->GetWindow()) && host != dialogs.file && host != dialogs.message) {
				std::vector<GuiGraphicsComposition *> nodes{host->GetBoundsComposition()};
				while (!nodes.empty()) {
					auto *n = nodes.back();
					if (auto *log = dynamic_cast<GuiMultilineTextBox *>(n->GetAssociatedControl()))
						progress_log = Narrow(log->GetText());
					nodes.pop_back();
					if (auto *bar = dynamic_cast<GuiScroll *>(n->GetAssociatedControl()); bar && bar->GetPosition() == 350)
						positive_progress = true;
					for (auto *child : n->Children())
						nodes.push_back(child);
				}
			}
		out << R"(,"progress_positive":)" << positive_progress << R"(,"progress_log":)" << Json(ArtifactText(progress_log)) << R"(,"timing_start":)" << Json(Narrow(workspace->Editor().GetStartEditor()->GetText())) << R"(,"draft":)" << workspace->Editor().HasDraft() << R"(,"layer_input":)" << Json(Narrow(workspace->Editor().GetLayerEditor()->GetText())) << R"(,"file_open":)" << dialogs.file_active << R"(,"file_returned":)" << dialogs.file_returned << R"(,"message_text":)" << Json(WindowText(dialogs.message)) << R"(,"message_open":)" << (dialogs.message != nullptr) << R"(,"info":)" << Json(m && manager->GetInfoWindow() ? ArtifactText(Narrow(manager->GetInfoText()->GetText())) : "");
		auto *choice = p ? dynamic_cast<GuiComboBoxListControl *>(parameters->GetControl("choice")) : nullptr;
		bool choosing = choice && choice->GetSubMenuOpening() && choice->GetSubMenu()->GetOpening();
		out << R"(,"choice_popup_open":)" << choosing;
		auto const& video = workspace->Video().Snapshot();
		out << R"(,"video":{"loaded":)" << video.loaded << R"(,"opening":)" << video.opening << R"(,"frame_pending":)" << video.frame_pending << R"(,"drawn":)" << workspace->Video().IsCurrentFrameDrawn() << R"(,"frame":)" << video.displayed_frame << R"(,"frames":)" << video.frame_count << R"(,"width":)" << video.width << R"(,"height":)" << video.height << R"(,"timing_revision":)" << video.timing_revision << R"(,"vfr":)" << video.summary.timecodes.IsVFR() << R"(,"timecodes":)" << Json(video.timecodes_file.filename().string()) << '}';
		auto *exporting = workspace->Editor().GetExportDialog();
		bool export_open = exporting && exporting->IsOpen();
		out << R"(,"export_open":)" << export_open << R"(,"export_outcome":)" << Json(exporting ? exporting->Outcome() : "") << R"(,"export_filters":[)";
		bool filter_comma = false;
		if (export_open)
			for (auto const& row : exporting->Settings().filters) {
				if (filter_comma)
					out << ',';
				filter_comma = true;
				out << R"({"name":)" << Json(ExportFilterName(row)) << R"(,"checked":)" << row.checked << '}';
			}
		out << R"(],"export_fields":{)";
		filter_comma = false;
		if (export_open)
			if (auto *form = exporting->GetScriptConfiguration())
				for (auto name : {"exportText", "exportDecimal"})
					if (auto *c = form->GetControl(name)) {
						if (filter_comma)
							out << ',';
						filter_comma = true;
						out << Json(name) << ':' << Json(Narrow(c->GetText()));
					}
		out << R"(},"targets":{)";
		comma = false;
		for (auto const& [name, c] : commands)
			Target(out, name, owner, c, comma);
		Target(out, "automationMenu", owner, workspace->GetAutomationMenu(), comma);
		if (auto *menu = workspace->GetAutomationMenu(); menu->GetSubMenuOpening())
			NativeTargets(out, menu->GetSubMenu(), "automationItem:", comma);
		Target(out, "body", owner, workspace->Editor().GetTextEditor(), comma);
		Target(out, "start", owner, workspace->Editor().GetStartEditor(), comma);
		Target(out, "layer", owner, workspace->Editor().GetLayerEditor(), comma);
		Target(out, "discard", owner, workspace->Editor().GetButton(EditorAction::Discard), comma);
		Target(out, "grid", owner, workspace->Editor().GetGrid(), comma);
		if (prefs_open) {
			for (auto name : {"automationBasePath", "automationIncludePath", "automationAutoloadPath", "automationTraceLevel", "automationAutoreloadMode", "accept", "cancel", "apply", "restore"})
				Target(out, std::string{"prefs"} + name, *prefs->GetWindow(), prefs->GetControl(name), comma);
			auto *tree = prefs->GetPageTree();
			for (vint i = 0; i < tree->GetItemProvider()->Count(); ++i) {
				auto node = tree->GetNodeItemView()->RequestNode(i);
				auto data = tree->Nodes()->GetTreeViewData(node.Obj());
				if (data && data->text == L"Automation") {
					auto style = tree->GetArranger()->GetVisibleStyle(i);
					if (style)
						Target(out, "prefsAutomationPage", *prefs->GetWindow(), tree->GetArranger()->GetCallback()->GetItemBounds(style), comma);
				}
			}
		}
		if (m) {
			CaptureKey(*manager->GetWindow());
			for (auto name : {"scripts", "add", "remove", "reload", "info", "rescan", "help", "close"})
				Target(out, name, *manager->GetWindow(), manager->GetControl(name), comma);
			if (auto *info = manager->GetInfoWindow()) {
				CaptureKey(*info);
				Target(out, "infoClose", *info, manager->GetControl("infoClose"), comma);
				Target(out, "infoCopy", *info, manager->GetControl("infoCopy"), comma);
			}
		}
		if (p) {
			for (auto name : {"single", "multi", "integer", "decimal", "choice", "check", "rgb", "rgba", "default", "roleInteger"})
				if (auto *c = parameters->GetControl(name)) {
					Target(out, name, *parameters->GetWindow(), c, comma);
					if (auto *s = dynamic_cast<generated::NumericSpinner *>(c)) {
						Target(out, std::string(name) + "Up", *parameters->GetWindow(), s->GetIncreaseButton(), comma);
						Target(out, std::string(name) + "Down", *parameters->GetWindow(), s->GetDecreaseButton(), comma);
					}
				}
			for (size_t i = 0; i < 3; ++i)
				if (auto *b = parameters->GetButton(i))
					Target(out, "button" + std::to_string(i), *parameters->GetWindow(), b, comma);
			if (auto *color = parameters->GetColorDialog(); color && color->IsOpen()) {
				CaptureKey(*color->GetWindow());
				Target(out, "colorHtml", *color->GetWindow(), color->GetHtmlEditor(), comma);
				Target(out, "colorAlpha", *color->GetWindow(), color->GetAlphaEditor(), comma);
				Target(out, "colorAccept", *color->GetWindow(), color->GetButton(ColorPickerAction::Accept), comma);
			}
		}
		if (choosing) {
			auto *popup = choice->GetSubMenu();
			CaptureKey(*popup);
			auto *list = choice->GetContainedListControl();
			if (auto *style = list->GetArranger()->GetVisibleStyle(1))
				Target(out, "choiceSecond", *popup, list->GetArranger()->GetCallback()->GetItemBounds(style), comma);
		}
		if (export_open) {
			auto *host = exporting->GetWindow();
			CaptureKey(*host);
			auto *rows = dynamic_cast<GuiTextList *>(exporting->GetControl("filters"));
			if (rows)
				for (vint i = 0; i < rows->GetItemProvider()->Count(); ++i)
					if (auto *style = rows->GetArranger()->GetVisibleStyle(i))
						Target(out, "exportRow" + std::to_string(i), *host, rows->GetArranger()->GetCallback()->GetItemBounds(style), comma);
			for (auto name : {"filters", "accept", "cancel", "none"})
				Target(out, std::string("export") + name, *host, exporting->GetControl(name), comma);
			if (auto *form = exporting->GetScriptConfiguration())
				for (auto name : {"exportText", "exportDecimal"})
					if (auto *c = form->GetControl(name)) {
						Target(out, name, *host, c, comma);
						if (auto *number = dynamic_cast<generated::NumericSpinner *>(c))
							Target(out, std::string(name) + "Up", *host, number->GetIncreaseButton(), comma);
					}
		}
		if (dialogs.file_model && !dialogs.file_model->GetIsLoadingFiles())
			NativeTargets(out, dialogs.file, "file", comma);
		NativeTargets(out, dialogs.message, "message", comma);
		for (auto *host : GetApplication()->GetWindows())
			if (host->GetOpening() && host != &owner && (!manager || host != manager->GetWindow()) && (!parameters || host != parameters->GetWindow()) && host != dialogs.file && host != dialogs.message)
				NativeTargets(out, host, "progress", comma);
		out << "}}";
		if (out.str() != last) {
			last = out.str();
			PublishObservation(++sequence, last);
		}
	}

	public:
	~Fixture() override {
		running = false;
		capture_state->active = false;
		if (owner_ready_close_handler)
			owner.WindowReadyToClose.Detach(owner_ready_close_handler);
		workspace.reset();
	}
	void GlobalTimer() override {
		if (!running)
			return;
		try {
			Observe();
		}
		catch (...) {
			error = FailureText(std::current_exception());
			std::ofstream("fixture-error.json") << R"({"error":)" << Json(ArtifactText(error)) << '}';
			std::ofstream("fixture-result.txt") << "STATUS failed\n"
												<< error;
		}
	}
	void Run(std::string const& suite) {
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
		std::string failure;
		auto const initialized = runtime.Initialize(std::move(options), failure);
		Require(initialized, failure.c_str());
		if (suite != "preferences-reopen")
			OPT_SET("Path/Automation/Autoload")->SetString("autoload");
		if (suite == "media")
			OPT_SET("Video/Open Audio")->SetBool(false);
		observe_macro_buttons = suite == "macro";
		if (observe_macro_buttons) {
			OPT_SET("Subtitle/Edit Box/Command Buttons/Commands")->SetListString({"automation/lua/native/Native success", "automation/lua/native/Native noop"});
			OPT_SET("Subtitle/Edit Box/Command Buttons/Enabled")->SetBool(true);
		}
		document.Load("input.ass");
		owner.SetText(L"Native Automation owner");
		owner.SetClientSize(Size(1280, 900));
		CreateWorkspace();
		std::vector<std::string> names = {"preferences", "manager", "rescan", "undo", "redo", "saveas", "reopen", "finish", "Native success", "Native parameters", "Native defaults", "Native cancel", "Native error", "Native nil error", "Native progress", "Native chooser", "Native noop", "Native escape roles", "Native lifecycle", "newworkspace", "export", "Native mappings", "Native mapping overflow", "videoopen", "timecodesopen", "load"};
		for (size_t i = 0; i < names.size(); ++i) {
			auto const& name = names[i];
			auto *b = new GuiButton(theme::ThemeName::Button);
			b->SetText(Wide(name));
			b->GetBoundsComposition()->SetExpectedBounds(Rect(Point(5 + static_cast<int>(i % 9) * 141, 745 + static_cast<int>(i / 9) * 43), Size(136, 38)));
			owner.GetContainerComposition()->AddChild(b->GetBoundsComposition());
			commands[name] = b;
			b->Clicked.AttachLambda([this, name](auto *, auto&) {
				if (name == "preferences")
					workspace->Editor().ExecuteCommand("app/options");
				else if (name == "manager")
					workspace->ExecuteAutomationCommand("am/manager");
				else if (name == "rescan")
					workspace->ExecuteAutomationCommand("am/reload/autoload");
				else if (name == "undo")
					document.Undo();
				else if (name == "redo")
					document.Redo();
				else if (name == "saveas") {
					std::filesystem::create_directories("rebased");
					workspace->GetAutomationSession()->SaveAs("rebased/saved.ass");
				}
				else if (name == "reopen") {
					document.Load("rebased/saved.ass");
				}
				else if (name == "newworkspace") {
					retired_services = workspace->GetAutomationSession()->RuntimeServices();
					workspace.reset();
					document.Load("second/input.ass");
					CreateWorkspace();
				}
				else if (name == "load")
					workspace->Editor().ExecuteCommand("subtitle/open");
				else if (name == "videoopen")
					workspace->MediaCommands().Execute("video/open");
				else if (name == "timecodesopen")
					workspace->MediaCommands().Execute("timecode/open");
				else if (name == "export")
					workspace->Editor().ExecuteCommand("tool/export");
				else if (name == "finish") {
					document.SaveAs("final.ass");
					owner.Close();
				}
				else {
					auto rows = workspace->GetAutomationMenuRows();
					auto found = std::find_if(rows.begin(), rows.end(), [&](auto const& row) { return row.name == name; });
					Require(found != rows.end(), "Requested actual Lua macro is missing");
					workspace->ExecuteAutomationCommand(found->id);
				}
				++commands_completed;
			});
		}
		CaptureKey(owner);
		owner_ready_close_handler = owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) {running=false;workspace.reset();activation.Deactivate();loader.CancelAndWait();queue.Flush(); });
		GetCurrentController()->CallbackService()->InstallListener(this);
		auto cleanup = agi::make_scope_exit([this] {running=false;GetCurrentController()->CallbackService()->UninstallListener(this); });
		running = true;
		GetApplication()->Run(&owner);
		queue.Flush();
		Require(error.empty(), error.c_str());
		if (suite == "quit") {
			std::ostringstream result;
			result << std::boolalpha << R"({"has_document":)" << document.HasDocument()
				   << R"(,"revision":)" << document.Revision() << R"(,"active":)" << document.ActiveRow()
				   << R"(,"can_undo":)" << document.CanUndo() << R"(,"can_redo":)" << document.CanRedo()
				   << R"(,"modified":)" << document.IsModified() << R"(,"selection":[)";
			bool comma = false;
			for (auto row : document.SelectedRows()) {
				if (comma)
					result << ',';
				comma = true;
				result << row;
			}
			result << R"(],"events":[)";
			comma = false;
			for (auto const& line : document.ReadOnlyFile()->Events) {
				if (comma)
					result << ',';
				comma = true;
				result << Json(line.GetEntryData());
			}
			result << R"(],"styles":[)";
			comma = false;
			for (auto const& style : document.ReadOnlyFile()->Styles) {
				if (comma)
					result << ',';
				comma = true;
				result << Json(style.GetEntryData());
			}
			result << "]}";
			std::ofstream("quit-final-document.json") << result.str();
			document.SaveAs("quit-final.ass");
		}
		std::ofstream("state.json") << last;
		runtime.Shutdown();
		std::ofstream("fixture-result.txt") << "STATUS passed\nnormal_exit=true\n";
	}
};
}
void GuiMain() {
	try {
		RequireIsolatedKeyDesktop();
		auto *plugin = AutomationFixturePlugin::instance;
		Require(plugin && AutomationDialogsPlugin::instance && GetCurrentController()->AutomationService() == &plugin->automation && GetCurrentController()->ClipboardService() == &plugin->clipboard, "Owned Automation service identity mismatch");
		std::ifstream settings("transport.txt");
		std::string mode;
		int port = 0;
		std::string suite;
		settings >> mode >> port >> suite;
		Require(mode == "http", "Automation requires HTTP");
		windows::StartWindowsHttpAutomationService(L"Automation/AegisubAutomationFixture", port);
		auto stop = agi::make_scope_exit([] { windows::StopWindowsHttpAutomationService(); });
		Fixture fixture;
		fixture.Run(suite);
	}
	catch (...) {
		auto const failure = FailureText(std::current_exception());
		std::ofstream("fixture-error.json") << R"({"error":)" << Json(ArtifactText(failure)) << '}';
		std::ofstream("fixture-result.txt", std::ios::app) << "STATUS failed\n"
														   << failure << '\n';
	}
}
