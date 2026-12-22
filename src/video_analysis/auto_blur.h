#pragma once
#include "../ass/structured_edit.h"
#include <array>

class AssFile;
class AssDialogue;
namespace aegisub::video_analysis {
struct Output {
	std::string text, fill;
	std::optional<int> new_layer;
	void Install(AssFile& file, AssDialogue& first, AssDialogue *second) const;
	void Commit(AssFile& file, AssDialogue& first, AssDialogue *second, std::string const& description) const;
};
using Patch = std::array<float, 64 * 64>;
enum class Failure : std::uint8_t { None,
									Weak,
									Mismatch,
									Outside };
struct Fit {
	double width;
	Failure failure = Failure::None;
	double dx = 0, dy = 0;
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
enum class Coverage : std::uint8_t { Measured,
									 Interpolated,
									 Missing };
struct Settings {
	double base = 0, scale = 1, strength = 1;
	int smoothing_ms = 0;
};
struct Curve {
	bool changed = false;
	double initial = 0;
	std::vector<ass::BlurWindow> windows;
	std::vector<Coverage> coverage;
	std::vector<double> values;
};
Curve BuildCurve(std::span<Sample const> samples, int start, int end, Settings settings);
struct LayerPlan {
	std::optional<int> fill;
	std::vector<std::pair<int, int>> overlapping_rows;
};
LayerPlan PlanLayers(AssFile const& file, AssDialogue const& source, bool positioned);
std::pair<ass::Snapshot, ass::Snapshot> Split(ass::Snapshot const& source);
}
