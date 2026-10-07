#pragma once
#include <libaegisub/vfr.h>
#include <array>
#include <cstdint>
#include <string>
#include <vector>
namespace aegisub::gacui {
struct TimingProcessorSettings {
	std::array<int, 8> milliseconds{};
	bool lead_in = false, lead_out = false, adjacent = false, keyframes = false, only_selection = false;
	int bias = 50;
	std::vector<std::string> styles;
};
struct TimingProcessorReference {
	agi::vfr::Framerate timecodes;
	std::vector<int> keyframes;
	int frame_count = 0;
	std::uint64_t source_generation = 0;
	bool KeysAvailable() const { return !keyframes.empty() && timecodes.IsLoaded(); }
};
}
