#pragma once

#include "perspective_quad_geometry.h"
#include <libaegisub/ass/drawing.h>
#include <cstdint>

namespace perspective {
// Suppress roundoff at integral coefficients before deciding if an affine
// mapping preserves axis-aligned rectangles.
[[nodiscard]] std::optional<agi::ass::drawing::Matrix3x2> ToAffine(Matrix3 const& transform);

enum class PathError : std::uint8_t {
	None,
	InvalidTransform,
	Horizon,
	EdgeHorizon,
	CoordinateRange,
	Quantization,
	SubdivisionLimit,
	InsufficientPrecision,
	UnresolvedCurve,
	UnsupportedCurve
};

struct PathPrecision {
	double max_coordinate;
	double grid;
	double tolerance;
};

// Path positions and tolerance use the same units. Grid is the number of
// representable steps per unit. Only successful projections replace the path.
[[nodiscard]] PathError ProjectPath(Matrix3 const& matrix, agi::ass::drawing::PathData& path, PathPrecision precision);
[[nodiscard]] PathError ProjectPoint(Matrix3 const& matrix, agi::ass::drawing::Point& point, double max_coordinate);
}
