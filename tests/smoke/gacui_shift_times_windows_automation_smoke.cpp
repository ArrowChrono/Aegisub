#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "options.h"
#include "subtitle_matcher.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/shift_times_dialog.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/ui_services.h"
#include "ui/gacui/workspace_window.h"
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <algorithm>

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
std::string ErrorText(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& e) {
		return e.GetMessage();
	}
	catch (vl::Exception const& e) {
		return Narrow(e.Message());
	}
	catch (...) {
		return FailureText(error);
	}
}
class ObservedDialogs final : public FakeDialogService {
	GuiWindow *CreateMessageBoxDialog(Ptr<IMessageBoxDialogViewModel> model) override {
		message = FakeDialogService::CreateMessageBoxDialog(model);
		auto *created = message;
		message->WindowClosed.AttachLambda([this, created](auto *, auto&) { if (message == created) message = nullptr; });
		message->GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([created, this](auto *, GuiKeyEventArgs& args) {
			if (args.code == VKEY::KEY_F10 && !args.ctrl && !args.alt && !args.shift && !args.osSuper) {
				args.handled = true;
				try {
					auto file = "shift-history-message-" + std::to_string(returned + 1) + ".bmp";
					CaptureWindow(*created, file);
					captures.push_back(file);
				}
				catch (...) {
					capture_error = FailureText(std::current_exception());
				}
			}
		});
		return message;
	}

	public:
	GuiWindow *message = nullptr;
	INativeWindow *request_owner = nullptr;
	WString text, title;
	int returned = 0;
	std::vector<std::string> captures;
	std::string capture_error;
	MessageBoxButtonsOutput ShowMessageBox(INativeWindow *window, WString const& message_text, WString const& message_title,
										   MessageBoxButtonsInput buttons, MessageBoxDefaultButton default_button, MessageBoxIcons icon, MessageBoxModalOptions modal) override {
		request_owner = window;
		text = message_text;
		title = message_title;
		auto result = FakeDialogService::ShowMessageBox(window, message_text, message_title, buttons, default_button, icon, modal);
		++returned;
		return result;
	}
};
class ShiftDialogsPlugin : public Object, public IGuiPlugin {
	public:
	inline static ShiftDialogsPlugin *instance = nullptr;
	ObservedDialogs dialogs;
	GUI_PLUGIN_NAME(Custom_ShiftDialogsPlugin) { GUI_PLUGIN_DEPEND(Custom_AutomationFixturePlugin); }
	void Load(bool, bool) override {
		instance = this;
		GetNativeServiceSubstitution()->Substitute(&dialogs, false);
	}
	void Unload(bool, bool) override { GetNativeServiceSubstitution()->Unsubstitute(&dialogs); }
};
GUI_REGISTER_PLUGIN(ShiftDialogsPlugin)

class Fixture final : public INativeControllerListener {
	std::string fatal, previous;
	MainQueue queue{[this](auto const& e) { fatal = ErrorText(e); }};
	AppRuntime runtime;
	SubtitleDocument document;
	SubtitleLoader loader;
	GuiWindow owner{theme::ThemeName::Window};
	agi::ui::UiActivationScope owner_activation;
	std::unique_ptr<WorkspaceWindow> workspace;
	agi::vfr::Framerate fps;
	GuiWindow *hooked = nullptr;
	std::vector<std::string> captures, errors;
	std::vector<int> ids;
	int sequence = 0, generations = 0, clipboard_seed = 0;
	bool running = false, observing = false;
	GuiButton *ShiftButton() const {
		for (auto const& [name, button] : workspace->Editor().GetMainToolbarButtons())
			if (name == "time/shift")
				return button;
		throw std::runtime_error("Production Shift Times toolbar button is absent");
	}
	void Target(std::ostream& out, char const *name, GuiWindow& host, GuiGraphicsComposition *node, bool composition = false) {
		auto b = node->GetGlobalBounds();
		Require(host.GetOpening() && node->GetRelatedControlHost() == &host && b.Width() > 0 && b.Height() > 0, "Target has no real native host geometry");
		out << Json(name) << R"(:{"window_title":)" << Json(Narrow(host.GetText())) << R"(,"window_id":)" << Json(std::to_string(reinterpret_cast<std::uintptr_t>(host.GetNativeWindow())))
			<< R"(,"kind":)" << Json(composition ? "composition" : "control") << R"(,"center":[)" << (b.x1 + b.x2) / 2 << ',' << (b.y1 + b.y2) / 2 << R"(],"bounds":{"x1":)" << b.x1 << R"(,"y1":)" << b.y1 << R"(,"x2":)" << b.x2 << R"(,"y2":)" << b.y2 << "}}";
	}
	void Hook(ShiftTimesDialog& dialog) {
		auto *host = dialog.GetWindow();
		if (hooked == host)
			return;
		hooked = host;
		int generation = ++generations;
		host->WindowClosed.AttachLambda([this](auto *, auto&) { hooked = nullptr; });
		host->GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([this, host, generation](auto *, GuiKeyEventArgs& args) {
			if (args.ctrl || args.alt || args.shift || args.osSuper || args.handled)
				return;
			if (args.code == VKEY::KEY_F4 || args.code == VKEY::KEY_F6 || args.code == VKEY::KEY_F7) {
				args.handled = true;
				auto writer = AutomationFixturePlugin::instance->clipboard.WriteClipboard();
				Require(static_cast<bool>(writer), "Owned clipboard writer unavailable");
				clipboard_seed = args.code == VKEY::KEY_F4 ? 3 : args.code == VKEY::KEY_F7 ? 1
																						   : 2;
				writer->SetText(clipboard_seed == 3 ? L"596:31:05.64" : clipboard_seed == 1 ? L"0:00:01.25"
																							: L"+0:00:01.25");
				writer->Submit();
			}
			else if (args.code == VKEY::KEY_F5) {
				args.handled = true;
				fps = agi::vfr::Framerate({0, 1000, 4000, 4800, 5000, 5070, 5190, 5400, 7800, 8000, 8090, 8250, 8500,
										   9000, 12000, 12800, 13000, 13110, 13270, 13500, 15800, 16000, 16130, 16310, 16500, 17000, 20000, 20300});
				workspace->Editor().RefreshVideoState();
			}
			else if (args.code == VKEY::KEY_F8) {
				args.handled = true;
				fps = fps.IsLoaded() ? agi::vfr::Framerate{} : agi::vfr::Framerate(25.0);
				workspace->Editor().RefreshVideoState();
			}
			else if (args.code == VKEY::KEY_F9) {
				args.handled = true;
				if (document.SelectedRows().empty()) {
					document.SelectMouse(1);
					document.SelectMouse(3, {.ctrl = true});
				}
				else {
					SearchReplaceSettings match{.find = "__shift_fixture_no_matching_text__",
												.field = SearchReplaceSettings::Field::TEXT,
												.limit_to = SearchReplaceSettings::Limit::ALL};
					document.SelectLines(match, false, true, true, SelectLinesAction::Set);
				}
			}
			else if (args.code == VKEY::KEY_F10) {
				args.handled = true;
				try {
					auto path = "shift-times-" + std::to_string(generation) + ".bmp";
					CaptureWindow(*host, path);
					captures.push_back(path);
				}
				catch (...) {
					fatal = ErrorText(std::current_exception());
				}
			}
		});
	}
	void Observe() {
		Require(fatal.empty(), fatal.c_str());
		auto *dialog = workspace->Editor().GetShiftTimesDialog();
		bool open = dialog && dialog->GetWindow()->GetOpening();
		auto& messages = ShiftDialogsPlugin::instance->dialogs;
		bool message_open = messages.message && messages.message->GetOpening();
		if (open)
			Hook(*dialog);
		auto& host = message_open ? *messages.message : open ? *dialog->GetWindow()
															 : owner;
		auto minimum = host.GetNativeWindow()->Convert(host.GetBoundsComposition()->GetCachedMinSize());
		auto client = host.GetNativeWindow()->GetClientSize();
		bool ready = client.x.value >= minimum.x.value && client.y.value >= minimum.y.value;
		std::ostringstream out;
		out << R"({"shift_open":)" << (open ? "true" : "false") << R"(,"shift_pending":)" << (dialog && dialog->IsOpen() && !open ? "true" : "false")
			<< R"(,"message_open":)" << (message_open ? "true" : "false")
			<< R"(,"message_title":)" << Json(Narrow(messages.title)) << R"(,"message_text":)" << Json(Narrow(messages.text))
			<< R"(,"message_returned":)" << messages.returned << R"(,"message_capture_error":)" << Json(messages.capture_error)
			<< R"(,"message_shift_owned":)" << (dialog && messages.request_owner == dialog->GetWindow()->GetNativeWindow() ? "true" : "false")
			<< R"(,"shift_enabled":)" << (open && dialog->GetWindow()->GetEnabled() ? "true" : "false")
			<< R"(,"clipboard_seed":)" << clipboard_seed << R"(,"generation":)" << generations << R"(,"owner_enabled":)" << (owner.GetEnabled() ? "true" : "false") << R"(,"geometry_ready":)" << (ready ? "true" : "false")
			<< R"(,"fps_vfr":)" << (fps.IsVFR() ? "true" : "false") << R"(,"fps_loaded":)" << (fps.IsLoaded() ? "true" : "false") << R"(,"revision":)" << document.Revision() << R"(,"can_undo":)" << (document.CanUndo() ? "true" : "false")
			<< R"(,"can_redo":)" << (document.CanRedo() ? "true" : "false") << R"(,"modified":)" << (document.IsModified() ? "true" : "false") << R"(,"active_row":)" << document.ActiveRow()
			<< R"(,"anchor_row":)" << document.AnchorRow() << R"(,"events":[)";
		bool first = true;
		for (auto const& event : document.ReadOnlyFile()->Events) {
			if (!first)
				out << ',';
			first = false;
			out << Json(event.GetEntryData());
		}
		out << R"(],"timings":[)";
		first = true;
		for (auto const& event : document.ReadOnlyFile()->Events) {
			if (!first)
				out << ',';
			first = false;
			out << '[' << event.Start.GetMillisecond() << ',' << event.End.GetMillisecond() << ']';
		}
		out << R"(],"ids":[)";
		first = true;
		for (auto const& event : document.ReadOnlyFile()->Events) {
			if (!first)
				out << ',';
			first = false;
			out << event.Id;
		}
		out << R"(],"selected_rows":[)";
		first = true;
		for (int row : document.SelectedRows()) {
			if (!first)
				out << ',';
			first = false;
			out << row;
		}
		auto bookmark = document.TextSelection();
		out << R"(],"text_selection":[)" << bookmark.insertion_point << ',' << bookmark.selection_start << ',' << bookmark.selection_end << R"(],"captures":[)";
		first = true;
		for (auto const& capture : captures) {
			if (!first)
				out << ',';
			first = false;
			out << Json(capture);
		}
		out << R"(],"message_captures":[)";
		first = true;
		for (auto const& capture : messages.captures) {
			if (!first) out << ',';
			first = false;
			out << Json(capture);
		}
		out << R"(],"errors":[)";
		first = true;
		for (auto const& error : errors) {
			if (!first)
				out << ',';
			first = false;
			out << Json(error);
		}
		out << R"(],"history_count":)" << (dialog ? dialog->HistorySize() : 0);
		if (open) {
			auto const& settings = dialog->Settings();
			auto *time = static_cast<GuiSinglelineTextBox *>(dialog->GetControl("timeInput"));
			out << R"(,"time_caret":[)" << time->GetCaretBegin().column << ',' << time->GetCaretEnd().column << ']';
			out << R"(,"settings":{"by_time":)" << (settings.by_time ? "true" : "false") << R"(,"time":)" << settings.time << R"(,"backward":)" << (settings.backward ? "true" : "false") << R"(,"mode":)" << settings.mode << R"(,"fields":)" << settings.fields << R"(},"controls":{)";
			first = true;
			for (auto name : {"byTime", "byFrames", "timeInput", "frameInput", "forward", "backward", "all", "selected", "onward", "both", "start", "end", "history", "clear", "accept", "cancel", "help"}) {
				if (!first)
					out << ',';
				first = false;
				auto *control = dialog->GetControl(name);
				out << Json(name) << R"(:{"text":)" << Json(Narrow(control->GetText())) << R"(,"enabled":)" << (control->GetEnabled() ? "true" : "false");
				if (auto *radio = dynamic_cast<GuiSelectableButton *>(control))
					out << R"(,"selected":)" << (radio->GetSelected() ? "true" : "false");
				out << '}';
			}
			out << '}';
		}
		out << R"(,"targets":{)";
		if (ready && message_open) {
			std::vector<GuiGraphicsComposition *> nodes{messages.message->GetBoundsComposition()};
			GuiButton *ok = nullptr;
			while (!nodes.empty()) {
				auto *node = nodes.back();
				nodes.pop_back();
				if (auto *button = dynamic_cast<GuiButton *>(node->GetAssociatedControl()); button && button->GetText() == L"OK") {
					Require(!ok || ok == button, "Shift history notification has multiple OK controls");
					ok = button;
				}
				for (auto *child : node->Children())
					nodes.push_back(child);
			}
			Require(ok, "Shift history notification has no OK control");
			Target(out, "message_ok", host, ok->GetBoundsComposition());
		}
		else if (ready && open) {
			first = true;
			for (auto name : {"byTime", "byFrames", "timeInput", "frameInput", "forward", "backward", "all", "selected", "onward", "both", "start", "end", "history", "clear", "accept", "cancel", "help"}) {
				if (!first)
					out << ',';
				first = false;
				Target(out, name, host, dialog->GetControl(name)->GetBoundsComposition());
			}
			auto *list = static_cast<GuiTextList *>(dialog->GetControl("history"));
			if (auto *item = list->GetArranger()->GetVisibleStyle(0)) {
				auto const bounds = item->GetGlobalBounds();
				if (dialog->HistorySize() && item->GetRelatedControlHost() == &host && bounds.Width() > 0 && bounds.Height() > 0) {
					out << ',';
					Target(out, "historyFirst", host, item, true);
				}
			}
		}
		else if (ready)
			Target(out, "shift", owner, ShiftButton()->GetBoundsComposition());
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
			queue.Flush();
			Observe();
		}
		catch (...) {
			fatal = ErrorText(std::current_exception());
			std::ofstream("fixture-result.txt") << "STATUS failed\n"
												<< fatal;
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
		options.ui_timer_host = CreateUiTimerHost([this](auto const& e) { fatal = ErrorText(e); });
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string failure;
		Require(runtime.Initialize(std::move(options), failure), failure.c_str());
		document.Load("shift-times-input.ass");
		document.SelectMouse(1);
		document.SelectMouse(3, {.ctrl = true});
		document.SetTextSelection({.insertion_point = 3, .selection_start = 1, .selection_end = 3});
		for (auto const& event : document.ReadOnlyFile()->Events)
			ids.push_back(event.Id);
		owner.SetClientSize(Size(1100, 900));
		workspace = std::make_unique<WorkspaceWindow>(owner, document, loader, CreateFileDialogService(owner, owner_activation.GetLifetime()), CreateInteractionSink(owner, owner_activation.GetLifetime()), [this](auto const& e) {
			auto error = ErrorText(e);
			errors.push_back(error);
			auto *dialog = workspace->Editor().GetShiftTimesDialog();
			Require(dialog && dialog->IsOpen(), "Shift rejection lost its original dialog");
			GetCurrentController()->DialogService()->ShowMessageBox(dialog->GetWindow()->GetNativeWindow(),
																	u8tow(U8String::CopyFrom(reinterpret_cast<char8_t const *>(error.data()), static_cast<vint>(error.size()))), L"Invalid timing", INativeDialogService::DisplayOK,
																	INativeDialogService::DefaultFirst, INativeDialogService::IconError);
		});
		workspace->SetDisplayMode(false, false);
		workspace->Editor().SetTimecodesCallback([this] { return fps.IsLoaded() ? &fps : nullptr; });
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) { running=false; owner_activation.Deactivate(); loader.CancelAndWait(); });
		GetCurrentController()->CallbackService()->InstallListener(this);
		auto uninstall = agi::make_scope_exit([this] { running=false; GetCurrentController()->CallbackService()->UninstallListener(this); });
		running = true;
		GetApplication()->Run(&owner);
		workspace.reset();
		queue.Flush();
		Require(fatal.empty() && errors == std::vector<std::string>{"Shifted time exceeds the signed integer range"},
			"Shift Times fixture did not report exactly the expected late-row rejection");
		std::vector<int> final_ids;
		for (auto const& event : document.ReadOnlyFile()->Events)
			final_ids.push_back(event.Id);
		Require(final_ids == ids && !document.IsModified() && !document.CanUndo(), "Final Undo did not restore the pristine document IDs/history");
		std::ofstream("state.json") << previous;
		runtime.Shutdown();
		std::ofstream("fixture-result.txt") << "STATUS passed\nscope=shift_times_representative_http\nnormal_exit=true\n";
	}
};
}
void GuiMain() {
	try {
		RequireIsolatedKeyDesktop();
		auto *plugin = AutomationFixturePlugin::instance;
		Require(plugin && GetCurrentController()->AutomationService() == &plugin->automation && GetCurrentController()->ClipboardService() == &plugin->clipboard, "Owned native automation services absent");
		std::ifstream transport("transport.txt");
		std::string mode;
		int port = 0;
		transport >> mode >> port;
		Require(mode == "http", "Shift Times requires real HTTP");
		windows::StartWindowsHttpAutomationService(L"Automation/AegisubColourFixture", port);
		auto stop = agi::make_scope_exit([] { windows::StopWindowsHttpAutomationService(); });
		Fixture fixture;
		fixture.Run();
	}
	catch (...) {
		std::ofstream("fixture-result.txt", std::ios::app) << "STATUS failed\n"
														   << ErrorText(std::current_exception());
	}
}
