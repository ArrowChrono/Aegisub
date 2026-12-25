#include "align_video_fade.h"

#include <libaegisub/vfr.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace aegisub::align_video_fade {

AssFadeTiming BuildAssFadeTiming(
	agi::vfr::Framerate const& timecodes,
	int first_visible_frame,
	int last_visible_frame,
	int fade_in_full_frame,
	int fade_out_full_frame,
	bool fade_in_detected,
	bool fade_out_detected) {
	AssFadeTiming result;
	result.start_ms = timecodes.CheckedTimeAtFrame(first_visible_frame, agi::vfr::START);
	result.end_ms = timecodes.CheckedTimeAtFrame(last_visible_frame, agi::vfr::END);
	int64_t const duration_ms = std::max<int64_t>(int64_t{result.end_ms} - result.start_ms, 0);
	if (duration_ms > std::numeric_limits<int>::max())
		throw std::overflow_error("Aligned subtitle duration is outside the supported range");
	if (fade_in_detected) {
		int64_t const full_sample_ms = timecodes.CheckedTimeAtFrame(fade_in_full_frame, agi::vfr::EXACT);
		result.fade_in_ms = static_cast<int>(std::clamp(full_sample_ms - result.start_ms, int64_t{0}, duration_ms));
	}
	if (fade_out_detected) {
		int64_t const full_sample_ms = timecodes.CheckedTimeAtFrame(fade_out_full_frame, agi::vfr::EXACT);
		result.fade_out_ms = static_cast<int>(std::clamp(
			result.end_ms - full_sample_ms,
			int64_t{0},
			duration_ms - result.fade_in_ms));
	}
	return result;
}

} // namespace aegisub::align_video_fade
