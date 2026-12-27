#pragma once

#include "../ass/measure.h"
#include <optional>
#include <string>
#include <vector>

class AssFile;
class AssDialogue;

namespace aegisub::path_layout {
// PlayRes units of a single, independent horizontal event. Advance includes
// horizontal scale and trailing spacing. Baseline is an absolute Y coordinate.
using Metrics = measure::LayoutMetrics;

struct MeasuredRun {
	std::vector<std::string> texts;
	std::vector<Metrics> metrics;
	double advance = 0;
	std::string error;
};

MeasuredRun MeasureRun(AssFile const& file, AssDialogue const& line, std::vector<std::string> const& texts);
// Target excludes the start offset and all inter-unit gaps.
MeasuredRun FitWidth(AssFile const& file, AssDialogue const& line, MeasuredRun const& original, double target);
std::optional<Metrics> Measure(AssFile const& file, AssDialogue const& line);
}
