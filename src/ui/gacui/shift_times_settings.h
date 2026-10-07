#pragma once

#include <libaegisub/vfr.h>
#include <string>
#include <string_view>
#include <optional>
#include <utility>
#include <vector>

namespace aegisub::gacui {
std::optional<int> ParseShiftFrames(std::string_view text);
struct ShiftTimesSettings {
	bool by_time = true;
	bool backward = false;
	int time = 0;
	std::string frames = "0";
	int mode = 1;
	int fields = 0;
};
struct ShiftTimesResult {
	bool committed = false;
	std::vector<std::pair<int, int>> selected_blocks;
};
}
