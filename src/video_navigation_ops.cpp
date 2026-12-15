#include "video_navigation_ops.h"

#include <algorithm>
#include <cstdint>

namespace aegisub::video_navigation_ops {

JumpTarget PlanLineBoundaryJump(std::optional<int> line_time_ms, agi::vfr::Time time_mode) {
	if (!line_time_ms)
		return {};
	return {JumpTargetKind::Time, *line_time_ms, time_mode, false};
}

JumpTarget PlanNextBoundaryJump(int current_frame, int active_start_frame, int active_end_frame, std::optional<int> next_line_start_ms) {
	if (active_start_frame > current_frame)
		return {JumpTargetKind::Frame, active_start_frame, agi::vfr::START, false};

	if (active_end_frame > current_frame)
		return {JumpTargetKind::Frame, active_end_frame, agi::vfr::START, false};

	if (next_line_start_ms)
		return {JumpTargetKind::Time, *next_line_start_ms, agi::vfr::START, true};

	return {};
}

JumpTarget PlanPreviousBoundaryJump(int current_frame, int active_start_frame, int active_end_frame, std::optional<int> previous_line_end_ms) {
	if (active_end_frame < current_frame)
		return {JumpTargetKind::Frame, active_end_frame, agi::vfr::START, false};

	if (active_start_frame < current_frame)
		return {JumpTargetKind::Frame, active_start_frame, agi::vfr::START, false};

	if (previous_line_end_ms)
		return {JumpTargetKind::Time, *previous_line_end_ms, agi::vfr::END, true};

	return {};
}

int ComputeRelativeFrameJump(int current_frame, int delta_frames) {
	return current_frame + delta_frames;
}

int ComputeNearestKeyframe(std::span<int const> keyframes, int frame) {
	if (keyframes.empty())
		return frame;

	auto const next = std::ranges::lower_bound(keyframes, frame);
	if (next == keyframes.begin())
		return keyframes.front();
	if (next == keyframes.end())
		return keyframes.back();

	int const previous = *(next - 1);
	auto const target = static_cast<int64_t>(frame);
	return target - previous <= *next - target ? previous : *next;
}

int ComputeNextKeyframe(std::span<int const> keyframes, int current_frame, int last_frame) {
	auto pos = std::ranges::upper_bound(keyframes, current_frame);
	return pos == keyframes.end() ? last_frame : std::min(*pos, last_frame);
}

int ComputePreviousKeyframe(std::span<int const> keyframes, int current_frame) {
	if (keyframes.empty())
		return 0;

	auto pos = std::lower_bound(keyframes.begin(), keyframes.end(), current_frame);
	if (pos != keyframes.begin())
		--pos;
	return *pos;
}
}
