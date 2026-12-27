#pragma once
#include <libaegisub/ass/drawing.h>
#include <array>
#include <cstdint>
#include <optional>
#include <stdexcept>

namespace aegisub::path_layout {
using agi::ass::drawing::PathData;
using agi::ass::drawing::Point;
struct Imported {
	PathData data;
	bool different;
};
Imported Import(std::string_view source, int scale, bool filled);
enum class Axis : std::uint8_t { Nearest,
								 X,
								 Y };
struct Hit {
	Point point, direction;
	size_t command;
	double parameter;
};
std::vector<double> Centers(std::vector<double> const& advances, double length, double start, double gap, bool justify);
Point Anchor(Point target, int alignment, double width, double ascent, double descent, bool baseline, double angle,
			 double aspect);
using Curve = std::array<Point, 4>;
double ClosestParameter(Curve const& curve, Point anchor);
std::pair<Curve, Curve> Split(Curve const& curve, double t);
class Path {
	struct Segment {
		Curve curve;
		size_t command;
		bool line;
		Point low, high;
	};
	struct Interval {
		double end, t0, t1;
		size_t segment;
	};
	struct Contour {
		std::vector<Segment> segments;
		std::vector<Interval> intervals;
		double length = 0;
		bool closed = false;
	};
	std::vector<Contour> contours;
	Path(PathData const& data, bool measure_length);
	static Hit Sample(Contour const&, size_t, double, bool);

	public:
	explicit Path(PathData const& data);
	static std::optional<Hit> Nearest(PathData const& data, Point anchor);
	[[nodiscard]] size_t Count() const { return contours.size(); }
	[[nodiscard]] double Length(size_t i) const { return contours.at(i).length; }
	[[nodiscard]] bool Closed(size_t i) const { return contours.at(i).closed; }
	Hit At(size_t i, double distance, bool reverse = false, size_t *cursor = nullptr) const;
	[[nodiscard]] std::optional<Hit> Project(Point anchor, Axis axis, bool reverse = false, std::optional<size_t> contour = {}) const;
};
}
