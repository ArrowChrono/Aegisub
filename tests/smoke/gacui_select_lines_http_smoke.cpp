#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style_storage.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/select_lines_dialog.h"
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

class SelectLinesDialogsPlugin : public Object, public IGuiPlugin {
	public:
	inline static SelectLinesDialogsPlugin *instance = nullptr;
	ObservedDialogs dialogs;
	GUI_PLUGIN_NAME(Custom_SelectLinesDialogsPlugin) {
		GUI_PLUGIN_DEPEND(Custom_AutomationFixturePlugin);
	}
	void Load(bool, bool) override {
		instance = this;
		GetNativeServiceSubstitution()->Substitute(&dialogs, false);
	}
	void Unload(bool, bool) override { GetNativeServiceSubstitution()->Unsubstitute(&dialogs); }
};
GUI_REGISTER_PLUGIN(SelectLinesDialogsPlugin)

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
	int sequence = 0, generations = 0, captures = 0, action_sequence = 0;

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
			if (a.code != VKEY::KEY_F10 || a.ctrl || a.alt || a.shift || a.osSuper || a.handled)
				return;
			a.handled = true;
			try {
				auto const next = captures + 1;
				CaptureWindow(w, "select-lines-http-" + std::to_string(next) + ".bmp");
				captures = next;
			}
			catch (...) {
				error = FailureText(std::current_exception());
			}
		});
	}
	void Observe() {
		Require(error.empty(), error.c_str());
		auto *dialog = editor->GetSelectLinesDialog();
		bool open = dialog && dialog->GetWindow()->GetOpening();
		auto& dialogs = SelectLinesDialogsPlugin::instance->dialogs;
		bool message = dialogs.message && dialogs.message->GetOpening();
		bool geometry = true;
		std::ostringstream out;
		out << R"({"open":)" << (open ? "true" : "false") << R"(,"message":)" << (message ? "true" : "false")
			<< R"(,"message_request_active":)" << (dialogs.request_active ? "true" : "false")
			<< R"(,"message_created":)" << dialogs.created << R"(,"message_returned":)" << dialogs.returned
			<< R"(,"message_ok_clicked":)" << dialogs.ok_clicked
			<< R"(,"message_last_result":)" << static_cast<int>(dialogs.last_result)
			<< R"(,"message_title":)" << Json(dialogs.message_model ? Narrow(dialogs.message_model->GetTitle()) : "")
			<< R"(,"message_text":)" << Json(dialogs.message_model ? Narrow(dialogs.message_model->GetText()) : "")
			<< R"(,"message_icon":)" << (dialogs.message_model ? static_cast<int>(dialogs.message_model->GetIcon()) : -1)
			<< R"(,"message_vm_result":)" << (dialogs.message_model && dialogs.message_model->GetResult() ? static_cast<int>(dialogs.message_model->GetResult()->GetButton()) : -1)
			<< R"(,"action_sequence":)" << action_sequence << R"(,"generation":)" << generations << R"(,"captureDone":)" << captures
			<< R"(,"owner_enabled":)" << (owner.GetEnabled() ? "true" : "false")
			<< R"(,"revision":)" << document.Revision() << R"(,"can_undo":)" << (document.CanUndo() ? "true" : "false")
			<< R"(,"can_redo":)" << (document.CanRedo() ? "true" : "false") << R"(,"modified":)" << (document.IsModified() ? "true" : "false")
			<< R"(,"draft":)" << (editor->HasDraft() ? "true" : "false")
			<< R"(,"start":)" << Json(Narrow(editor->GetStartEditor()->GetText()))
			<< R"(,"end":)" << Json(Narrow(editor->GetEndEditor()->GetText()))
			<< R"(,"body":)" << Json(Narrow(editor->GetTextEditor()->GetText()))
			<< R"(,"actor":)" << Json(Narrow(editor->GetActorEditor()->GetText()))
			<< R"(,"effect":)" << Json(Narrow(editor->GetEffectEditor()->GetText()))
			<< R"(,"active":)" << document.ActiveRow() << R"(,"anchor":)" << document.AnchorRow() << R"(,"selected":[)";
		auto const& selected = document.SelectedRows();
		for (std::size_t i = 0; i < selected.size(); ++i) {
			if (i)
				out << ',';
			out << selected[i];
		}
		auto caret = document.TextSelection();
		out << R"(],"caret":[)" << caret.insertion_point << ',' << caret.selection_start << ',' << caret.selection_end << R"(],"events":)";
		Strings(out, Events());
		std::vector<std::pair<AssDialogue const *, int>> pointers;
		int row = 0;
		for (auto const& line : document.ReadOnlyFile()->Events)
			pointers.emplace_back(&line, row++);
		std::ranges::sort(pointers, [](auto const& a, auto const& b) { return std::less<AssDialogue const *>{}(a.first, b.first); });
		out << R"(,"pointer_order":[)";
		for (std::size_t i = 0; i < pointers.size(); ++i) {
			if (i)
				out << ',';
			out << pointers[i].second;
		}
		out << R"(],"options":{"text":)" << Json(OPT_GET("Tool/Select Lines/Text")->GetString());
		for (auto key : {"Condition", "Mode", "Field", "Action"})
			out << ',' << Json(key) << ':' << OPT_GET(std::string("Tool/Select Lines/") + key)->GetInt();
		for (auto key : {"Case", "Dialogue", "Comment"})
			out << ',' << Json(key) << ':' << (OPT_GET(std::string("Tool/Select Lines/Match/") + key)->GetBool() ? "true" : "false");
		out << R"(},"fields":{"text":)" << Json(open ? Narrow(dialog->GetMatchText()->GetText()) : "");
		if (open)
			for (auto name : {"matches", "unmatching", "caseSensitive", "exact", "contains", "regex", "textField", "styleField", "actorField", "effectField", "dialogue", "comments", "set", "add", "subtract", "intersect"})
				out << ',' << Json(name) << ':' << (static_cast<GuiSelectableButton *>(dialog->GetButton(name))->GetSelected() ? "true" : "false");
		out << R"(},"targets":{)";
		bool first = true;
		auto emit = [&](char const *name, GuiWindow& window, GuiGraphicsComposition *node) {
			auto b = node->GetGlobalBounds();
			auto client = window.GetClientSize();
			geometry = geometry && b.Width() > 0 && b.Height() > 0 && b.x1 >= 0 && b.y1 >= 0 && b.x2 <= client.x && b.y2 <= client.y;
			if (!first)
				out << ',';
			first = false;
			Target(out, name, window, node);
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
			Require(ok, "SDK notification did not expose OK control");
			emit("message_ok", *dialogs.message, ok->GetBoundsComposition());
		}
		else {
			if (open) {
				emit("matchText", *dialog->GetWindow(), dialog->GetMatchText()->GetBoundsComposition());
				for (auto name : {"matches", "unmatching", "caseSensitive", "exact", "contains", "regex", "textField", "styleField", "actorField", "effectField", "dialogue", "comments", "set", "add", "subtract", "intersect", "apply", "accept", "cancel", "help"})
					emit(name, *dialog->GetWindow(), dialog->GetButton(name)->GetBoundsComposition());
			}
			emit("start", owner, editor->GetStartEditor()->GetBoundsComposition());
			emit("body", owner, editor->GetTextEditor()->GetBoundsComposition());
			for (auto const& [name, button] : commands)
				emit(name.c_str(), owner, button->GetBoundsComposition());
		}
		out << R"(},"geometry_ready":)" << (geometry ? "true" : "false") << '}';
		if (out.str() != last_observation) {
			last_observation = out.str();
			PublishObservation(sequence++, last_observation);
		}
	}
	void Opened(bool new_instance) {
		auto *dialog = editor->GetSelectLinesDialog();
		Require(dialog && dialog->IsOpen(), "Production Select Lines command failed");
		if (new_instance) {
			++generations;
			CaptureKey(*dialog->GetWindow());
			for (auto name : {"apply", "accept"})
				dialog->GetButton(name)->BeforeClicked.AttachLambda([this](auto *, auto&) { ++action_sequence; });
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
		document.SelectMouse(5, {.ctrl = true});
		document.SetTextSelection({.insertion_point = 2, .selection_start = 1, .selection_end = 2});
		baseline = Events();
		Require(document.SelectedRows() == std::vector<int>{0, 2, 5}, "Noncontiguous selection seed failed");
		owner.SetText(L"Automation select lines owner");
		owner.SetClientSize(Size(1100, 850));
		editor = std::make_unique<EditorWindow>(owner, document, loader, nullptr, CreateInteractionSink(owner, owner_activation.GetLifetime()), [this](auto const& e) { error = FailureText(e); }, nullptr, std::shared_ptr<RowClipboard>{}, std::make_shared<agi::hotkey::Hotkey>(agi::fs::path{}, R"({"Default":{"gacui/edit/discard":["Ctrl-Shift-D"]},"Subtitle Edit Box":{"gacui/edit/discard":["Ctrl-Shift-D"]}})"));
		editor->GetTextEditor()->SetCaret(TextPos(0, 1), TextPos(0, 2));
		int x = 10;
		for (auto name : {"open", "external", "finish"}) {
			auto *button = new GuiButton(theme::ThemeName::Button);
			button->SetText(Wide(name));
			button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(x, 810), Size(110, 32)));
			x += 120;
			owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
			commands[name] = button;
		}
		commands["open"]->Clicked.AttachLambda([this](auto *, auto&) { bool fresh = !editor->GetSelectLinesDialog() || !editor->GetSelectLinesDialog()->IsOpen(); editor->ExecuteCommand("tool/line/select"); Opened(fresh); });

		commands["external"]->Clicked.AttachLambda([this](auto *, auto&) { document.SelectMouse(4); document.ApplyMetadata({.actor=std::string("Changed Actor")}); });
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
		Require(plugin && SelectLinesDialogsPlugin::instance && GetCurrentController()->AutomationService() == &plugin->automation && GetCurrentController()->ClipboardService() == &plugin->clipboard, "Owned Select Lines automation/clipboard identity mismatch");
		std::ifstream settings("transport.txt");
		std::string mode;
		int port = 0;
		settings >> mode >> port;
		Require(mode == "http", "Select Lines production boundary requires HTTP");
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
