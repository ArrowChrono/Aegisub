#pragma once
#include <libaegisub/ass/drawing.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <optional>
#include <memory>
namespace aegisub::drawing {
using agi::ass::drawing::PathData;
using agi::ass::drawing::Point;
enum class Operation : uint8_t { Union,
								 Difference,
								 Intersection,
								 Xor };
enum class ShapeKind : uint8_t { Rectangle,
								 Ellipse,
								 Triangle,
								 Polygon,
								 Star };
struct Shape {
	ShapeKind kind = ShapeKind::Rectangle;
	double width = 100, height = 100;
	int sides = 5;
	std::array<Point, 4> radii{};
};

#ifdef aegisub_drawing_EXPORTS
#define AEGISUB_DRAWING_API __declspec(dllexport)
#elif defined(AEGISUB_IMPORT_DRAWING)
#define AEGISUB_DRAWING_API __declspec(dllimport)
#else
#define AEGISUB_DRAWING_API
#endif

enum class SnapKind : uint8_t { Node,
								Axis,
								Extremum,
								Intersection,
								Inflection,
								Tangent };
struct SnapOptions {
	bool extrema = true, intersections = true, inflections = false, tangents = false, implicit_close = false;
};
struct SnapHit {
	Point point;
	SnapKind kind;
};
// The editable path contains moves, lines, cubics and explicit closes. Exclude
// segments incident to a moving node. Only a line tool supplies a tangent anchor.
AEGISUB_DRAWING_API std::optional<SnapHit> SnapGeometry(PathData const& path, Point pointer, Point pixels_per_unit, SnapOptions options, std::optional<size_t> moving = {}, std::optional<Point> anchor = {});
AEGISUB_DRAWING_API PathData MakeShape(Shape const& shape);
AEGISUB_DRAWING_API PathData ReverseContour(PathData path, size_t contour);
AEGISUB_DRAWING_API PathData RoundCorners(PathData const& path, double radius);
AEGISUB_DRAWING_API PathData ExtractSegment(PathData const& path, size_t contour, double start, double end);
AEGISUB_DRAWING_API PathData Combine(std::vector<PathData> const& paths, Operation op);
// Each operation combines the accumulated result with the next path in order.
AEGISUB_DRAWING_API PathData Combine(std::vector<PathData> const& paths, std::span<Operation const> operations);
inline bool SameCommands(std::span<agi::ass::drawing::PathCommand const> left, std::span<agi::ass::drawing::PathCommand const> right) {
	return std::ranges::equal(left, right, [](auto const& a, auto const& b) {
		return a.verb == b.verb && a.weight == b.weight && SamePoint(a.p1, b.p1, 0) && SamePoint(a.p2, b.p2, 0) && SamePoint(a.p3, b.p3, 0);
	});
}
// One gesture owns the converted contours. Evaluation still uses the complete
// ordered operation list and the same coordinate origin as Combine.
class LiveGroup {
	struct State;
	std::unique_ptr<State> state;

	public:
	AEGISUB_DRAWING_API LiveGroup();
	AEGISUB_DRAWING_API ~LiveGroup();
	AEGISUB_DRAWING_API PathData Evaluate(PathData const& contours, std::span<Operation const> operations);
};
AEGISUB_DRAWING_API PathData Offset(PathData const& path, double distance);
AEGISUB_DRAWING_API PathData Stroke(PathData const& path, double width, int cap = 0, int join = 0);
AEGISUB_DRAWING_API PathData SimplifyFill(PathData const& path, bool even_odd);
AEGISUB_DRAWING_API PathData ParseSvgPath(std::string const& text);
AEGISUB_DRAWING_API std::string WriteSvgPath(PathData const& path);
// Preserve open contours and double coordinates. Report the conic approximation bound in script pixels.
AEGISUB_DRAWING_API PathData EditablePath(PathData const& path, double& error);
struct ReferenceCopy {
	PathData path;
	double error = 0;
	size_t contour = 0;
};
// Validate the complete layout copy before switching editors. Skip empty leading moves.
AEGISUB_DRAWING_API ReferenceCopy CopyReference(PathData const& path, size_t preferred_contour = 0);
AEGISUB_DRAWING_API PathData SimplifyPolyline(PathData const& path, double tolerance);
AEGISUB_DRAWING_API PathData SmoothPolyline(PathData const& path, double tension);
AEGISUB_DRAWING_API void ReconnectCubics(PathData& path, size_t node);
AEGISUB_DRAWING_API PathData SplitSegment(PathData path, size_t index, double t);

#undef AEGISUB_DRAWING_API
}
