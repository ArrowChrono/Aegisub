#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/log_viewer_dialog.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/ui_services.h"
#include <libaegisub/log.h>
#include <atomic>
#include <thread>

namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using namespace aegisub::gacui;
using namespace aegisub::gacui::smoke;
std::string Narrow(WString const& value) {
	auto text = wtou8(value);
	return {reinterpret_cast<char const *>(text.Buffer()), static_cast<std::size_t>(text.Length())};
}
std::string Json(std::string const& value) {
	std::ostringstream out;
	out << '"';
	for (unsigned char ch : value) {
		if (ch == '"' || ch == '\\')
			out << '\\' << ch;
		else if (ch < 32)
			out << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<int>(ch) << std::dec;
		else
			out << ch;
	}
	out << '"';
	return out.str();
}
class Fixture final : public INativeControllerListener {
	std::string error, last;
	MainQueue queue{[this](auto const& e) { error = FailureText(e); }};
	AppRuntime runtime;
	agi::ui::UiActivationScope activation;
	SubtitleDocument document;
	SubtitleLoader loader;
	GuiWindow owner{theme::ThemeName::Window};
	std::unique_ptr<EditorWindow> editor;
	std::unique_ptr<agi::log::JsonEmitter> history_fixture;
	std::map<std::string, GuiButton *> buttons;
	std::vector<std::thread> producers;
	std::atomic<int> completed = 0;
	std::atomic<bool> stop = false;
	int sequence = 0, opens = 0, captures = 0;
	bool running = false, emitted = false, history_injected = false;
	std::chrono::steady_clock::time_point started;
	void Emit() {
		Require(!emitted, "Deterministic batch must only be emitted once");
		emitted = true;
		for (int producer = 0; producer < 4; ++producer)
			producers.emplace_back([this, producer] {
				for (int i = 0; i < 90 && !stop; ++i) {
					agi::log::SinkMessage message{};
					message.section = "fixture/log-viewer";
					message.func = "DeterministicBatch";
#ifdef LOG_WITH_FILE
					message.file = "fixture.cpp";
#endif
					message.line = producer * 90 + i;
					message.time = 1700000000000000000LL + message.line;
					message.severity = static_cast<agi::log::Severity>(i % 5);
					message.message = "owned-batch producer=" + std::to_string(producer) + " index=" + std::to_string(i);
					if (i % 9 == 0)
						message.message += "\ncontinuation owned-batch Unicode \xE6\x97\xA5\xE5\xBF\x97";
					agi::log::log->Log(message);
					std::this_thread::sleep_for(std::chrono::milliseconds(10));
				}
				++completed;
			});
	}
	void HistoryFixture() {
		auto *viewer = editor->GetLogViewerDialog();
		Require(completed == 4 && viewer && !viewer->IsOpen() && !history_injected, "History fixture requires a closed, quiescent viewer and exactly one injection");
		history_fixture = std::make_unique<agi::log::JsonEmitter>(agi::fs::path("history-fixture"));
		agi::log::SinkMessage message{};
		message.section = "fixture/history";
		message.func = "HistoryFixture";
#ifdef LOG_WITH_FILE
		message.file = "fixture.cpp";
#endif
		message.line = 7;
		message.time = 1700000001000000007LL;
		message.severity = agi::log::Info;
		message.message = "history-oracle valid file";
		history_fixture->log(message);
		auto path = agi::log::GetSessionLogFile();
		Require(!path.empty(), "History fixture session path is absent");
		std::ofstream records(path, std::ios::app | std::ios::binary);
		records << R"({"sec":1700000001,"usec":8,"severity":2,"section":"fixture/history","file":17,"func":"HistoryFixture","line":8,"message":"history-oracle ignored numeric file"})" << '\n';
		records << R"({"sec":1700000001,"usec":9,"severity":2,"section":"fixture/history","file":"fixture.cpp","func":"HistoryFixture","line":9,"message":17})" << '\n';
		records.close();
		Require(static_cast<bool>(records), "Could not persist history fixture records");
		history_injected = true;
		Require(editor->ExecuteCommand("app/log"), "Production history reopen command was not handled");
		++opens;
		CaptureKeys(*editor->GetLogViewerDialog()->GetWindow());
	}
	void Join() {
		stop = true;
		for (auto& thread : producers)
			if (thread.joinable())
				thread.join();
	}
	void Observe() {
		auto *dialog = editor->GetLogViewerDialog();
		bool open = dialog && dialog->IsOpen();
		std::ostringstream out;
		out << R"({"open":)" << (open ? "true" : "false") << R"(,"opens":)" << opens << R"(,"completed":)" << completed.load() << R"(,"captures":)" << captures << R"(,"history_injected":)" << (history_injected ? "true" : "false");
		out << R"(,"document_loaded":)" << (document.HasDocument() ? "true" : "false") << R"(,"command_enabled":)" << (editor->QueryCommand("app/log").enabled ? "true" : "false");
		out << R"(,"level":)" << (dialog ? dialog->GetLevels()->GetSelectedItemIndex() : -1) << R"(,"mode":)" << (dialog ? dialog->GetModes()->GetSelectedItemIndex() : -1);
		out << R"(,"level_combo_index":)" << (dialog ? dialog->GetLevelCombo()->GetSelectedIndex() : -1) << R"(,"mode_combo_index":)" << (dialog ? dialog->GetModeCombo()->GetSelectedIndex() : -1);
		out << R"(,"level_text":)" << Json(dialog ? Narrow(dialog->GetLevelCombo()->GetText()) : "") << R"(,"mode_text":)" << Json(dialog ? Narrow(dialog->GetModeCombo()->GetText()) : "");
		out << R"(,"render_failed":)" << (dialog && dialog->HasRenderingFailure() ? "true" : "false") << R"(,"visible_entries":)" << (dialog ? dialog->VisibleEntries() : 0) << R"(,"matches":)" << (dialog ? dialog->MatchCount() : 0);
		out << R"(,"status":)" << Json(dialog ? Narrow(dialog->StatusText()) : "") << R"(,"total_entries":)" << (dialog ? dialog->Entries().size() : 0);
		out << R"(,"batch":[)";
		bool first = true;
		if (dialog)
			for (auto const& entry : dialog->Entries())
				if (entry.key.find("fixture/log-viewer") != std::string::npos) {
					if (!first)
						out << ',';
					first = false;
					out << R"({"severity":)" << entry.severity << R"(,"time":)" << entry.time << R"(,"text":)" << Json(Narrow(entry.text)) << '}';
				}
		out << R"(],"lines":[)";
		first = true;
		if (dialog)
			for (auto const& line : dialog->VisibleLines()) {
				if (!first)
					out << ',';
				first = false;
				out << Json(Narrow(line));
			}
		out << R"(],"targets":{)";
		first = true;
		bool geometry = true;
		auto target = [&](std::string const& name, GuiWindow& host, GuiControl *control) {
			auto b = control->GetBoundsComposition()->GetGlobalBounds();
			geometry = geometry && b.Width() > 0 && b.Height() > 0;
			if (!first)
				out << ',';
			first = false;
			out << Json(name) << R"(:{"window_title":)" << Json(Narrow(host.GetText())) << R"(,"bounds":{"x1":)" << b.x1 << R"(,"y1":)" << b.y1 << R"(,"x2":)" << b.x2 << R"(,"y2":)" << b.y2 << R"(},"center":[)" << (b.x1 + b.x2) / 2 << ',' << (b.y1 + b.y2) / 2 << "]}";
		};
		for (auto const& [name, button] : buttons)
			target(name, owner, button);
		if (open) {
			target("search", *dialog->GetWindow(), dialog->GetSearch());
			target("level", *dialog->GetWindow(), dialog->GetLevelCombo());
			target("mode", *dialog->GetWindow(), dialog->GetModeCombo());
			target("rows", *dialog->GetWindow(), dialog->GetRows());
		}
		out << R"(},"geometry_ready":)" << (geometry ? "true" : "false") << '}';
		if (out.str() != last) {
			last = out.str();
			PublishObservation(sequence++, last);
		}
	}
	void CaptureKeys(GuiWindow& host) {
		host.GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([this, &host](auto *, GuiKeyEventArgs& args) {
			if (args.code != VKEY::KEY_F12)
				return;
			args.handled = true;
			CaptureWindow(host, "capture-" + std::to_string(captures++) + ".png");
		});
	}

	public:
	~Fixture() override { Join(); }
	void GlobalTimer() override {
		if (!running)
			return;
		try {
			Require(std::chrono::steady_clock::now() - started < std::chrono::seconds(70), "Log fixture exceeded its total deadline");
			Require(error.empty(), error.c_str());
			Observe();
		}
		catch (...) {
			error = FailureText(std::current_exception());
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
		Require(runtime.Initialize(std::move(options), failure), failure.c_str());
		owner.SetText(L"Automation log viewer owner");
		owner.SetClientSize(Size(1100, 850));
		editor = std::make_unique<EditorWindow>(owner, document, loader, nullptr, CreateInteractionSink(owner, activation.GetLifetime()), [this](auto const& e) { error = FailureText(e); });
		int x = 10;
		for (auto name : {"open", "emit", "history", "finish"}) {
			auto *button = new GuiButton(theme::ThemeName::Button);
			button->SetText(Wide(name));
			button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(x, 810), Size(100, 32)));
			x += 110;
			owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
			buttons[name] = button;
		}
		buttons.at("open")->Clicked.AttachLambda([this](auto *, auto&) {
			Require(editor->QueryCommand("app/log").enabled, "Global log command must be enabled without subtitles");
			bool fresh = !editor->GetLogViewerDialog() || !editor->GetLogViewerDialog()->IsOpen();
			Require(editor->ExecuteCommand("app/log"), "Production app/log command was not handled");
			++opens;
			if (fresh)
				CaptureKeys(*editor->GetLogViewerDialog()->GetWindow());
		});
		buttons.at("emit")->Clicked.AttachLambda([this](auto *, auto&) { Emit(); });
		buttons.at("history")->Clicked.AttachLambda([this](auto *, auto&) { HistoryFixture(); });
		buttons.at("finish")->Clicked.AttachLambda([this](auto *, auto&) { owner.Close(); });
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) { running = false; Join(); editor.reset(); loader.CancelAndWait(); queue.Flush(); });
		GetCurrentController()->CallbackService()->InstallListener(this);
		auto cleanup = agi::make_scope_exit([this] { running = false; GetCurrentController()->CallbackService()->UninstallListener(this); });
		started = std::chrono::steady_clock::now();
		running = true;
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
		Require(AutomationFixturePlugin::instance, "Owned automation plugin missing");
		std::ifstream transport("transport.txt");
		std::string mode;
		int port = 0;
		transport >> mode >> port;
		Require(mode == "http", "Log scenario requires real HTTP transport");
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
