#pragma once

#include "../ass/geometry_edit.h"
#include "../geometry/perspective_quad_geometry.h"

namespace aegisub::motion_track {
struct GeometryUsage {
	bool requires_geometry = false;
	bool has_clip = false;
};

// Route malformed attachments through validation too.
[[nodiscard]] GeometryUsage InspectGeometryTags(std::string_view text);

// Transform absolute \org and \clip/\iclip coordinates with a matrix already
// expressed in script (PlayRes) coordinates. Unrelated bytes are preserved.
// Affine curves stay cubic. A projected segment becomes a line or cubic
// only when its full error bound includes the output drawing quantization.
// Rectangular clips inside \t remain supported only when the transformed clip
// is also a representable rectangle: libass cannot animate vector clips.
// Converting a rectangle in an event with additional clip tags is rejected,
// because vector and rectangular clips have different renderer precedence.
// On failure text is the original event, so callers can reject atomically.
[[nodiscard]] ass::GeometryTagResult TransformGeometryTags(std::string_view text,
										perspective::Matrix3 const& script_transform, double curve_tolerance = 0.1);

} // namespace aegisub::motion_track
