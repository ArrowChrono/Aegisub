#pragma once

#include "geometry_source.h"

#include <libaegisub/ass/drawing.h>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace aegisub::ass {
struct PoseUpdate {
	Fields replace;
	// Animation may start from a preserved source axis.
	Fields animate = 0;
	std::string_view line, run;
	enum class Order : std::uint8_t { Before, After } order = Order::Before;
};
struct PoseText {
	std::string text;
	size_t tag_count = 0;
	size_t run_insertions = 0;
};
// A rejected source or candidate throws invalid_argument before any bytes escape.
[[nodiscard]] PoseText RewritePose(PoseSource const& source, PoseUpdate const& update);
[[nodiscard]] std::string RewritePlacement(std::string text, std::string_view position,
	std::string_view run = {}, Fields axes = 0);

struct GeometryTagResult {
	bool success = true;
	bool has_geometry = false;
	bool has_animated_clip = false;
	std::string text;
	std::string error;
};

class PreparedAffineGeometry {
	struct Coordinate {
		size_t begin, length;
		double value;
	};
	struct Tag {
		size_t begin, length;
		bool exact = false;
		bool origin = false;
		bool rectangle = false;
		int scale = 1;
		std::string shape;
		std::vector<Coordinate> coordinates;
	};
	std::string source;
	std::vector<Tag> tags;
	std::string error;
	bool origin_present = false;
	bool clip_present = false;

	public:
	explicit PreparedAffineGeometry(std::string_view text);
	[[nodiscard]] bool HasOrigin() const;
	[[nodiscard]] bool HasClip() const;
	[[nodiscard]] GeometryTagResult Transform(agi::ass::drawing::Matrix3x2 const& transform, bool origins) const;
};

// Projection operates on script coordinates. The writer supplies the range
// and grid of the original drawing scale, and owns all source byte edits.
// A non-null diagnostic rejects the entire rewrite.
struct GeometryProjection {
	bool identity;
	bool preserves_rectangles;
	std::function<char const *(agi::ass::drawing::Point&, double max_coordinate)> point;
	std::function<char const *(agi::ass::drawing::PathData&, double max_coordinate, double grid)> path;
};
[[nodiscard]] GeometryTagResult RewriteGeometry(std::string_view text, GeometryProjection const& projection);
} // namespace aegisub::ass
