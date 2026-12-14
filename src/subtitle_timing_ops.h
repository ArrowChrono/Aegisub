#pragma once

#include <cstddef>
#include <optional>
#include <set>
#include <span>
#include <vector>

#include <libaegisub/ass/time.h>
#include <libaegisub/vfr.h>

class AssDialogue;
class AssFile;

namespace aegisub::subtitle_timing_ops {

struct SceneSnapFrameRange {
	int start_frame = 0;
	int one_past_end_frame = 0;
};

bool SetTimeRange(AssDialogue& line, agi::Time start, agi::Time end);
bool IsAdjoinableSelection(std::vector<AssDialogue *> const& sorted_selection, size_t event_count);
bool AdjoinSelection(AssFile& file, std::vector<AssDialogue *> selection, bool set_start);
bool ShiftSelectionToStartFrame(std::set<AssDialogue *> const& selection, AssDialogue const* active_line, int target_frame, agi::vfr::Framerate const& fps);
bool SnapSelectionToVideoRange(std::set<AssDialogue *> const& selection, int start, int end, bool set_start);
std::optional<SceneSnapFrameRange> ComputeSceneSnapFrameRange(std::span<int const> keyframes, int current_frame, int frame_count);
bool ApplyTimeRangeToSelection(std::set<AssDialogue *> const& selection, int start_ms, int end_ms);

}
