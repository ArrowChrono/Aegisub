#include "geometry_tags.h"
#include "../ass/geometry_source.h"
#include "../geometry/path_transform.h"

#include <cmath>
#include <stdexcept>

namespace aegisub::motion_track {
namespace {
char const *DescribeProjectionError(perspective::PathError error) {
	using enum perspective::PathError;
	switch (error) {
		case None: return nullptr;
		case InvalidTransform: return "Geometry transform is not finite.";
		case Horizon: return "Clip or origin reaches the projective horizon.";
		case EdgeHorizon: return "Clip edge crosses the projective horizon.";
		case CoordinateRange: return "Transformed clip or origin exceeds the ASS coordinate range.";
		case Quantization: return "Clip coordinates exceed the error budget at the original drawing scale.";
		case SubdivisionLimit: return "Projective clip exceeds the curve subdivision limit.";
		case InsufficientPrecision: return "Clip drawing scale cannot meet the projective curve tolerance.";
		case UnresolvedCurve: return "Projective clip cannot meet the curve tolerance or crosses the horizon.";
		case UnsupportedCurve: return "Unsupported clip drawing curve.";
	}
	throw std::logic_error("invalid path projection error");
}
} // namespace

GeometryUsage InspectGeometryTags(std::string_view text) {
	auto const scan = ass::ScanAttachments(text);
	using namespace ass::field;
	constexpr auto full_geometry = Origin | Clip | ShearX | ShearY | RotateX | RotateY;
	return {.requires_geometry = scan.depth_limit || (scan.fields & full_geometry) != 0,
			.has_clip = scan.depth_limit || (scan.fields & Clip) != 0};
}

ass::GeometryTagResult TransformGeometryTags(std::string_view text, perspective::Matrix3 const& transform, double curve_tolerance) {
	if (!transform.IsFinite() || !std::isfinite(curve_tolerance) || curve_tolerance <= 0)
		return {.success = false, .text = std::string(text), .error = "Geometry transform or curve tolerance is invalid."};
	auto const& m = transform.Values();
	bool const aligned = m[6] == 0 && m[7] == 0 && m[8] != 0 && m[1] == 0 && m[3] == 0;
	auto const positive_scale = [&](double diagonal) {
		return diagonal != 0 && std::signbit(diagonal) == std::signbit(m[8]);
	};
	return ass::RewriteGeometry(text, {.identity = aligned && m[0] == m[8] && m[4] == m[8] && m[2] == 0 && m[5] == 0,
									   .preserves_rectangles = aligned && positive_scale(m[0]) && positive_scale(m[4]),
									   .point = [&](auto& point, double limit) { return DescribeProjectionError(perspective::ProjectPoint(transform, point, limit)); },
									   .path = [&](auto& path, double limit, double grid) { return DescribeProjectionError(perspective::ProjectPath(transform, path, {.max_coordinate = limit, .grid = grid, .tolerance = curve_tolerance})); }});
}
} // namespace aegisub::motion_track
