#pragma once
#include <functional>
#include <span>
namespace aegisub::align_video {
struct Observation {
	double ms, level, weight = 1;
};
struct Ramp {
	int visible = -1, zero = -1, full = -1;
	double confidence = 0;
};
// Ordered outside to inside, with time increasing in that direction.
Ramp FitRamp(std::span<Observation const> samples, int plateau, std::function<bool()> const& cancelled = {});
}
