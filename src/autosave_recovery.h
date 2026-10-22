#pragma once

#include <libaegisub/fs_fwd.h>

#include <cstdint>
#include <ctime>
#include <span>
#include <string>
#include <vector>

namespace aegisub::autosave_recovery {

enum class Kind : std::uint8_t { Autosave,
								 OriginalBackup,
								 Recovered };

struct Directory {
	agi::fs::path path;
	Kind kind;
	std::string suffix;
};

struct Version {
	agi::fs::path path;
	std::time_t time;
	Kind kind;
};

struct File {
	std::string name;
	std::vector<Version> versions;
};

std::vector<File> Discover(std::span<Directory const> sources);

}
