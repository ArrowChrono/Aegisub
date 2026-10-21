#pragma once

#include <cstddef>
#include <optional>
#include <set>
#include <vector>

#include <libaegisub/vfr.h>

class AssDialogue;

namespace aegisub::subtitle_timing_ops {

enum class FrameSplitMode { Before,
							After };

struct SceneSnapFrameRange {
	int start_frame = 0;
	int one_past_end_frame = 0;
};

bool IsAdjoinableSelection(std::vector<AssDialogue *> const& sorted_selection, size_t event_count);
bool AdjoinSelection(std::vector<AssDialogue *> const& ordered_events, std::set<AssDialogue *> const& selection, bool set_start);
bool ShiftSelectionToStartTime(std::set<AssDialogue *> const& selection, AssDialogue const* active_line, int target_start);
bool ShiftSelectionToStartFrame(std::set<AssDialogue *> const& selection, AssDialogue const* active_line, int target_frame, agi::vfr::Framerate const& fps);
int CursorSplitTimeAtFrame(int start_ms, int end_ms, int current_frame, agi::vfr::Framerate const& fps);
void ApplyFrameSplit(AssDialogue& original, AssDialogue& copy, int current_frame, agi::vfr::Framerate const& fps, FrameSplitMode mode);
bool SnapSelectionToVideoRange(std::set<AssDialogue *> const& selection, int start, int end, bool set_start);
std::optional<SceneSnapFrameRange> ComputeSceneSnapFrameRange(std::vector<int> const& keyframes, int current_frame, int frame_count);
bool ApplyTimeRangeToSelection(std::set<AssDialogue *> const& selection, int start_ms, int end_ms);

}
