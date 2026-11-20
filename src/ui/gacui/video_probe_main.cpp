#include "runtime_host.h"
#include "ui_services.h"
#include "video_window.h"

#ifdef AEGISUB_GACUI_VIDEO_PROBE_AUTOMATION
#include "composited_video_surface.h"

#include <array>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#endif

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

#ifdef AEGISUB_GACUI_VIDEO_PROBE_AUTOMATION
void TraceFrames(aegisub::gacui::VideoWindow& video, std::ofstream& trace, agi::ui::WeakLifetime lifetime) {
	using namespace aegisub::gacui;
	trace.exceptions(std::ios::failbit | std::ios::badbit);
	trace << "stage\tgeneration\trequested\tdisplayed\tdrawn\tupload_revision\tdrawn_revision"
			 "\tprovider_version\tcontent_version\trequest_version\tvisible\tfailed\tbounds_width\tbounds_height"
			 "\tsurface_width\tsurface_height\tviewport_width\tviewport_height\tr\tg\tb\n" << std::flush;
	auto record = [&video, &trace](char const *stage, CompositedVideoSurfaceSnapshot const& surface, std::array<int, 3> rgb) {
		auto const& state = video.Snapshot();
		auto const bounds = video.GetDisplayComposition()->GetCachedBounds().GetSize();
		auto const version = surface.drawn_frame_version.value_or(VideoRenderDeliveryVersion{});
		trace << stage << '\t' << state.source_generation << '\t' << state.requested_frame << '\t'
			  << state.displayed_frame << '\t' << surface.drawn_frame_number << '\t' << surface.upload_revision << '\t'
			  << surface.drawn_revision << '\t' << version.provider << '\t' << version.content << '\t' << version.request << '\t'
			  << surface.visible << '\t' << surface.failed << '\t' << bounds.x << '\t' << bounds.y << '\t'
			  << surface.width << '\t' << surface.height << '\t' << surface.viewport.width << '\t' << surface.viewport.height
			  << '\t' << rgb[0] << '\t' << rgb[1] << '\t' << rgb[2] << '\n' << std::flush;
	};
	video.SetStateChangedCallback([&video, record] { record("state", video.DebugSurfaceSnapshot(), {-1, -1, -1}); });
	video.SetSurfaceDeliveryObserver([&video, lifetime, record, queued = std::optional<std::uint64_t>{}](auto const& event) mutable {
		if (event.stage == CompositedVideoDeliveryStage::Uploaded) {
			record("upload", video.DebugSurfaceSnapshot(), {-1, -1, -1});
			return;
		}
		if (event.stage != CompositedVideoDeliveryStage::Drawn || event.frame_number < 0 || !event.version || queued == event.drawn_revision)
			return;
		queued = event.drawn_revision;
		// Sample after the render callback has released the parent’s render transaction.
		agi::ui::MainAsyncIfAlive(lifetime, [&video, record, event] {
			auto const surface = video.DebugSurfaceSnapshot();
			if (!video.IsCurrentFrameDrawn() || surface.drawn_revision != event.drawn_revision ||
				surface.drawn_frame_version != event.version || video.Snapshot().accepted_frame_version != event.version)
				return;
			auto const x = surface.viewport.x + surface.viewport.width / 2;
			auto const y = surface.height - 1 - surface.viewport.y - surface.viewport.height / 2;
			if (surface.viewport.width <= 0 || surface.viewport.height <= 0 || x < 0 || y < 0 || x >= surface.width || y >= surface.height)
				throw std::runtime_error("Drawn preview frame has no readback point inside the actual video viewport");
			auto const pixels = video.CaptureRgba();
			auto const at = (static_cast<std::size_t>(y) * surface.width + x) * 4;
			record("drawn", surface, {pixels.at(at), pixels.at(at + 1), pixels.at(at + 2)});
		});
	});
}
#endif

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
#ifdef AEGISUB_GACUI_VIDEO_PROBE_AUTOMATION
	std::ofstream frame_trace;
#endif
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
#ifdef AEGISUB_GACUI_VIDEO_PROBE_AUTOMATION
		if (std::getenv("AEGISUB_GACUI_VIDEO_PROBE_TRACE")) {
			frame_trace.open("video-preview-frames.tsv");
			TraceFrames(*video, frame_trace, activation.GetLifetime());
		}
#endif
		GetApplication()->Run(window.get());
		succeeded = true;
	}
	catch (...) {
		notifications->ShowError("AegisubGac Video Preview", DescribeException(std::current_exception()));
	}
}
