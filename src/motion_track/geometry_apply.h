#pragma once

#include "apply_plan.h"

namespace aegisub::ass { class EventCapture; }
namespace aegisub::motion_track {

// Internal planner entry point. Frame parts provide the same coverage, gap,
// timecode and fade slicing rules to the full geometry writer. Covered frame
// parts retain source placement until that writer sets the seed anchor.
MotionTrackApplyPlan BuildPositionApplyPlan(AssFile const& file,
											std::vector<AssDialogue *> const& targets, ApplyPlanInput const& input,
											bool frame_parts, ass::EventCapture *definitions = nullptr);

// Both Compact measurement and full geometry use the source anchor at the seed.
[[nodiscard]] AssDialogue StageSeedPosition(AssFile const& file, AssDialogue const& line, ApplyPlanInput const& input);
bool NeedsGeometryApply(AssDialogue const& line, TrackModel model);
MotionTrackApplyPlan BuildGeometryApplyPlan(AssFile const& file,
											AssDialogue *line, ApplyPlanInput const& input, size_t index);

} // namespace aegisub::motion_track
