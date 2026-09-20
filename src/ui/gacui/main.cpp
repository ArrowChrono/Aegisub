#include "runtime_host.h"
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
	using vl::presentation::Margin;
	using vl::presentation::Point;
	using vl::presentation::Rect;
	using vl::presentation::Size;
	using vl::presentation::compositions::GuiEventArgs;
	using vl::presentation::compositions::GuiGraphicsComposition;
	using vl::presentation::controls::GuiButton;
	using vl::presentation::controls::GuiLabel;
	using vl::presentation::controls::GuiWindow;
	using vl::presentation::theme::ThemeName;

	auto window = std::make_unique<GuiWindow>(ThemeName::Window);
	window->SetText(L"AegisubGac | Core " + vl::atow(GetAegisubShortVersionString()));
	window->SetClientSize(Size(960, 640));
	window->GetBoundsComposition()->SetPreferredMinSize(Size(480, 320));
	window->SetSizeBox(true);
	window->MoveToScreenCenter();

	agi::ui::UiActivationScope activation;
	auto notifications = aegisub::gacui::CreateNotificationSink(*window, activation.GetLifetime());
	auto interactions = aegisub::gacui::CreateInteractionSink(*window, activation.GetLifetime());
	auto report_error = [&](std::exception_ptr const& error) {
		notifications->ShowError("AegisubGac", DescribeException(error));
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
	bool succeeded = false;
	auto cleanup = agi::make_scope_exit([&] {
		activation.Deactivate();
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
		auto label = new GuiLabel(ThemeName::Label);
		label->SetText(L"Runtime ready. This probe uses a temporary profile and does not edit subtitles.");
		label->GetBoundsComposition()->SetAlignmentToParent(Margin(20, 20, 20, -1));
		window->AddChild(label);

		auto files = aegisub::gacui::CreateFileDialogService(*window, activation.GetLifetime());
		auto open = new GuiButton(ThemeName::Button);
		open->SetText(L"Choose subtitle file...");
		open->GetBoundsComposition()->SetExpectedBounds(Rect(Point(20, 65), Size(200, 36)));
		open->Clicked.AttachLambda([files, label, report_error](GuiGraphicsComposition *, GuiEventArgs&) {
			try {
				agi::OpenFileDialogRequest request;
				request.title = "Choose a subtitle file (read-only probe)";
				request.wildcard = "ASS subtitles (*.ass)|*.ass|All files (*.*)|*.*";
				auto path = files->RequestOpenFile(request);
				if (!path.empty())
					label->SetText(vl::WString(path.c_str()));
			}
			catch (...) {
				report_error(std::current_exception());
			}
		});
		window->AddChild(open);

		vl::presentation::controls::GetApplication()->Run(window.get());
		succeeded = true;
	}
	catch (...) {
		report_error(std::current_exception());
	}
}
