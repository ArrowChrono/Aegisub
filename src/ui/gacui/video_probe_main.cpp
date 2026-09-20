#include "runtime_host.h"
#include "ui_services.h"
#include "video_window.h"

#include "app_runtime.h"
#include "automation_runtime_profile.h"
#include "ui_dispatch.h"

#include <libaegisub/exception.h>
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
	catch (...) {
		return "Unhandled video preview error";
	}
}

}

void GuiMain() {
	using namespace vl::presentation;
	using namespace vl::presentation::controls;
	auto window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
	window->SetText(L"AegisubGac Video Preview");
	window->SetClientSize(Size(960, 640));
	window->GetBoundsComposition()->SetPreferredMinSize(Size(800, 400));
	window->SetSizeBox(true);
	window->MoveToScreenCenter();

	agi::ui::UiActivationScope activation;
	auto notifications = aegisub::gacui::CreateNotificationSink(*window, activation.GetLifetime());
	auto interactions = aegisub::gacui::CreateInteractionSink(*window, activation.GetLifetime());
	auto report_error = [notifications, lifetime = activation.GetLifetime()](std::exception_ptr const& error) {
		// A surface error can originate within the parent's drawing transaction.
		// Defer modal UI until it unwinds, and suppress it after window shutdown.
		auto message = DescribeException(error);
		GetApplication()->DelayExecuteInMainThread([notifications, lifetime, message] {
			if (!lifetime.expired())
				notifications->ShowError("AegisubGac Video Preview", message);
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
	std::unique_ptr<aegisub::gacui::VideoWindow> video;
	bool succeeded = false;
	auto cleanup = agi::make_scope_exit([&] {
		activation.Deactivate();
		// Cancel open/choice/seek producers before draining callbacks or stopping
		// dispatch. VideoWindow also releases graphics before GuiWindow dies.
		video.reset();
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
		video = std::make_unique<aegisub::gacui::VideoWindow>(*window, files, report_error);
		GetApplication()->Run(window.get());
		succeeded = true;
	}
	catch (...) {
		notifications->ShowError("AegisubGac Video Preview", DescribeException(std::current_exception()));
	}
}
