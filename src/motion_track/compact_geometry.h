#pragma once

#include "../perspective_ass_bounds.h"

#include <array>
#include <functional>
#include <optional>
#include <span>
#include <vector>

class AssDialogue;
class AssFile;

namespace aegisub::motion_track {

struct ApplyPlanInput;

using PoseValues = std::array<double, 7>;
using PoseError = std::function<double(size_t, PoseValues const&)>;

struct PoseSample {
	int time = 0;
	PoseValues values{}, written{};
};

struct PosePiece {
	size_t i0 = 0, i1 = 0;
	double acceleration = 1.0;
};

// Fit non-overlapping ASS transforms between serialized knots. The caller
// supplies either per-channel limits or a projected error in units of the budget.
[[nodiscard]] std::vector<PosePiece> FitPosePieces(std::span<PoseSample const> points,
	std::span<double const> tolerances, PoseError const& projected_error = {});

/// Prepares immutable bounds for optional geometry-aware Compact fitting.
/// max_scale_x bounds both raw reference and serialized candidate X scales
/// over the processed trajectory. Candidates must not exceed it. Dynamic layout
/// returns nullopt so the caller can retain its scalar fitting path.
/// Text requires a font measurement provider; drawings have intrinsic bounds.
[[nodiscard]] std::optional<perspective::ForwardInput> PrepareCompactGeometry(
	AssFile const& file, AssDialogue const& line, ApplyPlanInput const& input,
	double max_scale_x, std::optional<perspective::AssBoundsResult>& measured_bounds);

} // namespace aegisub::motion_track
