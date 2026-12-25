#include "path_transform.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace perspective {
namespace drawing = agi::ass::drawing;
using drawing::PathData;
using drawing::PathVerb;
using drawing::Point;

std::optional<drawing::Matrix3x2> ToAffine(Matrix3 const& transform) {
	auto m = transform.Values();
	for (auto& value : m)
		if (std::abs(value - std::round(value)) < 1e-10)
			value = std::round(value);
	if (!transform.IsFinite() || m[6] != 0 || m[7] != 0 || m[8] != 1)
		return std::nullopt;
	return drawing::Matrix3x2{.m11 = m[0], .m12 = m[3], .m21 = m[1], .m22 = m[4], .dx = m[2], .dy = m[5]};
}

namespace {
constexpr size_t max_curve_points = 65536;

struct HomogeneousPoint {
	double x, y, w;
};

HomogeneousPoint Midpoint(HomogeneousPoint a, HomogeneousPoint b) {
	return {.x = (a.x + b.x) / 2, .y = (a.y + b.y) / 2, .w = (a.w + b.w) / 2};
}

double DistanceToSegment(Point p, Point a, Point b) {
	double const dx = b.x - a.x, dy = b.y - a.y;
	double const length = dx * dx + dy * dy;
	double const t = length > 0
						 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length, 0.0, 1.0)
						 : 0;
	return std::hypot(p.x - a.x - t * dx, p.y - a.y - t * dy);
}

HomogeneousPoint Transform(std::array<double, 9> const& matrix, Point p) {
	return {.x = matrix[0] * p.x + matrix[1] * p.y + matrix[2],
			.y = matrix[3] * p.x + matrix[4] * p.y + matrix[5],
			.w = matrix[6] * p.x + matrix[7] * p.y + matrix[8]};
}

PathError Project(HomogeneousPoint p, Point& out, double max_coordinate) {
	if (!std::isfinite(p.w) || std::abs(p.w) < 1e-12)
		return PathError::Horizon;
	Point mapped{.x = p.x / p.w, .y = p.y / p.w};
	if (!std::isfinite(mapped.x) || !std::isfinite(mapped.y) || std::abs(mapped.x) > max_coordinate || std::abs(mapped.y) > max_coordinate)
		return PathError::CoordinateRange;
	out = mapped;
	return PathError::None;
}

// Reserve the half diagonal of an output grid cell, rounded up.
constexpr double grid_radius = 0.7072;

class PathProjection {
	std::array<double, 9> const& matrix;
	PathPrecision precision;
	double tolerance;
	PathError error = PathError::None;
	bool affine;
	size_t extra_controls = 0;

	bool Fail(PathError reason) {
		error = reason;
		return false;
	}

	bool Map(HomogeneousPoint p, Point& out) {
		error = Project(p, out, precision.max_coordinate);
		if (error != PathError::None) return false;
		if (tolerance <= 0) {
			double const grid = precision.grid;
			double const dx = out.x - std::round(out.x * grid) / grid;
			double const dy = out.y - std::round(out.y * grid) / grid;
			if (std::hypot(dx, dy) > precision.tolerance)
				return Fail(PathError::Quantization);
		}
		return true;
	}

	bool CheckEdge(Point a, Point b) {
		auto const first = Transform(matrix, a), last = Transform(matrix, b);
		if (first.w * last.w <= 0)
			return Fail(PathError::EdgeHorizon);
		Point unused;
		return Map(first, unused) && Map(last, unused);
	}

	using Curve = std::array<HomogeneousPoint, 4>;
	using Controls = std::array<Point, 4>;

	// For same-sign weights the rational curve lies in the convex hull of
	// these controls. Distance to a segment is convex, so the chord bound
	// holds everywhere. Its endpoints may move by at most one grid radius.
	[[nodiscard]] bool FitsLine(Controls const& p) const {
		return DistanceToSegment(p[1], p[0], p[3]) <= tolerance && DistanceToSegment(p[2], p[0], p[3]) <= tolerance;
	}

	bool FitCubic(Curve const& h, Controls& p) const {
		// Match the endpoint derivatives of N/W before rounding all four
		// controls to the output grid, including the shared segment endpoints.
		auto tangent = [&](size_t end, size_t adjacent) {
			auto const& q = h[adjacent];
			return Point{.x = p[end].x + (q.x - q.w * p[end].x) / h[end].w,
						 .y = p[end].y + (q.y - q.w * p[end].y) / h[end].w};
		};
		p[1] = tangent(0, 1);
		p[2] = tangent(3, 2);
		for (auto& point : p) {
			if (!std::isfinite(point.x) || !std::isfinite(point.y) || std::abs(point.x) > precision.max_coordinate || std::abs(point.y) > precision.max_coordinate)
				return false;
			point.x = std::round(point.x * precision.grid) / precision.grid;
			point.y = std::round(point.y * precision.grid) / precision.grid;
		}

		// For the rounded cubic C, express (N - W*C)/W in degree-six
		// Bernstein form. Product coefficients for terms i+j=k have the
		// same divisor choose(6,k) above and below, so it cancels. All
		// elevated weights have one sign. The error vector is therefore a
		// convex combination of the seven coefficient ratios tested here.
		constexpr std::array<double, 4> binomial{1, 3, 3, 1};
		for (size_t k = 0; k <= 6; ++k) {
			double x = 0, y = 0, w = 0;
			for (size_t i = k > 3 ? k - 3 : 0; i <= k && i < 4; ++i) {
				size_t const j = k - i;
				double const weight = binomial[i] * binomial[j];
				x += weight * (h[i].x - h[i].w * p[j].x);
				y += weight * (h[i].y - h[i].w * p[j].y);
				w += weight * h[i].w;
			}
			double const deviation = std::hypot(x, y) / std::abs(w);
			if (!std::isfinite(w) || !std::isfinite(deviation) || deviation > precision.tolerance)
				return false;
		}
		return true;
	}

	bool ApproximateCubic(Curve const& curve, PathData& output, int depth = 0) {
		if (output.commands.size() + extra_controls >= max_curve_points)
			return Fail(PathError::SubdivisionLimit);
		if (tolerance <= 0)
			return Fail(PathError::InsufficientPrecision);
		bool const same_sign = std::ranges::all_of(curve, [&](auto const& p) {
			return p.w * curve[0].w > 0;
		});
		Controls projected{};
		if (same_sign) {
			for (size_t i = 0; i < curve.size(); ++i)
				if (!Map(curve[i], projected[i]))
					return false;
			if (FitsLine(projected)) {
				output.commands.push_back({.verb = PathVerb::LineTo, .p1 = projected[3]});
				return true;
			}
		}
		if (depth == 20)
			return Fail(PathError::UnresolvedCurve);
		auto const a = Midpoint(curve[0], curve[1]);
		auto const b = Midpoint(curve[1], curve[2]);
		auto const c = Midpoint(curve[2], curve[3]);
		auto const d = Midpoint(a, b), e = Midpoint(b, c);
		auto const middle = Midpoint(d, e);
		Curve const left{curve[0], a, d, middle}, right{middle, e, c, curve[3]};
		if (same_sign && FitCubic(curve, projected)) {
			// A cubic costs three points. Prefer two chords if they already fit.
			auto fits_chord = [&](Curve const& half) {
				Controls controls{};
				for (size_t i = 0; i < half.size(); ++i)
					if (Project(half[i], controls[i], precision.max_coordinate) != PathError::None)
						return false;
				return FitsLine(controls);
			};
			if (!fits_chord(left) || !fits_chord(right)) {
				if (output.commands.size() + extra_controls + 3 > max_curve_points)
					return Fail(PathError::SubdivisionLimit);
				output.commands.push_back({.verb = PathVerb::CubicTo, .p1 = projected[1], .p2 = projected[2], .p3 = projected[3]});
				extra_controls += 2;
				return true;
			}
		}
		return ApproximateCubic(left, output, depth + 1) && ApproximateCubic(right, output, depth + 1);
	}

	bool TransformPath(PathData const& input, PathData& output) {
		Point current{}, start{};
		for (auto const& command : input.commands) {
			auto mapped = command;
			switch (command.verb) {
				case PathVerb::MoveTo:
					current = start = command.p1;
					if (!Map(Transform(matrix, command.p1), mapped.p1))
						return false;
					break;
				case PathVerb::LineTo:
					if (!CheckEdge(current, command.p1) || !Map(Transform(matrix, command.p1), mapped.p1))
						return false;
					current = command.p1;
					break;
				case PathVerb::CubicTo:
					if (!affine) {
						if (!ApproximateCubic({Transform(matrix, current), Transform(matrix, command.p1),
											   Transform(matrix, command.p2), Transform(matrix, command.p3)},
											  output))
							return false;
						current = command.p3;
						continue;
					}
					if (!Map(Transform(matrix, command.p1), mapped.p1) || !Map(Transform(matrix, command.p2), mapped.p2) || !Map(Transform(matrix, command.p3), mapped.p3))
						return false;
					current = command.p3;
					break;
				case PathVerb::Close:
					if (!CheckEdge(current, start))
						return false;
					current = start;
					break;
				default:
					return Fail(PathError::UnsupportedCurve);
			}
			output.commands.push_back(mapped);
		}
		return true;
	}

	public:
	PathProjection(Matrix3 const& transform, PathPrecision precision)
		: matrix(transform.Values()), precision(precision), tolerance(precision.tolerance - grid_radius / precision.grid),
		  affine(matrix[6] == 0 && matrix[7] == 0 && matrix[8] != 0) {}

	PathError Run(PathData& path) {
		PathData output;
		if (TransformPath(path, output)) path = std::move(output);
		return error;
	}
};
} // namespace

PathError ProjectPath(Matrix3 const& matrix, PathData& path, PathPrecision precision) {
	if (!matrix.IsFinite()) return PathError::InvalidTransform;
	if (!std::isfinite(precision.grid) || precision.grid <= 0 || !std::isfinite(precision.tolerance) || precision.tolerance <= 0 ||
		!std::isfinite(precision.max_coordinate) || precision.max_coordinate <= 0)
		return PathError::InsufficientPrecision;
	return PathProjection(matrix, precision).Run(path);
}

PathError ProjectPoint(Matrix3 const& matrix, Point& point, double max_coordinate) {
	if (!matrix.IsFinite()) return PathError::InvalidTransform;
	if (!std::isfinite(max_coordinate) || max_coordinate <= 0) return PathError::CoordinateRange;
	return Project(Transform(matrix.Values(), point), point, max_coordinate);
}
} // namespace perspective
