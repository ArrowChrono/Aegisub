#ifndef AEGISUB_PROJECT_INPUT_PLAN_H
#define AEGISUB_PROJECT_INPUT_PLAN_H

#include <libaegisub/fs_fwd.h>

#include <optional>
#include <vector>

namespace aegisub::project_input {

struct Plan {
	std::vector<agi::fs::path> subtitles;
	std::optional<agi::fs::path> video;
	std::optional<agi::fs::path> audio;
	std::optional<agi::fs::path> timecodes;
	std::optional<agi::fs::path> keyframes;
};

Plan Build(std::vector<agi::fs::path> paths);
bool IsStandaloneMediaStartup(agi::fs::path const& path, bool explicit_media = false);

}

#endif
