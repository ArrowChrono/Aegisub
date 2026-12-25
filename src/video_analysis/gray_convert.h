#pragma once

#include "frame.h"

namespace aegisub::video_analysis {

// Preserve out.frame. Invalid source views leave the output untouched.
bool BgraToGray(BgraView const& src, GrayPatch& out);

// Keep the requested origin. Pad with the rounded intersection mean, or
// neutral gray (128) if the requested rectangle is entirely outside the image.
bool BgraToGray(BgraView const& src, RoiRect roi, GrayPatch& out);

} // namespace aegisub::video_analysis
