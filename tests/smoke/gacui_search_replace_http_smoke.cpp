#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style_storage.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/localization.h"
#include "ui/gacui/search_replace_dialog.h"
#include "ui/gacui/search_results_dialog.h"
#include "ui/gacui/ui_services.h"
#include "options.h"

#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/subtitle_grid.h"

#include <libaegisub/hotkey.h>
#include <chrono>
#include <string_view>
#include <vector>
#include <utility>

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

class SearchReplaceDialogsPlugin : public Object, public IGuiPlugin {
	public:
	inline static SearchReplaceDialogsPlugin *instance = nullptr;
	ObservedDialogs dialogs;
	GUI_PLUGIN_NAME(Custom_SearchReplaceDialogsPlugin) {
		GUI_PLUGIN_DEPEND(Custom_AutomationFixturePlugin);
	}
	void Load(bool, bool) override {
		instance = this;
		GetNativeServiceSubstitution()->Substitute(&dialogs, false);
	}
	void Unload(bool, bool) override { GetNativeServiceSubstitution()->Unsubstitute(&dialogs); }
};
GUI_REGISTER_PLUGIN(SearchReplaceDialogsPlugin)

class Fixture final : public INativeControllerListener {
	std::string error, last_observation;
	MainQueue queue{[this](auto const& e) { error = FailureText(e); }};
	AppRuntime runtime;
	agi::ui::UiActivationScope owner_activation;
	SubtitleDocument document;
	SubtitleLoader loader;
	GuiWindow owner{theme::ThemeName::Window};
	std::unique_ptr<EditorWindow> editor;
	bool running = false;
	int sequence = 0, generations = 0, captures = 0;

	std::map<std::string, GuiButton *> commands;
	std::string ui_language = "en_US";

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
	void Target(std::ostream& o, char const *name, GuiWindow& w, GuiGraphicsComposition *c, bool composition = false) {
		auto b = c->GetGlobalBounds();
		o << Json(name) << R"(:{"window_title":)" << Json(Narrow(w.GetText())) << R"(,"kind":)" << Json(composition ? "composition" : "control") << R"(,"center":[)" << (b.x1 + b.x2) / 2 << ',' << (b.y1 + b.y2) / 2 << R"(],"bounds":{"x1":)" << b.x1 << R"(,"y1":)" << b.y1 << R"(,"x2":)" << b.x2 << R"(,"y2":)" << b.y2 << "}}";
	}
	void CaptureKey(GuiWindow& w) {
		w.GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([this, &w](auto *, GuiKeyEventArgs& a) {
			if (a.code != VKEY::KEY_F10 || a.ctrl || a.alt || a.shift || a.osSuper || a.handled)
				return;
			a.handled = true;
			try {
				auto const next = captures + 1;
				CaptureWindow(w, "search-replace-http-" + std::to_string(next) + ".bmp");
				captures = next;
			}
			catch (...) {
				error = FailureText(std::current_exception());
			}
		});
	}
	void Observe() {
		Require(error.empty(), error.c_str());
		auto *dialog = editor->GetSearchReplaceDialog();
		bool open = dialog && dialog->GetWindow()->GetOpening();
		auto *report = dialog ? dialog->GetResults() : nullptr;
		bool report_open = report && report->IsOpen();
		auto& dialogs = SearchReplaceDialogsPlugin::instance->dialogs;
		bool message = dialogs.message && dialogs.message->GetOpening();
		std::ostringstream out;
		out << R"({"ui_language":)" << Json(ui_language) << R"(,"configured_language":)" << Json(OPT_GET("App/Language")->GetString())
			<< R"(,"open":)" << (open ? "true" : "false") << R"(,"message":)" << (message ? "true" : "false")
			<< R"(,"message_request_active":)" << (dialogs.request_active ? "true" : "false")
			<< R"(,"message_created":)" << dialogs.created << R"(,"message_returned":)" << dialogs.returned
			<< R"(,"message_ok_clicked":)" << dialogs.ok_clicked << R"(,"message_last_result":)" << static_cast<int>(dialogs.last_result)
			<< R"(,"message_title":)" << Json(dialogs.message_model ? Narrow(dialogs.message_model->GetTitle()) : "")
			<< R"(,"message_text":)" << Json(dialogs.message_model ? Narrow(dialogs.message_model->GetText()) : "")
			<< R"(,"message_icon":)" << (dialogs.message_model ? static_cast<int>(dialogs.message_model->GetIcon()) : -1)
			<< R"(,"captureDone":)" << captures << R"(,"owner_enabled":)" << (owner.GetEnabled() ? "true" : "false")
			<< R"(,"revision":)" << document.Revision() << R"(,"can_undo":)" << (document.CanUndo() ? "true" : "false")
			<< R"(,"can_redo":)" << (document.CanRedo() ? "true" : "false") << R"(,"modified":)" << (document.IsModified() ? "true" : "false")
			<< R"(,"effect":)" << Json(Narrow(editor->GetEffectEditor()->GetText()))
			<< R"(,"active":)" << document.ActiveRow() << R"(,"selected":[)";
		for (std::size_t i = 0; i < document.SelectedRows().size(); ++i) {
			if (i)
				out << ',';
			out << document.SelectedRows()[i];
		}
		auto const caret = document.TextSelection();
		auto const anchor = editor->GetTextEditor()->GetCaretBegin();
		auto const focus = editor->GetTextEditor()->GetCaretEnd();
		out << R"(],"caret":[)" << caret.insertion_point << ',' << caret.selection_start << ',' << caret.selection_end
			<< R"(],"body_caret":[)" << anchor.row << ',' << anchor.column << ',' << focus.row << ',' << focus.column
			<< R"(],"events":)";
		Strings(out, Events());
		out << R"(,"fields":{"find":)" << Json(dialog ? Narrow(dialog->GetFindText()->GetText()) : "")
			<< R"(,"replace":)" << Json(dialog ? Narrow(dialog->GetReplaceText()->GetText()) : "")
			<< R"(,"title":)" << Json(dialog ? Narrow(dialog->GetWindow()->GetText()) : "")
			<< R"(,"report_count":)" << (report_open ? report->Hits().size() : 0);
		if (dialog)
			for (auto name : {"matchCase", "regex", "unicodeEscapes", "skipComments", "skipTags", "textField", "styleField", "actorField", "effectField", "allRows", "selectedRows"})
				out << ',' << Json(name) << ':' << (static_cast<GuiSelectableButton *>(dialog->GetButton(name))->GetSelected() ? "true" : "false");
		out << R"(},"report_open":)" << (report_open ? "true" : "false") << R"(,"report_stale":)" << (report_open && report->IsStale() ? "true" : "false")
			<< R"(,"report_applied":)" << (report_open && report->ReplacementsApplied() ? "true" : "false")
			<< R"(,"report_status":)" << Json(report_open ? Narrow(report->StatusText()) : "") << R"(,"report_hits":[)";
		if (report_open)
			for (std::size_t i = 0; i < report->Hits().size(); ++i) {
				if (i)
					out << ',';
				auto const& h = report->Hits()[i];
				out << R"({"row":)" << h.live.row << R"(,"field":)" << static_cast<int>(h.live.field) << R"(,"match":)" << Json(h.Matched())
					<< R"(,"context":)" << Json(*h.live.line_text) << R"(,"replacement":)" << Json(h.replacement) << R"(,"replaced_line":)" << Json(h.replaced_line)
					<< R"(,"range":[)" << h.live.start << ',' << h.live.end << R"(],"jump":[)" << h.jump_start << ',' << h.jump_end;
				for (auto const& [name, ranges] : {std::pair("original_ranges", &h.original_ranges), std::pair("replacement_ranges", &h.replacement_ranges)}) {
					out << "]," << Json(name) << ":[";
					for (std::size_t range = 0; range < ranges->size(); ++range) {
						if (range)
							out << ',';
						out << '[' << ranges->at(range).first << ',' << ranges->at(range).second << ']';
					}
				}
				out << R"(],"grey":)" << (h.orphaned ? "true" : "false") << '}';
			}
		out << R"(],"report_columns":[)";
		if (report_open) {
			auto *columns = dynamic_cast<list::IColumnItemView *>(report->GetList()->GetItemProvider()->RequestView(list::IColumnItemView::Identifier));
			auto *items = dynamic_cast<list::IListViewItemView *>(report->GetList()->GetItemProvider()->RequestView(list::IListViewItemView::Identifier));
			for (vl::vint i = 0; i < items->GetColumnCount(); ++i) {
				if (i)
					out << ',';
				out << columns->GetColumnSize(i);
			}
		}
		out << R"(],"report_selected":[)";
		if (report_open) {
			bool first_hit = true;
			for (auto i : report->GetList()->GetSelectedItems()) {
				if (!first_hit)
					out << ',';
				first_hit = false;
				out << i;
			}
		}
		out << R"(],"clipboard":)";
		auto clipboard = GetCurrentController()->ClipboardService()->ReadClipboard();
		out << Json(clipboard && clipboard->ContainsText() ? Narrow(clipboard->GetText()) : "");
		out << R"(,"checked_styles":)";
		std::vector<std::string> checked_styles;
		if (dialog)
			for (vl::vint i = 0; i < dialog->GetStyles()->GetItems().Count(); ++i) {
				auto item = dialog->GetStyles()->GetItems().Get(i);
				if (item->GetChecked())
					checked_styles.push_back(Narrow(item->GetText()));
			}
		Strings(out, checked_styles);
		out << R"(,"options":{)";
		bool first = true;
		for (auto key : {"Match Case", "RegExp", "Unicode Escapes", "Skip Comments", "Skip Tags"}) {
			if (!first)
				out << ',';
			first = false;
			out << Json(key) << ':' << (OPT_GET(std::string("Tool/Search Replace/") + key)->GetBool() ? "true" : "false");
		}
		out << R"(,"Field":)" << OPT_GET("Tool/Search Replace/Field")->GetInt() << R"(,"Affect":)" << OPT_GET("Tool/Search Replace/Affect")->GetInt() << R"(},"targets":{)";
		bool geometry = true;
		first = true;
		auto emit = [&](char const *name, GuiWindow& window, GuiGraphicsComposition *node, bool composition = false) {
			auto b = node->GetGlobalBounds();
			auto client = window.GetClientSize();
			geometry = geometry && b.Width() > 0 && b.Height() > 0 && b.x1 >= 0 && b.y1 >= 0 && b.x2 <= client.x && b.y2 <= client.y;
			if (!first)
				out << ',';
			first = false;
			Target(out, name, window, node, composition);
		};
		if (message) {
			std::vector<GuiGraphicsComposition *> pending{dialogs.message->GetBoundsComposition()};
			GuiButton *ok = nullptr;
			while (!pending.empty()) {
				auto *node = pending.back();
				pending.pop_back();
				if (auto *button = dynamic_cast<GuiButton *>(node->GetAssociatedControl()); button && button->GetText() == L"OK")
					ok = button;
				for (auto *child : node->Children())
					pending.push_back(child);
			}
			Require(ok, "SDK notification did not expose hosted OK control");
			emit("message_ok", *dialogs.message, ok->GetBoundsComposition());
		}
		else {
			if (open) {
				emit("find", *dialog->GetWindow(), dialog->GetFindText()->GetBoundsComposition());
				if (dialog->GetReplaceText()->GetParent()->GetVisible())
					emit("replace", *dialog->GetWindow(), dialog->GetReplaceText()->GetBoundsComposition());
				for (auto name : {"matchCase", "regex", "unicodeEscapes", "skipComments", "skipTags", "textField", "styleField", "actorField", "effectField", "allRows", "selectedRows", "findNext", "findAll", "replaceNext", "replaceAll", "cancel", "help", "styleAll", "styleNone"})
					if (dialog->GetButton(name)->GetVisible())
						emit(name, *dialog->GetWindow(), dialog->GetButton(name)->GetBoundsComposition());
				emit("styles", *dialog->GetWindow(), dialog->GetStyles()->GetBoundsComposition());
				for (vl::vint i = 0; i < dialog->GetStyles()->GetItems().Count(); ++i) {
					auto *style = dialog->GetStyles()->GetArranger()->GetVisibleStyle(i);
					if (!style)
						continue;
					std::vector<GuiGraphicsComposition *> pending{style};
					GuiSelectableButton *check = nullptr;
					while (!pending.empty()) {
						auto *node = pending.back();
						pending.pop_back();
						if (auto *button = dynamic_cast<GuiSelectableButton *>(node->GetAssociatedControl()))
							check = button;
						for (auto *child : node->Children())
							pending.push_back(child);
					}
					if (check) {
						auto name = "style_" + Narrow(dialog->GetStyles()->GetItems().Get(i)->GetText());
						emit(name.c_str(), *dialog->GetWindow(), check->GetBoundsComposition());
					}
				}
			}
			if (report_open) {
				emit("resultsList", *report->GetWindow(), report->GetList()->GetBoundsComposition());
				emit("resultsCopy", *report->GetWindow(), report->GetCopyButton()->GetBoundsComposition());
				emit("resultsClose", *report->GetWindow(), report->GetCloseButton()->GetBoundsComposition());
				if (auto *arranger = dynamic_cast<list::ListViewColumnItemArranger *>(report->GetList()->GetArranger()); arranger && arranger->GetColumnSplitters().Count() > 0)
					emit("resultSplitter_0", *report->GetWindow(), arranger->GetColumnSplitters().Get(0), true);
				for (vl::vint i = 0; std::cmp_less(i, report->Hits().size()); ++i) {
					auto *style = report->GetList()->GetArranger()->GetVisibleStyle(i);
					if (!style || style->Children().Count() == 0)
						continue;
					auto *table = style->Children().Get(0);
					if (table->Children().Count() == 0)
						continue;
					auto *cell = table->Children().Get(0);
					auto b = cell->GetGlobalBounds();
					auto client = report->GetWindow()->GetClientSize();
					if (b.Width() > 0 && b.Height() > 0 && b.x1 >= 0 && b.y1 >= 0 && b.x2 <= client.x && b.y2 <= client.y) {
						auto name = "resultRow_" + std::to_string(i);
						emit(name.c_str(), *report->GetWindow(), cell, true);
					}
				}
			}
			for (auto row : {0, 1, 6}) {
				auto *style = editor->GetGrid()->GetArranger()->GetVisibleStyle(row);
				if (!style || style->Children().Count() == 0)
					continue;
				auto *table = style->Children().Get(0);
				if (table->Children().Count() == 0)
					continue;
				auto name = "row" + std::to_string(row);
				emit(name.c_str(), owner, table->Children().Get(0), true);
			}
			for (auto const& [name, button] : commands)
				emit(name.c_str(), owner, button->GetBoundsComposition());
			emit("body", owner, editor->GetTextEditor()->GetBoundsComposition());
			emit("actor", owner, editor->GetActorEditor()->GetBoundsComposition());
		}
		out << R"(},"geometry_ready":)" << (geometry ? "true" : "false") << '}';
		if (out.str() != last_observation) {
			last_observation = out.str();
			PublishObservation(sequence++, last_observation);
		}
	}
	void Opened() {
		auto *dialog = editor->GetSearchReplaceDialog();
		Require(dialog && dialog->IsOpen(), "Production Find/Replace command failed");
		if (!generations) {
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
		std::ifstream("ui-language.txt") >> ui_language;
		Require(ui_language == "en_US" || ui_language == "zh_CN", "Unsupported search fixture language");
		options.initialize_ui_locale = ui_language == "zh_CN";
		if (options.initialize_ui_locale)
			options.locale_host = BuildGacuiRuntimeLocaleHost();
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string f;
		Require(runtime.Initialize(std::move(options), f), f.c_str());
		document.Load("input.ass");
		document.SelectMouse(0);
		document.SelectMouse(2, {.ctrl = true});
		document.SelectMouse(5, {.ctrl = true});
		document.SelectMouse(0, {.ctrl = true});
		document.SelectMouse(0, {.ctrl = true});
		document.SetTextSelection({.insertion_point = 2, .selection_start = 0, .selection_end = 2});

		Require(document.SelectedRows() == std::vector<int>{0, 2, 5}, "Noncontiguous selection seed failed");
		owner.SetText(L"Automation search replace owner");
		owner.SetClientSize(Size(1300, 1040));
		auto *editor_panel = new GuiCustomControl(theme::ThemeName::CustomControl);
		editor_panel->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 140));
		owner.GetContainerComposition()->AddChild(editor_panel->GetBoundsComposition());
		editor = std::make_unique<EditorWindow>(owner, document, loader, nullptr, CreateInteractionSink(owner, owner_activation.GetLifetime()), [this](auto const& e) { error = FailureText(e); }, editor_panel, std::shared_ptr<RowClipboard>{}, std::make_shared<agi::hotkey::Hotkey>(agi::fs::path{}, R"({"Default":{"gacui/edit/discard":["Ctrl-Shift-D"]},"Subtitle Edit Box":{"gacui/edit/discard":["Ctrl-Shift-D"]}})"));
		editor->GetTextEditor()->SetCaret(TextPos(0, 0), TextPos(0, 2));
		int index = 0;
		for (auto name : {"openFind", "openReplace", "nextLast", "allLast", "undo", "redo", "multi", "armResultsCapture", "pureInfo", "delete", "runtimeInput", "reloadInput", "finish"}) {
			auto *button = new GuiButton(theme::ThemeName::Button);
			button->SetText(Wide(name));
			button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(10 + (index % 6) * 120, 910 + (index / 6) * 40), Size(110, 32)));
			++index;
			owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
			commands[name] = button;
		}
		commands["openFind"]->Clicked.AttachLambda([this](auto *, auto&) { editor->ExecuteCommand("subtitle/find"); Opened(); });
		commands["openReplace"]->Clicked.AttachLambda([this](auto *, auto&) { editor->ExecuteCommand("edit/find_replace"); Opened(); });
		commands["nextLast"]->Clicked.AttachLambda([this](auto *, auto&) { editor->ExecuteCommand("subtitle/find/next"); });
		commands["allLast"]->Clicked.AttachLambda([this](auto *, auto&) { editor->ExecuteCommand("subtitle/find/all"); });
		commands["undo"]->Clicked.AttachLambda([this](auto *, auto&) { editor->ExecuteCommand("edit/undo"); });
		commands["redo"]->Clicked.AttachLambda([this](auto *, auto&) { editor->ExecuteCommand("edit/redo"); });
		commands["multi"]->Clicked.AttachLambda([this](auto *, auto&) { document.SelectMouse(0); document.SelectMouse(2, {.ctrl=true}); document.SelectMouse(5, {.ctrl=true}); document.SelectMouse(0, {.ctrl=true}); document.SelectMouse(0, {.ctrl=true}); });
		commands["armResultsCapture"]->Clicked.AttachLambda([this](auto *, auto&) { auto *results = editor->GetSearchReplaceDialog()->GetResults(); Require(results && results->IsOpen(), "No report to capture"); CaptureKey(*results->GetWindow()); });
		commands["pureInfo"]->Clicked.AttachLambda([this](auto *, auto&) { document.ApplyScriptProperties({{"Title", "Report metadata update"}}); });
		commands["delete"]->Clicked.AttachLambda([this](auto *, auto&) { editor->ExecuteCommand("edit/line/delete"); });
		commands["runtimeInput"]->Clicked.AttachLambda([this](auto *, auto&) { document.Load("runtime.ass"); });
		commands["reloadInput"]->Clicked.AttachLambda([this](auto *, auto&) { document.Load("input.ass"); });
		commands["finish"]->Clicked.AttachLambda([this](auto *, auto&) { document.SaveAs("final.ass"); owner.Close(); });
		CaptureKey(owner);
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) {running=false;editor.reset();owner_activation.Deactivate();loader.CancelAndWait();queue.Flush(); });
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
		Require(plugin && SearchReplaceDialogsPlugin::instance && GetCurrentController()->AutomationService() == &plugin->automation && GetCurrentController()->ClipboardService() == &plugin->clipboard, "Owned Search Replace automation/clipboard identity mismatch");
		std::ifstream settings("transport.txt");
		std::string mode;
		int port = 0;
		settings >> mode >> port;
		Require(mode == "http", "Find/Replace production boundary requires HTTP");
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
