#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_info.h"
#include "ass_style.h"
#include "ass_style_storage.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/timing_processor_dialog.h"
#include "ui/gacui/ui_services.h"
#include "options.h"

#include "ui/gacui/subtitle_loader.h"

#include <libaegisub/hotkey.h>
#include <libaegisub/exception.h>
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

std::string ErrorText(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& e) {
		return e.GetMessage();
	}
	catch (std::exception const& e) {
		return e.what();
	}
	catch (...) {
		return "Unknown exception";
	}
}
class ObservedDialogs final : public FakeDialogService {
	GuiWindow *CreateMessageBoxDialog(Ptr<IMessageBoxDialogViewModel> model) override {
		message = FakeDialogService::CreateMessageBoxDialog(model);
		auto *created = message;
		message->WindowClosed.AttachLambda([this, created](auto *, auto&) { if (message == created) message = nullptr; });
		return message;
	}

	public:
	GuiWindow *message = nullptr;
	INativeWindow *request_owner = nullptr;
	WString text, title;
	int returned = 0;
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
class TimingDialogsPlugin : public Object, public IGuiPlugin {
	public:
	inline static TimingDialogsPlugin *instance = nullptr;
	ObservedDialogs dialogs;
	GUI_PLUGIN_NAME(Custom_TimingDialogsPlugin) { GUI_PLUGIN_DEPEND(Custom_AutomationFixturePlugin); }
	void Load(bool, bool) override {
		instance = this;
		GetNativeServiceSubstitution()->Substitute(&dialogs, false);
	}
	void Unload(bool, bool) override { GetNativeServiceSubstitution()->Unsubstitute(&dialogs); }
};
GUI_REGISTER_PLUGIN(TimingDialogsPlugin)

class Fixture final : public INativeControllerListener {
	std::string error, last_observation, reported_error;
	MainQueue queue{[this](auto const& e) { error = ErrorText(e); }};
	AppRuntime runtime;
	agi::ui::UiActivationScope owner_activation;
	SubtitleDocument document;
	SubtitleLoader loader;
	GuiWindow owner{theme::ThemeName::Window};
	std::unique_ptr<EditorWindow> editor;
	std::map<std::string, GuiButton *> commands;
	bool running = false, keys_available = true;
	int sequence = 0, generations = 0, captures = 0, numeric_keyups = 0, blocked_open_checks = 0;
	void Seed() {
		document.Load("input.ass");
		for (int row : {0, 2, 3, 6, 8})
			document.SelectMouse(row, {.ctrl = row != 0});
		document.SetTextSelection({.insertion_point = 2, .selection_start = 1, .selection_end = 2});
	}
	void CaptureKey(GuiWindow& w) {
		w.GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([this, &w](auto *, GuiKeyEventArgs& a) {
			if (a.code != VKEY::KEY_F10 || a.ctrl || a.alt || a.shift || a.osSuper || a.handled)
				return;
			a.handled = true;
			try {
				CaptureWindow(w, "timing-processor-" + std::to_string(captures + 1) + ".bmp");
				++captures;
			}
			catch (...) {
				error = ErrorText(std::current_exception());
			}
		});
	}
	void Observe() {
		Require(error.empty(), error.c_str());
		auto *dialog = editor->GetTimingProcessorDialog();
		bool open = dialog && dialog->GetWindow()->GetOpening();
		auto& messages = TimingDialogsPlugin::instance->dialogs;
		bool message = messages.message && messages.message->GetOpening();
		std::ostringstream out;
		out << R"({"open":)" << (open ? "true" : "false") << R"(,"message":)" << (message ? "true" : "false")
			<< R"(,"message_text":)" << Json(Narrow(messages.text))
			<< R"(,"message_title":)" << Json(Narrow(messages.title))
			<< R"(,"message_returned":)" << messages.returned
			<< R"(,"message_processor_owned":)" << (dialog && messages.request_owner == dialog->GetWindow()->GetNativeWindow() ? "true" : "false")
			<< R"(,"processor_enabled":)" << (open && dialog->GetWindow()->GetEnabled() ? "true" : "false")
			<< R"(,"reported_error":)" << Json(reported_error)
			<< R"(,"owner_enabled":)" << (owner.GetEnabled() ? "true" : "false")
			<< R"(,"owner_draft":)" << (editor->HasDraft() ? "true" : "false")
			<< R"(,"timing_command_enabled":)" << (editor->QueryCommand("tool/time/postprocess").enabled ? "true" : "false") << R"(,"owner_start":)" << Json(Narrow(editor->GetStartEditor()->GetText())) << R"(,"blocked_open_checks":)" << blocked_open_checks << R"(,"numeric_keyups":)" << numeric_keyups << R"(,"generation":)" << generations << R"(,"captureDone":)" << captures
			<< R"(,"revision":)" << document.Revision()
			<< R"(,"can_undo":)" << (document.CanUndo() ? "true" : "false")
			<< R"(,"can_redo":)" << (document.CanRedo() ? "true" : "false")
			<< R"(,"modified":)" << (document.IsModified() ? "true" : "false")
			<< R"(,"active":)" << document.ActiveRow() << R"(,"anchor":)" << document.AnchorRow() << R"(,"selected":[)";
		bool first = true;
		for (auto row : document.SelectedRows()) {
			if (!first)
				out << ',';
			first = false;
			out << row;
		}
		auto caret = document.TextSelection();
		out << R"(],"caret":[)" << caret.insertion_point << ',' << caret.selection_start << ',' << caret.selection_end << R"(],"events":[)";
		first = true;
		for (auto const& line : document.ReadOnlyFile()->Events) {
			if (!first)
				out << ',';
			first = false;
			out << Json(line.GetEntryData());
		}
		out << R"(],"ass_metadata":[)";
		first = true;
		auto metadata = [&](auto const& entries) {
			for (auto const& entry : entries) {
				if (!first)
					out << ',';
				first = false;
				out << Json(entry.GetEntryData());
			}
		};
		metadata(document.ReadOnlyFile()->Info);
		metadata(document.ReadOnlyFile()->Styles);
		out << R"(],"line_ids":[)";
		first = true;
		for (auto const& line : document.ReadOnlyFile()->Events) {
			if (!first)
				out << ',';
			first = false;
			out << line.Id;
		}
		out << R"(],"timing":[)";
		first = true;
		for (auto const& line : document.ReadOnlyFile()->Events) {
			if (!first)
				out << ',';
			first = false;
			out << '[' << line.Start.GetMillisecond() << ',' << line.End.GetMillisecond() << ']';
		}
		out << R"(],"options":{"numbers":[)";
		std::array<char const *, 8> options{"Lead/IN", "Lead/OUT", "Threshold/Adjacent Gap", "Threshold/Adjacent Overlap", "Threshold/Key Start Before", "Threshold/Key Start After", "Threshold/Key End Before", "Threshold/Key End After"};
		for (std::size_t i = 0; i < options.size(); ++i) {
			if (i)
				out << ',';
			out << OPT_GET(std::string("Tool/Timing Post Processor/") + options[i])->GetInt();
		}
		out << R"(],"bias":)" << OPT_GET("Tool/Timing Post Processor/Adjacent Bias")->GetDouble() << R"(},"fields":{)";
		first = true;
		auto field = [&](char const *name) { if (!first) out << ','; first = false; out << Json(name) << ':'; };
		if (open) {
			for (auto name : {"addLeadIn", "addLeadOut", "adjacent", "keyframes", "onlySelection"}) {
				field(name);
				out << (static_cast<GuiSelectableButton *>(dialog->GetControl(name))->GetSelected() ? "true" : "false");
			}
			field("keyframes_enabled");
			out << (dialog->GetControl("keyframes")->GetEnabled() ? "true" : "false");
			field("accept_enabled");
			out << (dialog->GetControl("accept")->GetEnabled() ? "true" : "false");
			field("bias");
			out << static_cast<GuiScroll *>(dialog->GetControl("bias"))->GetPosition();
			for (auto name : {"leadIn", "leadOut", "gap", "overlap", "startBefore", "startAfter", "endBefore", "endAfter"}) {
				field(name);
				out << Json(Narrow(dialog->GetControl(name)->GetText()));
			}
			auto *styles = static_cast<GuiTextList *>(dialog->GetControl("styles"));
			for (vint i = 0; i < styles->GetItems().Count(); ++i) {
				auto name = Narrow(styles->GetItems().Get(i)->GetText());
				field(name.c_str());
				out << (styles->GetItems().Get(i)->GetChecked() ? "true" : "false");
			}
		}
		out << R"(},"targets":{)";
		first = true;
		bool geometry = true;
		auto emit = [&](char const *name, GuiWindow& window, GuiGraphicsComposition *node) {
			auto b = node->GetGlobalBounds();
			auto size = window.GetClientSize();
			geometry &= b.Width() > 0 && b.Height() > 0 && b.x1 >= 0 && b.y1 >= 0 && b.x2 <= size.x && b.y2 <= size.y;
			if (!first)
				out << ',';
			first = false;
			out << Json(name) << R"(:{"window_title":)" << Json(Narrow(window.GetText())) << R"(,"center":[)" << (b.x1 + b.x2) / 2 << ',' << (b.y1 + b.y2) / 2
				<< R"(],"bounds":{"x1":)" << b.x1 << R"(,"y1":)" << b.y1 << R"(,"x2":)" << b.x2 << R"(,"y2":)" << b.y2 << "}}";
		};
		if (message) {
			std::vector<GuiGraphicsComposition *> nodes{messages.message->GetBoundsComposition()};
			GuiButton *ok = nullptr;
			while (!nodes.empty()) {
				auto *node = nodes.back();
				nodes.pop_back();
				if (auto *button = dynamic_cast<GuiButton *>(node->GetAssociatedControl()); button && button->GetText() == L"OK") {
					Require(!ok || ok == button, "Hosted timing notification has multiple OK controls");
					ok = button;
				}
				for (auto *child : node->Children())
					nodes.push_back(child);
			}
			Require(ok, "Hosted timing notification has no OK control");
			emit("message_ok", *messages.message, ok->GetBoundsComposition());
		}
		else if (open) {
			for (auto name : {"addLeadIn", "addLeadOut", "adjacent", "keyframes", "onlySelection", "leadIn", "leadOut", "gap", "overlap", "startBefore", "startAfter", "endBefore", "endAfter", "bias", "all", "none", "accept", "cancel", "help"})
				emit(name, *dialog->GetWindow(), dialog->GetControl(name)->GetBoundsComposition());
			auto *styles = static_cast<GuiTextList *>(dialog->GetControl("styles"));
			for (vint i = 0; i < styles->GetItems().Count(); ++i) {
				auto *style = styles->GetArranger()->GetVisibleStyle(i);
				if (!style) {
					geometry = false;
					continue;
				}
				std::vector<GuiGraphicsComposition *> nodes{style};
				while (!nodes.empty()) {
					auto *n = nodes.back();
					nodes.pop_back();
					if (auto *check = dynamic_cast<GuiSelectableButton *>(n->GetAssociatedControl())) {
						auto name = Narrow(styles->GetItems().Get(i)->GetText());
						emit(name.c_str(), *dialog->GetWindow(), check->GetBoundsComposition());
						break;
					}
					for (auto *child : n->Children())
						nodes.push_back(child);
				}
			}
		}
		else {
			for (auto const& [name, button] : commands)
				emit(name.c_str(), owner, button->GetBoundsComposition());
			emit("ownerStart", owner, editor->GetStartEditor()->GetBoundsComposition());
		}
		out << R"(},"geometry_ready":)" << (geometry ? "true" : "false") << '}';
		if (out.str() != last_observation) {
			last_observation = out.str();
			PublishObservation(sequence++, last_observation);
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
			error = ErrorText(std::current_exception());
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
		options.ui_timer_host = CreateUiTimerHost([this](auto const& f) { error = ErrorText(f); });
		options.initialize_commands = options.initialize_ui_locale = options.register_automation_script_factory = options.warm_subtitles_provider_font_cache = options.register_export_filters = options.install_png_handler = false;
		std::string failure;
		Require(runtime.Initialize(std::move(options), failure), failure.c_str());
		Seed();
		owner.SetText(L"Automation timing processor owner");
		owner.SetClientSize(Size(1100, 850));
		editor = std::make_unique<EditorWindow>(owner, document, loader, nullptr, CreateInteractionSink(owner, owner_activation.GetLifetime()), [this](auto const& e) { reported_error = ErrorText(e); });
		editor->SetTimingProcessorReferenceCallback([this] {
			return TimingProcessorReference{.timecodes = keys_available ? agi::vfr::Framerate(25.0) : agi::vfr::Framerate{},
											.keyframes = keys_available ? std::vector<int>{0, 25, 50, 75, 100, 150} : std::vector<int>{},
											.frame_count = keys_available ? 200 : 0,
											.source_generation = 1};
		});
		int x = 10;
		for (auto name : {"open", "reset", "undo", "redo", "noKeys", "finish", "blockedOpen"}) {
			auto *button = new GuiButton(theme::ThemeName::Button);
			button->SetText(Wide(name));
			button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(x, 810), Size(110, 32)));
			x += 120;
			owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
			commands[name] = button;
		}
		commands["open"]->Clicked.AttachLambda([this](auto *, auto&) {
			Require(editor->QueryCommand("tool/time/postprocess").enabled, "Production timing command is disabled");
			editor->ExecuteCommand("tool/time/postprocess");
			Require(reported_error.empty(), reported_error.c_str());
			auto *d = editor->GetTimingProcessorDialog();
			Require(d && d->IsOpen(), "Production timing command failed");
			++generations;
			CaptureKey(*d->GetWindow());
			auto *input = static_cast<GuiSinglelineTextBox *>(d->GetControl("leadIn"));
			input->GetFocusableComposition()->GetEventReceiver()->keyUp.AttachLambda([this](auto *, GuiKeyEventArgs& args) {
				if (!args.ctrl && !args.alt && !args.shift && !args.osSuper && (args.code == VKEY::KEY_UP || args.code == VKEY::KEY_DOWN))
					++numeric_keyups;
			});
		});
		commands["reset"]->Clicked.AttachLambda([this](auto *, auto&) { reported_error.clear(); Seed(); editor->DiscardDraft(); });
		commands["blockedOpen"]->Clicked.AttachLambda([this](auto *, auto&) {
			Require(!editor->QueryCommand("tool/time/postprocess").enabled, "Invalid timing did not disable the production command");
			editor->ExecuteCommand("tool/time/postprocess");
			Require(reported_error.empty(), reported_error.c_str());
			auto *dialog = editor->GetTimingProcessorDialog();
			Require(!dialog || !dialog->IsOpen(), "Invalid timing opened the processor");
			++blocked_open_checks;
		});
		commands["undo"]->Clicked.AttachLambda([this](auto *, auto&) { editor->Undo(); });
		commands["redo"]->Clicked.AttachLambda([this](auto *, auto&) { editor->Redo(); });
		commands["noKeys"]->Clicked.AttachLambda([this](auto *, auto&) { keys_available = false; });
		commands["finish"]->Clicked.AttachLambda([this](auto *, auto&) { document.SaveAs("final.ass"); owner.Close(); });
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) { running=false; editor.reset(); owner_activation.Deactivate(); loader.CancelAndWait(); queue.Flush(); });
		GetCurrentController()->CallbackService()->InstallListener(this);
		auto cleanup = agi::make_scope_exit([this] { running=false; GetCurrentController()->CallbackService()->UninstallListener(this); });
		running = true;
		GetApplication()->Run(&owner);
		queue.Flush();
		Require(error.empty(), error.c_str());
		Require(reported_error.empty(), reported_error.c_str());
		runtime.Shutdown();
		std::ofstream("fixture-result.txt") << "STATUS passed\nnormal_exit=true\n";
	}
};
}
void GuiMain() {
	try {
		RequireIsolatedKeyDesktop();
		auto *plugin = AutomationFixturePlugin::instance;
		Require(plugin && GetCurrentController()->AutomationService() == &plugin->automation, "Owned timing automation identity mismatch");
		std::ifstream settings("transport.txt");
		std::string mode;
		int port = 0;
		settings >> mode >> port;
		Require(mode == "http", "Timing production boundary requires HTTP");
		windows::StartWindowsHttpAutomationService(L"Automation/AegisubColourFixture", port);
		auto stop = agi::make_scope_exit([] { windows::StopWindowsHttpAutomationService(); });
		Fixture fixture;
		fixture.Run();
	}
	catch (...) {
		std::ofstream("fixture-result.txt", std::ios::app) << "STATUS failed\n"
														   << ErrorText(std::current_exception()) << '\n';
	}
}
