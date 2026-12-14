#include "subtitle_timing_ops.h"

#include "ass_dialogue.h"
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

bool AdjoinSelection(std::vector<AssDialogue *> const& ordered_events, std::set<AssDialogue *> const& selection, bool set_start) {
	if (selection.empty()) return false;

	AssDialogue *prev = nullptr;
	size_t seen = 0;
	bool prev_sel = false;
	for (auto *diag : ordered_events) {
		bool cur_sel = !!selection.count(diag);
		if (prev) {
			// One row selections act as if the previous or next line was selected.
			if (set_start && cur_sel && (selection.size() == 1 || prev_sel))
				diag->Start = prev->End;
			else if (!set_start && prev_sel && (cur_sel || selection.size() == 1))
				prev->End = diag->Start;
		}

		if (seen == selection.size())
			break;

		if (cur_sel)
			++seen;

		prev = diag;
		prev_sel = cur_sel;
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
	if (keyframes.empty()) return std::nullopt;

	SceneSnapFrameRange range;
	if (current_frame < keyframes.front()) {
		range.one_past_end_frame = keyframes.front();
		return range;
	}

	if (current_frame >= keyframes.back()) {
		range.start_frame = keyframes.back();
		range.one_past_end_frame = frame_count;
		return range;
	}

	auto kf = std::lower_bound(keyframes.begin(), keyframes.end(), current_frame);
	if (*kf == current_frame) {
		range.start_frame = *kf;
		range.one_past_end_frame = *(kf + 1);
	}
	else {
		range.start_frame = *(kf - 1);
		range.one_past_end_frame = *kf;
	}
	return range;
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
