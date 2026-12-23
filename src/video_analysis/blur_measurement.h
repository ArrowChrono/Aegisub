#pragma once
#include <array>
#include <cstdint>
#include <vector>

namespace aegisub::video_analysis {
using Patch = std::array<float, 64 * 64>;
enum class Failure : std::uint8_t { None,
									Weak,
									Mismatch,
									Outside };
struct Fit {
	double width;
	Failure failure = Failure::None;
	double dx = 0, dy = 0;
	double gain = 1;
};
class Reference {
	std::vector<Patch> templates;

	public:
	explicit Reference(Patch const& patch);
	[[nodiscard]] Fit Measure(Patch const& patch) const;
};
struct Sample {
	int frame, ms;
	Fit fit;
};
}
