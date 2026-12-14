#include "subtitle_timing_ops.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "shift_times_plan.h"

#include <algorithm>

namespace aegisub::subtitle_timing_ops {

bool IsAdjoinableSelection(std::vector<AssDialogue *> const& sorted_selection, size_t event_count) {
	if (sorted_selection.empty()) return false;
	if (sorted_selection.size() == 1 || sorted_selection.size() == event_count) return true;

	for (size_t i = 1; i < sorted_selection.size(); ++i) {
		if (sorted_selection[i]->Row != sorted_selection[i - 1]->Row + 1)
			return false;
	}
	return true;
}

bool AdjoinSelection(AssFile& file, std::vector<AssDialogue *> selection, bool set_start) {
	if (!IsAdjoinableSelection(selection, file.Events.size())) return false;
	if (selection.size() == 1) {
		auto it = file.iterator_to(*selection.front());
		if (it == file.Events.end()) return false;
		if (set_start) {
			if (it == file.Events.begin()) return false;
			selection.insert(selection.begin(), &*--it);
		}
		else {
			if (++it == file.Events.end()) return false;
			selection.push_back(&*it);
		}
	}

	for (size_t i = 1; i < selection.size(); ++i) {
		if (set_start)
			selection[i]->Start = selection[i - 1]->End;
		else
			selection[i - 1]->End = selection[i]->Start;
	}
	return true;
}

bool ShiftSelectionToStartFrame(std::set<AssDialogue *> const& selection, AssDialogue const* active_line, int target_frame, agi::vfr::Framerate const& fps) {
	if (selection.empty() || !active_line) return false;

	std::vector<ShiftTimesLine> lines;
	lines.reserve(selection.size());
	for (auto line : selection)
		lines.push_back({.start = line->Start, .end = line->End});

	int const delta = target_frame - fps.CheckedFrameAtTime(active_line->Start, agi::vfr::START);
	auto const plan = PrepareShiftTimes(lines, {.amount = delta, .by_time = false}, fps);
	auto line = selection.begin();
	for (auto const& edit : plan.edits) {
		(*line)->Start = edit.start;
		(*line)->End = edit.end;
		++line;
	}
	return true;
}

bool SnapSelectionToVideoRange(std::set<AssDialogue *> const& selection, int start, int end, bool set_start) {
	if (selection.empty()) return false;

	for (auto line : selection) {
		if (set_start || line->Start > start)
			line->Start = start;
		if (!set_start || line->End < end)
			line->End = end;
	}
	return true;
}

std::optional<SceneSnapFrameRange> ComputeSceneSnapFrameRange(std::vector<int> const& keyframes, int current_frame, int frame_count) {
	if (keyframes.empty() || current_frame < 0 || current_frame >= frame_count) return std::nullopt;

	auto next = std::ranges::upper_bound(keyframes, current_frame);
	return SceneSnapFrameRange{
		.start_frame = next == keyframes.begin() ? 0 : *(next - 1),
		.one_past_end_frame = next == keyframes.end() ? frame_count : std::min(*next, frame_count)};
}

bool ApplyTimeRangeToSelection(std::set<AssDialogue *> const& selection, int start_ms, int end_ms) {
	if (selection.empty()) return false;

	for (auto line : selection) {
		line->Start = start_ms;
		line->End = end_ms;
	}
	return true;
}

}
