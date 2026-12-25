#pragma once

#include "frame.h"

namespace aegisub::video_analysis {

// Preserve out.frame. Invalid source views leave the output untouched.
bool BgraToGray(BgraView const& src, GrayPatch& out);

// Keep the requested origin. Pad with the rounded intersection mean, or
// neutral gray (128) if the requested rectangle is entirely outside the image.
bool BgraToGray(BgraView const& src, RoiRect roi, GrayPatch& out);

// Same clipping and padding for an already converted, top-down frame.
bool CropGray(GrayView src, RoiRect roi, GrayPatch& out);

// Build the next pyramid level from complete 2x2 cells, rounding down.
// Output coordinates are level-local. Cell i is centered at 2*i + 0.5 in src.
// Source storage must be distinct from out. Invalid or thin views leave out untouched.
bool DownsampleGray(GrayView src, GrayPatch& out);

} // namespace aegisub::video_analysis
