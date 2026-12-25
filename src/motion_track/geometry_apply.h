#pragma once

#include "apply_plan.h"

#include <span>

namespace aegisub::ass { class EventCapture; }

namespace aegisub::motion_track {

struct ResolvedPoint {
	int frame = -1;
	TrackSample const *sample = nullptr; // borrowed from the input for this plan
	double x = 0.0; // script px, tracking center for full geometry and line anchor otherwise
	double y = 0.0;
	bool held = false;
	bool repair_key = false;
	// Similarity only: emitted \frz / \fscx / \fscy values for this frame
	// composed with the style base for tags, relative to the seed for full geometry.
	double rot_deg = 0.0;
	double scale_pct_x = 100.0;
	double scale_pct_y = 100.0;
	// Similarity only: local stretch the frame's transform applies along the
	// script x / y axes at the line anchor (|M * e_x| and |M * e_y|). Uniform
	// 1.0 for translation. Drives border/shadow/blur growth compensation.
	double growth_x = 1.0;
	double growth_y = 1.0;
};

// Both Compact measurement and full geometry use the source anchor at the seed.
[[nodiscard]] AssDialogue StageSeedPosition(AssFile const& file, AssDialogue const& line, ApplyPlanInput const& input);
bool NeedsGeometryApply(AssDialogue const& line, TrackModel model);
MotionTrackApplyPlan FinishGeometryPlan(AssFile const& file, ApplyPlanInput const& input, size_t index,
	std::span<ResolvedPoint const> points, perspective::Vec2 seed_anchor, ass::Snapshot const& authored_placement,
	ass::EventCapture& definitions, MotionTrackApplyPlan result);

} // namespace aegisub::motion_track
