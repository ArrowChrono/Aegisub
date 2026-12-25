#pragma once

#include "types.h"

namespace aegisub::motion_track {

using video_analysis::FrameReadResult;
using video_analysis::FrameReadStatus;

class MotionFrameReader {
public:
	virtual ~MotionFrameReader() = default;

	// roi may extend past the frame bounds; out.origin_* keeps the requested
	// coordinates and out-of-bounds pixels are filled by the implementation.
	virtual FrameReadResult FetchGray(int frame, RoiRect roi, GrayPatch& out) = 0;
};

} // namespace aegisub::motion_track
