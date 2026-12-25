#pragma once

#include "ass_time_projection.h"

namespace agi::vfr {
class Framerate;
}

namespace aegisub::align_video_fade {

/// Project detected frame samples to ASS event and fade times. Event bounds
/// use subtitle START/END semantics so the first and last visible samples are
/// inside the event. Fade control points use EXACT sample times so the first
/// fully-visible sample is exactly 100%, rather than completing half a frame
/// early.
AssFadeTiming BuildAssFadeTiming(
	agi::vfr::Framerate const& timecodes,
	int first_visible_frame,
	int last_visible_frame,
	int fade_in_full_frame,
	int fade_out_full_frame,
	bool fade_in_detected,
	bool fade_out_detected);

} // namespace aegisub::align_video_fade
