#pragma once
#include "../ass/structured_edit.h"
#include "blur_measurement.h"

class AssFile;
class AssDialogue;
namespace aegisub::video_analysis {
struct Output {
	std::string text, fill;
	std::optional<int> new_layer;
	std::optional<std::pair<int, int>> timing;
	void Install(AssFile& file, AssDialogue& first, AssDialogue *second) const;
	void Commit(AssFile& file, AssDialogue& first, AssDialogue *second, std::string const& description) const;
};
enum class Coverage : std::uint8_t { Measured,
									 Interpolated,
									 Missing };
struct Settings {
	double base = 0, scale = 1, strength = 1;
	int smoothing_ms = 0;
};
struct Curve {
	int origin = 0;
	bool changed = false;
	double initial = 0;
	std::vector<ass::BlurWindow> windows;
	std::vector<Coverage> coverage;
	std::vector<double> values;
};
double BlurScale(std::string_view backend, int layout_height, int storage_height);
Curve BuildCurve(std::span<Sample const> samples, int start, int end, Settings settings);
struct BlurReadbackError : std::invalid_argument {
	ass::Target target;
	int frame;
	double expected;
	std::optional<double> actual;
	BlurReadbackError(ass::Target model, int index, double value, std::optional<double> measured);
};
// Align supplies its base to reject unchanged clips. Auto Blur decides whether
// either layer changed before previewing the pair.
ass::Snapshot PreviewCurve(ass::Snapshot const& source, Curve const& curve, std::span<Sample const> samples,
						   int start, int end, bool replace_animation, std::optional<double> reject_base = {});
struct LayerPlan {
	std::optional<int> fill;
	std::vector<std::pair<int, int>> overlapping_rows;
};
LayerPlan PlanLayers(AssFile const& file, AssDialogue const& source, bool positioned, std::optional<std::pair<int, int>> timing = {});
std::pair<ass::Snapshot, ass::Snapshot> Split(ass::Snapshot const& source);
}
