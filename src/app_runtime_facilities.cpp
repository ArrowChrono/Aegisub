#include "app_runtime_facilities.h"

#include "app_runtime.h"

#include "automation/automation_debug_service.h"
#include "options.h"
#include "subtitles_provider_libass.h"

#include <libaegisub/exception.h>
#include <cstdio>
#include <exception>

void InitializeRuntimeOptionalFacilities(AppRuntimeInitOptions const& options) {
	if (options.register_automation_script_factory) {
		if (!options.optional_facility_host.register_automation_script_factory)
			throw agi::InternalError("AppRuntime requested an automation script factory without a host hook.");
		options.optional_facility_host.register_automation_script_factory();
	}

	if (options.warm_subtitles_provider_font_cache)
		libass::CacheFonts();

	if (options.create_global_script_manager) {
		if (!options.optional_facility_host.create_global_script_manager || !options.optional_facility_host.cleanup_global_script_manager)
			throw agi::InternalError("AppRuntime requested global scripts without initialization and cleanup host hooks.");
		options.optional_facility_host.create_global_script_manager();
	}

	if (options.shell_mode == RuntimeShellMode::Gui && !config::automation_debug_service)
		config::automation_debug_service = new Automation4::AutomationDebugService();

	if (options.register_export_filters) {
		if (!options.optional_facility_host.register_export_filters || !options.optional_facility_host.clear_export_filters)
			throw agi::InternalError("AppRuntime requested export filters without registration and cleanup host hooks.");
		options.optional_facility_host.register_export_filters();
	}

	if (options.optional_facility_host.register_subtitle_format_extensions)
		options.optional_facility_host.register_subtitle_format_extensions();

	if (options.install_png_handler) {
		if (!options.optional_facility_host.install_png_image_handler)
			throw agi::InternalError("AppRuntime requested PNG handler installation without a host hook.");
		options.optional_facility_host.install_png_image_handler();
	}
}

void RunRuntimeHostCleanup(std::function<void()> const& cleanup, char const *facility) noexcept {
	try {
		if (cleanup)
			cleanup();
	}
	catch (std::exception const& error) {
		std::fprintf(stderr, "AppRuntime cleanup failed (%s): %s\n", facility, error.what());
	}
	catch (...) {
		std::fprintf(stderr, "AppRuntime cleanup failed (%s): unknown exception\n", facility);
	}
}

void CleanupRuntimeOptionalFacilities(AppRuntimeInitOptions const& options) {
	if (options.create_global_script_manager)
		RunRuntimeHostCleanup(options.optional_facility_host.cleanup_global_script_manager, "global scripts");

	if (config::automation_debug_service) {
		delete config::automation_debug_service;
		config::automation_debug_service = nullptr;
	}
	if (options.register_export_filters)
		RunRuntimeHostCleanup(options.optional_facility_host.clear_export_filters, "export filters");
}

void ShutdownRuntimeApplicationServices(AppRuntimeInitOptions const& options) {
	RunRuntimeHostCleanup(options.optional_facility_host.shutdown_application_services, "application services");
}
