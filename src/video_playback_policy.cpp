#include "video_playback_policy.h"

#include <libaegisub/vfr.h>

namespace aegisub::video_playback_policy {

int CalculatePlaybackEndFrame(agi::vfr::Framerate const& fps, int frame_count,
							  std::optional<int> line_end_ms) {
	return line_end_ms ? fps.FrameAtTime(*line_end_ms, agi::vfr::END) + 1 : frame_count;
}

PlaybackFrame AdvancePlaybackFrame(agi::vfr::Framerate const& fps, int authority_ms, int end_frame) {
	auto const authority_frame = fps.FrameAtTime(authority_ms, agi::vfr::EXACT);
	auto const reached_end = authority_frame >= end_frame;
	return {.frame = reached_end ? end_frame - 1 : authority_frame,
			.reached_end = reached_end,
			.authority_frame = authority_frame};
}

}
