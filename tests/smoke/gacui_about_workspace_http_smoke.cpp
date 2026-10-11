#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ui/gacui/about_dialog.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/subtitle_document.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/ui_services.h"
#include "ui/gacui/workspace_media_commands.h"
#include "ui/gacui/workspace_window.h"
#include "version.h"
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>
#include <chrono>
namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using namespace aegisub::gacui;
using namespace aegisub::gacui::smoke;
std::string Narrow(WString const& text) {
	auto bytes = wtou8(text);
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
class Fixture final : public INativeControllerListener {
	std::string error;
	MainQueue queue{[this](auto const& e) { error = FailureText(e); }};
	AppRuntime runtime;
	agi::ui::UiActivationScope activation;
	SubtitleDocument document;
	SubtitleLoader loader;
	GuiWindow owner{theme::ThemeName::Window};
	std::unique_ptr<WorkspaceWindow> workspace;
	AboutDialog *observed_dialog = nullptr;
	int sequence = 0, generations = 0, captures = 0;
	bool running = false;
	bool teardown_requested = false;
	int rejected_owner_closes = 0;
	std::chrono::steady_clock::time_point started;
	void Target(std::ostream& out, char const *name, GuiWindow& window, GuiGraphicsComposition *composition) {
		auto b = composition->GetGlobalBounds();
		out << Json(name) << R"(:{"window_title":)" << Json(Narrow(window.GetText())) << R"(,"kind":"control","center":[)" << (b.x1 + b.x2) / 2 << ',' << (b.y1 + b.y2) / 2 << R"(],"bounds":{"x1":)" << b.x1 << R"(,"y1":)" << b.y1 << R"(,"x2":)" << b.x2 << R"(,"y2":)" << b.y2 << "}}";
	}
	void CaptureKey(GuiWindow& window, bool about_window = false) {
		window.GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([this, target = &window, about_window](auto *, GuiKeyEventArgs& args) {
			if (about_window && !args.ctrl && !args.alt && !args.shift && !args.osSuper && args.code == VKEY::KEY_F9) {
				args.handled = true;
				teardown_requested = true;
				return;
			}
			if (args.ctrl || args.alt || args.shift || args.osSuper || args.code != VKEY::KEY_F10)
				return;
			args.handled = true;
			try {
				CaptureWindow(*target, "about-workspace-" + std::to_string(++captures) + ".bmp");
			}
			catch (...) {
				error = FailureText(std::current_exception());
			}
		});
	}

	public:
	void GlobalTimer() override {
		if (!running)
			return;
		try {
			Require(std::chrono::steady_clock::now() - started < std::chrono::seconds(70), "About workspace fixture exceeded its deadline");
			Require(error.empty(), error.c_str());
			Require(!document.HasDocument(), "About workspace unexpectedly created a subtitle document");
			if (teardown_requested) {
				auto *dialog = workspace->MediaCommands().GetAboutDialog();
				Require(dialog && dialog->IsOpen() && !owner.GetNativeWindow()->IsEnabled(), "Workspace teardown did not begin with its active modal About");
				Require(rejected_owner_closes > 0, "Workspace teardown did not observe the rejected native owner close");
				workspace.reset();
				Require(owner.GetNativeWindow()->IsEnabled(), "Destroying the workspace did not restore its modal owner");
				Require(!document.HasDocument(), "Workspace teardown created a subtitle document");
				std::ofstream("workspace-teardown.json") << R"({"active_modal_before":true,"native_owner_close_rejected":true,"workspace_destroyed":true,"owner_enabled_after":true,"has_document":false})";
				running = false;
				owner.Close();
				return;
			}
			owner.ForceCalculateSizeImmediately();
			auto& commands = workspace->MediaCommands();
			auto *help = commands.GetHelpMenuButton();
			auto *about = commands.GetMenuItem("app/about");
			auto *dialog = commands.GetAboutDialog();
			bool active = dialog && dialog->IsOpen();
			if (!active)
				observed_dialog = nullptr;
			else if (observed_dialog != dialog) {
				observed_dialog = dialog;
				++generations;
				CaptureKey(*dialog->GetWindow(), true);
			}
			bool menu_open = help->GetSubMenu()->GetNativeWindow()->IsVisible();
			std::ostringstream out;
			out << R"({"open":)" << (active ? "true" : "false") << R"(,"geometry_ready":true,"has_document":)" << (document.HasDocument() ? "true" : "false") << R"(,"owner_enabled":)" << (owner.GetNativeWindow()->IsEnabled() ? "true" : "false") << R"(,"about_enabled":)" << (about->GetEnabled() ? "true" : "false") << R"(,"menu_open":)" << (menu_open ? "true" : "false") << R"(,"rejected_owner_closes":)" << rejected_owner_closes << R"(,"generations":)" << generations << R"(,"captureDone":)" << captures << R"(,"version":)" << Json(GetVersionNumber()) << R"(,"error":)" << Json(error) << R"(,"credits":)" << Json(dialog ? Narrow(dialog->GetCredits()->GetText()) : "") << R"(,"scroll_y":)" << (dialog ? dialog->GetCredits()->GetViewPosition().y : 0) << R"(,"targets":{)";
			Target(out, "help", owner, help->GetBoundsComposition());
			if (menu_open) {
				auto& popup = *help->GetSubMenu();
				popup.ForceCalculateSizeImmediately();
				out << ',';
				Target(out, "about", popup, about->GetBoundsComposition());
			}
			if (active) {
				auto& w = *dialog->GetWindow();
				w.ForceCalculateSizeImmediately();
				out << ',';
				Target(out, "credits", w, dialog->GetCredits()->GetBoundsComposition());
				out << ',';
				Target(out, "accept", w, dialog->GetAcceptButton()->GetBoundsComposition());
			}
			out << "}}";
			PublishObservation(++sequence, out.str());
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
		options.register_export_filters = false;
		options.warm_subtitles_provider_font_cache = false;
		options.install_png_handler = false;
		std::string failure;
		Require(runtime.Initialize(std::move(options), failure), failure.c_str());
		auto cleanup = agi::make_scope_exit([this] {
			running = false;
			activation.Deactivate();
			loader.CancelAndWait();
			workspace.reset();
			queue.Flush();
			runtime.Shutdown();
			queue.Close();
		});
		owner.SetText(L"Automation about workspace owner");
		owner.SetClientSize(Size(1280, 800));
		workspace = std::make_unique<WorkspaceWindow>(owner, document, loader, CreateFileDialogService(owner, activation.GetLifetime()), CreateInteractionSink(owner, activation.GetLifetime()), [this](auto const& e) { error = FailureText(e); });
		Require(!document.HasDocument(), "Constructing the workspace created a subtitle document");
		CaptureKey(owner);
		owner.WindowClosing.AttachLambda([this](auto *, GuiRequestEventArgs& args) {
			if (args.cancel)
				++rejected_owner_closes;
		});
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) {running=false; workspace.reset(); activation.Deactivate(); loader.CancelAndWait(); queue.Flush(); });
		GetCurrentController()->CallbackService()->InstallListener(this);
		auto listener = agi::make_scope_exit([this] {running=false; GetCurrentController()->CallbackService()->UninstallListener(this); });
		started = std::chrono::steady_clock::now();
		running = true;
		GetApplication()->Run(&owner);
		Require(error.empty(), error.c_str());
		Require(!document.HasDocument(), "About changed document presence");
		std::ofstream("fixture-result.txt") << "STATUS passed\nnormal_exit=true\nhas_document=false\n";
	}
};
}
void GuiMain() {
	try {
		RequireIsolatedKeyDesktop();
		auto *plugin = AutomationFixturePlugin::instance;
		Require(plugin && GetCurrentController()->AutomationService() == &plugin->automation && GetCurrentController()->ClipboardService() == &plugin->clipboard, "Owned About workspace automation identity mismatch");
		std::ifstream settings("transport.txt");
		std::string mode;
		int port = 0;
		settings >> mode >> port;
		Require(mode == "http", "About workspace fixture requires HTTP");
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
