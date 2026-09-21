#pragma once

#include <optional>

namespace agi::vfr {
class Framerate;
}

namespace aegisub::video_playback_policy {

// Preserve the wx line-playback boundary: the last subtitle-visible frame is
// inclusive, so END + 1 is the exclusive playback limit. Without a line range,
// use the source's frame count. This does not clamp a line to the source extent.
[[nodiscard]] int CalculatePlaybackEndFrame(agi::vfr::Framerate const& fps, int frame_count,
											std::optional<int> line_end_ms = {});

struct PlaybackFrame {
	int frame = 0;
	bool reached_end = false;
	// Unclamped EXACT mapping, retained for the host's clock/tick diagnostics.
	int authority_frame = 0;
};

// The host supplies the absolute audio position or start time + monotonic
// elapsed time. It owns clock selection, source clamping and empty-range
// validation. fps must be loaded and end_frame must be positive.
[[nodiscard]] PlaybackFrame AdvancePlaybackFrame(agi::vfr::Framerate const& fps,
												 int authority_ms, int end_frame);

}
