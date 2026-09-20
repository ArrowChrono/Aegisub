#pragma once

#include <functional>
#include <string>

#include <libaegisub/fs_fwd.h>

struct RuntimeProcessHost {
	std::function<void()> prime_process_logging;
	std::function<void(agi::fs::path const&)> initialize_crash_writer;
	std::function<void()> cleanup_crash_writer;
	std::function<std::string()> platform_description;
};
