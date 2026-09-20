#pragma once

#include <functional>

struct RuntimeOptionalFacilityHost {
	std::function<void()> install_png_image_handler;
	std::function<void()> register_subtitle_format_extensions;
	// Cleanup also runs after partial initialization and must be safe in that state.
	std::function<void()> initialize_commands;
	std::function<void()> cleanup_commands;
	std::function<void()> register_automation_script_factory;
	std::function<void()> create_global_script_manager;
	std::function<void()> cleanup_global_script_manager;
	std::function<void()> register_export_filters;
	std::function<void()> clear_export_filters;
	std::function<void()> shutdown_application_services;
};
