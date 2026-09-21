#include "workspace_window.h"
#include "runtime_host.h"
#include "subtitle_document.h"
#include "subtitle_loader.h"
#include "ui_services.h"

#include "app_runtime.h"
#include "automation_runtime_profile.h"
#include "ui_dispatch.h"
#include "version.h"

#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>

#include <GacUI.h>

#include <exception>
#include <memory>
#include <string>

namespace {

std::string DescribeException(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& exception) {
		return exception.GetMessage();
	}
	catch (std::exception const& exception) {
		return exception.what();
	}
	catch (std::string const& message) {
		return message;
	}
	catch (...) {
		return "Unhandled application error";
	}
}

}

void GuiMain() {
	using vl::presentation::Size;
	using vl::presentation::controls::GuiWindow;
	using vl::presentation::theme::ThemeName;

	// The document outlives all native row compositions which reference it.
	aegisub::gacui::SubtitleDocument document;
	auto window = std::make_unique<GuiWindow>(ThemeName::Window);
	window->SetText(L"AegisubGac | Core " + vl::atow(GetAegisubShortVersionString()));
	window->SetClientSize(Size(1100, 1040));
	window->GetBoundsComposition()->SetPreferredMinSize(Size(820, 840));
	window->SetSizeBox(true);
	window->MoveToScreenCenter();

	agi::ui::UiActivationScope activation;
	auto notifications = aegisub::gacui::CreateNotificationSink(*window, activation.GetLifetime());
	auto interactions = aegisub::gacui::CreateInteractionSink(*window, activation.GetLifetime());
	auto report_error = [notifications, lifetime = activation.GetLifetime()](std::exception_ptr const& error) {
		auto message = DescribeException(error);
		// Media rendering may report from inside the parent drawing transaction.
		vl::presentation::controls::GetApplication()->DelayExecuteInMainThread([notifications, lifetime, message] {
			if (!lifetime.expired())
				notifications->ShowError("AegisubGac", message);
		},
																			   0);
	};
	aegisub::gacui::MainQueue main_queue(report_error);
	auto timer_host = aegisub::gacui::CreateUiTimerHost(report_error);
	std::string error;
	auto profile = AutomationRuntimeProfile::Create({}, error);
	if (!error.empty()) {
		notifications->ShowError("Could not create temporary profile", error);
		return;
	}

	AppRuntime runtime;
	aegisub::gacui::SubtitleLoader loader;
	std::unique_ptr<aegisub::gacui::WorkspaceWindow> workspace;
	bool succeeded = false;
	auto cleanup = agi::make_scope_exit([&] {
		activation.Deactivate();
		loader.CancelAndWait();
		workspace.reset();
		main_queue.Flush();
		runtime.Shutdown();
		main_queue.Close();
		profile.Complete(succeeded);
	});

	AppRuntimeInitOptions options;
	options.shell_mode = RuntimeShellMode::Gui;
	options.path_overrides = profile.PathOverrides();
	options.main_queue_hooks = main_queue.Hooks();
	options.ui_timer_host = timer_host;
	options.bootstrap_ui_host = {.notification_sink = notifications.get(), .interaction_sink = interactions.get(), .single_choice_sink = {}};
	// These wx editor capabilities are not yet exposed by the GacUI probe.
	options.initialize_commands = false;
	options.register_automation_script_factory = false;
	options.register_export_filters = false;
	options.warm_subtitles_provider_font_cache = false;
	options.install_png_handler = false;
	if (!runtime.Initialize(std::move(options), error)) {
		notifications->ShowError("Could not initialize runtime", error);
		return;
	}

	try {
		auto files = aegisub::gacui::CreateFileDialogService(*window, activation.GetLifetime());
		workspace = std::make_unique<aegisub::gacui::WorkspaceWindow>(*window, document, loader, files, interactions, report_error);
		vl::presentation::controls::GetApplication()->Run(window.get());
		succeeded = true;
	}
	catch (...) {
		notifications->ShowError("AegisubGac", DescribeException(std::current_exception()));
	}
}
