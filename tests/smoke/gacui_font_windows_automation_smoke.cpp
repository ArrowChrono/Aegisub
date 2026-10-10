#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style.h"
#include "ass_style_storage.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/font_picker_dialog.h"
#include "ui/gacui/ui_services.h"
#include "font_family_catalog_cache.h"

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
	bool tag_interior = false;
	int sequence = 0, generations = 0, captures = 0;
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
			if (a.code != VKEY::KEY_F10 || a.ctrl || a.alt || a.shift || a.osSuper || a.handled)
				return;
			a.handled = true;
			try {
				auto const next = captures + 1;
				CaptureWindow(w, "font-http-" + std::to_string(next) + ".bmp");
				captures = next;
			}
			catch (...) {
				error = FailureText(std::current_exception());
			}
		});
	}
	void Opened() {
		auto *p = editor->GetFontPickerDialog();
		Require(p && p->IsOpen(), "Real owner Font button failed to enter production PickFont");
		++generations;
		CaptureKey(*p->GetWindow());
	}
	void Observe() {
		Require(error.empty(), error.c_str());
		auto *p = editor->GetFontPickerDialog();
		bool open = p && p->GetWindow()->GetOpening();
		auto selection = document.TextSelection();
		std::ostringstream o;
		o << R"({"open":)" << (open ? "true" : "false") << R"(,"generation":)" << generations << R"(,"captureDone":)" << captures
		  << R"(,"revision":)" << document.Revision() << R"(,"can_undo":)" << (document.CanUndo() ? "true" : "false") << R"(,"can_redo":)" << (document.CanRedo() ? "true" : "false") << R"(,"modified":)" << (document.IsModified() ? "true" : "false")
		  << R"(,"selection":[)" << selection.insertion_point << ',' << selection.selection_start << ',' << selection.selection_end << R"(],"draft":)" << (editor->HasDraft() ? "true" : "false")
		  << R"(,"start":)" << Json(Narrow(editor->GetStartEditor()->GetText())) << R"(,"end":)" << Json(Narrow(editor->GetEndEditor()->GetText())) << R"(,"actor":)" << Json(Narrow(editor->GetActorEditor()->GetText())) << R"(,"effect":)" << Json(Narrow(editor->GetEffectEditor()->GetText())) << R"(,"body":)" << Json(Narrow(editor->GetTextEditor()->GetText()))
		  << R"(,"events":)";
		Strings(o, Events());
		if (tag_interior) {
			o << R"(,"tag_interior":true,"active_row":)" << document.ActiveRow() << R"(,"selected_rows":[)";
			bool first = true;
			for (int row : document.SelectedRows()) {
				if (!first)
					o << ',';
				o << row;
				first = false;
			}
			o << R"(],"ids":[)";
			first = true;
			for (auto const& line : document.ReadOnlyFile()->Events) {
				if (!first)
					o << ',';
				o << line.Id;
				first = false;
			}
			auto *body = editor->GetTextEditor();
			o << R"(],"body_selection":[)" << body->GetCaretBegin().column << ',' << body->GetCaretEnd().column << ']'
			  << R"(,"title":)" << Json(document.ReadOnlyFile()->GetScriptInfo("Title"))
			  << R"(,"unknown_field":)" << Json(document.ReadOnlyFile()->GetScriptInfo("UnknownField"))
			  << R"(,"script_type":)" << Json(document.ReadOnlyFile()->GetScriptInfo("ScriptType"))
			  << R"(,"play_res_x":)" << Json(document.ReadOnlyFile()->GetScriptInfo("PlayResX"))
			  << R"(,"play_res_y":)" << Json(document.ReadOnlyFile()->GetScriptInfo("PlayResY")) << R"(,"styles":)";
			std::vector<std::string> styles;
			for (auto const& style : document.ReadOnlyFile()->Styles)
				styles.push_back(style.GetEntryData());
			Strings(o, styles);
		}
		o << R"(,"clipboard":)" << Json(AutomationFixturePlugin::instance->clipboard.ReadClipboard() ? Narrow(AutomationFixturePlugin::instance->clipboard.ReadClipboard()->GetText()) : std::string{});
		if (open) {
			auto *info = p->GetInformationControl();
			auto ib = info->GetBoundsComposition()->GetGlobalBounds();
			auto pref = info->GetBoundsComposition()->GetPreferredMinSize();
			auto min = info->GetBoundsComposition()->GetCachedMinSize();
			auto client = p->GetWindow()->GetClientSize();
			auto native = p->GetWindow()->GetNativeWindow();
			auto nclient = native->GetClientSize();
			auto nmin = native->Convert(p->GetWindow()->GetBoundsComposition()->GetCachedMinSize());
			auto container = info->GetContainerComposition()->GetGlobalBounds();
			auto viewport = info->GetContainerComposition()->GetParent()->GetGlobalBounds();
			o << R"(,"document_width":)" << container.Width() << R"(,"viewport_width":)" << viewport.Width();
			o << R"(,"size_status":)" << Json(Narrow(p->GetStatusControl()->GetText()));
			o << R"(,"size_up_enabled":)" << (p->GetSizeStepButton(true)->GetEnabled() ? "true" : "false")
			  << R"(,"size_down_enabled":)" << (p->GetSizeStepButton(false)->GetEnabled() ? "true" : "false")
			  << R"(,"accept_enabled":)" << (p->GetButton(FontPickerAction::Accept)->GetEnabled() ? "true" : "false");
			o << R"(,"face":)" << Json(Narrow(p->GetFaceEditor()->GetText())) << R"(,"size":)" << Json(Narrow(p->GetSizeEditor()->GetText())) << R"(,"information":)" << Json(Narrow(info->GetText()))
			  << R"(,"info_height":)" << ib.Height() << R"(,"info_preferred":[)" << pref.x << ',' << pref.y << R"(],"info_minimum":[)" << min.x << ',' << min.y << R"(],"client":[)" << client.x << ',' << client.y << R"(],"nativefit":)" << (nclient.x.value >= nmin.x.value && nclient.y.value >= nmin.y.value ? "true" : "false")
			  << R"(,"horizontal_enabled":)" << (info->GetHorizontalScroll()->GetEnabled() ? "true" : "false") << R"(,"horizontal_position":)" << info->GetHorizontalScroll()->GetPosition()
			  << R"(,"bold":)" << (p->GetBoldControl()->GetSelected() ? "true" : "false") << R"(,"italic":)" << (p->GetItalicControl()->GetSelected() ? "true" : "false") << R"(,"underline":)" << (p->GetUnderlineControl()->GetSelected() ? "true" : "false") << R"(,"replace":)" << (p->GetReplaceExplicitControl()->GetSelected() ? "true" : "false")
			  << R"(,"family_selected":)" << p->GetFamilyList()->GetSelectedItemIndex()
			  << R"(,"family_popup":)" << (p->GetFamilyCombo()->GetSubMenuOpening() ? "true" : "false")
			  << R"(,"family_choice":)" << Json(p->GetFamilyList()->GetSelectedItemIndex() >= 0 ? Narrow(p->GetFamilyList()->GetItems()[p->GetFamilyList()->GetSelectedItemIndex()]->GetText()) : std::string{});
		}
		o << R"(,"targets":{)";
		bool first = true;
		auto emit = [&](char const *name, GuiWindow& w, GuiControl *c) {if(!first)o<<',';first=false;Target(o,name,w,c->GetBoundsComposition()); };
		if (open) {
			auto& w = *p->GetWindow();
			emit("face", w, p->GetFaceEditor());
			emit("family", w, p->GetFamilyCombo());
			emit("size", w, p->GetSizeEditor());
			emit("up", w, p->GetSizeStepButton(true));
			emit("down", w, p->GetSizeStepButton(false));
			emit("bold", w, p->GetBoldControl());
			emit("italic", w, p->GetItalicControl());
			emit("underline", w, p->GetUnderlineControl());
			emit("replace", w, p->GetReplaceExplicitControl());
			emit("information", w, p->GetInformationControl());
			emit("copy", w, p->GetButton(FontPickerAction::CopyInformation));
			emit("accept", w, p->GetButton(FontPickerAction::Accept));
			emit("cancel", w, p->GetButton(FontPickerAction::Cancel));
		}
		else {
			emit("open", owner, editor->GetButton(EditorAction::Font));
			emit("undo", owner, editor->GetButton(EditorAction::Undo));
			emit("redo", owner, editor->GetButton(EditorAction::Redo));

			emit("start", owner, editor->GetStartEditor());
			emit("body", owner, editor->GetTextEditor());
		}
		o << "}}";
		auto s = o.str();
		if (s != last_observation) {
			PublishObservation(sequence++, s);
			last_observation = s;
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
			owner.Close();
		}
	}
	void Run() {
		std::ifstream mode_file("fixture-mode.txt");
		std::string mode;
		mode_file >> mode;
		tag_interior = mode == "font-tag-interior";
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
		auto warm_started = std::chrono::steady_clock::now();
		font_family_catalog_cache::GetSnapshot();
		std::ofstream("catalog-prerequisite.json") << R"({"source":"actual Windows platform catalog","warm_elapsed_ms":)" << std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - warm_started).count() << R"(,"cold_fallback_covered":false})";
		auto model = BuildGacFontFamilySelectionModel();
		Require(model.catalog && model.ResolveRecord("Arial") && model.ResolveRecord("Courier New"), "prerequisite_missing: actual Windows catalog requires Arial and Courier New");
		document.Load("font-input.ass");
		document.SelectMouse(0);
		document.SelectMouse(1, {.ctrl = true});
		document.SelectMouse(0, {.ctrl = true});
		document.SelectMouse(0, {.ctrl = true});
		Require(document.SelectedRows() == std::vector<int>{0, 1}, "Independent selected rows seed failed");
		document.SetTextSelection({.insertion_point = 3, .selection_start = 3, .selection_end = 3});
		baseline = Events();
		if (tag_interior) {
			Require(baseline == std::vector<std::string>{
									"Dialogue: 3,0:00:01.00,0:00:04.00,Default,HTTP Actor,11,22,33,HTTP Effect,你😀{\\b650\\i1}A日本é🌏 tail",
									"Dialogue: 7,0:00:05.00,0:00:08.00,Default,Second,44,55,66,Second Effect,{\\b650\\i1\\u0}e\u0301éB日本é🌏 tail",
									"Comment: 5,0:00:09.00,0:00:12.00,Default,Untouched,77,88,99,Comment Effect,unselected unchanged"},
					"Independent complete tag-interior event seed failed");
			document.SetTextSelection({});
		}
		else {
			Require(baseline == std::vector<std::string>{
									"Dialogue: 0,0:00:01.00,0:00:04.00,Default,HTTP Actor,0,0,0,HTTP Effect,甲🌏乙 first",
									"Dialogue: 0,0:00:05.00,0:00:08.00,Default,Second,0,0,0,,丁🌙戊 second",
									"Dialogue: 0,0:00:09.00,0:00:12.00,Default,Untouched,0,0,0,,己🌞庚 third"},
					"Independent complete Unicode event seed failed");
		}
		Require(!document.CanUndo() && !document.CanRedo() && !document.IsModified(), "Fresh seed is not clean");
		owner.SetText(L"Automation font owner");
		owner.SetClientSize(Size(1100, 850));
		editor = std::make_unique<EditorWindow>(owner, document, loader, nullptr, CreateInteractionSink(owner, owner_activation.GetLifetime()), [this](auto const& e) { error = FailureText(e); }, nullptr, std::shared_ptr<RowClipboard>{}, std::make_shared<agi::hotkey::Hotkey>(agi::fs::path{}, R"({"Default":{"gacui/edit/discard":["Ctrl-Shift-D"]},"Subtitle Edit Box":{"gacui/edit/discard":["Ctrl-Shift-D"]}})"));
		int const caret = tag_interior ? 0 : 3;
		editor->GetTextEditor()->SetCaret(TextPos(0, caret), TextPos(0, caret));
		editor->GetButton(EditorAction::Font)->Clicked.AttachLambda([this](auto *, auto&) {try{Opened();}catch(...){error=FailureText(std::current_exception());} });
		CaptureKey(owner);
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) {running=false;editor.reset();owner_activation.Deactivate();loader.CancelAndWait();queue.Flush(); });
		GetCurrentController()->CallbackService()->InstallListener(this);
		auto cleanup = agi::make_scope_exit([this] {running=false;GetCurrentController()->CallbackService()->UninstallListener(this); });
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
		Require(plugin && GetCurrentController()->AutomationService() == &plugin->automation && GetCurrentController()->ClipboardService() == &plugin->clipboard, "Owned font automation/clipboard identity mismatch");
		std::ifstream settings("transport.txt");
		std::string mode;
		int port = 0;
		settings >> mode >> port;
		Require(mode == "http", "Font production boundary requires HTTP");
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
