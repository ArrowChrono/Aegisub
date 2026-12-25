#pragma once

#include "types.h"

#include <functional>

namespace aegisub::motion_track {

using video_analysis::FrameReadResult;
using video_analysis::FrameReadStatus;

struct DecodedFrame {
	FrameReadResult read;
	GrayPatch image;
};

class MotionFrameReader {
public:
	virtual ~MotionFrameReader() = default;

	// roi may extend past the frame bounds; out.origin_* keeps the requested
	// coordinates and out-of-bounds pixels are filled by the implementation.
	virtual FrameReadResult FetchGray(int frame, RoiRect roi, GrayPatch& out) = 0;

	// Sequential decoders can return a suffix of the inclusive range in ascending
	// order, including failed reads. Poll the optional stop predicate synchronously
	// between reads. Return an empty window on stop or when unsupported.
	// Only fall back to direct ROI reads if no stop was requested.
	// Reserve the caller's peak grayscale workspace before sizing a window.
	virtual std::vector<DecodedFrame> ReadReverseWindow(FrameInterval, std::function<bool()> const&, std::uint64_t) { return {}; }
};

} // namespace aegisub::motion_track
