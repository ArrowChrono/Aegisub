#include "libaegisub/ass/drawing.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace agi {
namespace ass {
namespace drawing {

namespace {

struct BoundsAccumulator {
	bool has_point = false;
	double min_x = std::numeric_limits<double>::infinity();
	double min_y = std::numeric_limits<double>::infinity();
	double max_x = -std::numeric_limits<double>::infinity();
	double max_y = -std::numeric_limits<double>::infinity();
};

struct CubicBezier {
	Point p0 {};
	Point p1 {};
	Point p2 {};
	Point p3 {};
};

struct RationalConic {
	Point p0 {};
	Point p1 {};
	Point p2 {};
	double weight = 1.0;
};

bool PointIsFinite(Point const& point) {
	return std::isfinite(point.x) && std::isfinite(point.y);
}

void IncludePoint(BoundsAccumulator& bounds, Point const& point) {
	if (!PointIsFinite(point))
		return;

	bounds.has_point = true;
	bounds.min_x = std::min(bounds.min_x, point.x);
	bounds.min_y = std::min(bounds.min_y, point.y);
	bounds.max_x = std::max(bounds.max_x, point.x);
	bounds.max_y = std::max(bounds.max_y, point.y);
}

Point CubicPointAt(CubicBezier const& cubic, double t) {
	double mt = 1.0 - t;
	double mt2 = mt * mt;
	double t2 = t * t;
	return {
		cubic.p0.x * mt2 * mt + 3.0 * cubic.p1.x * mt2 * t + 3.0 * cubic.p2.x * mt * t2 + cubic.p3.x * t2 * t,
		cubic.p0.y * mt2 * mt + 3.0 * cubic.p1.y * mt2 * t + 3.0 * cubic.p2.y * mt * t2 + cubic.p3.y * t2 * t,
	};
}

CubicBezier QuadAsCubic(Point const& start, Point const& control, Point const& end) {
	return {
		start,
		{
			start.x + (control.x - start.x) * (2.0 / 3.0),
			start.y + (control.y - start.y) * (2.0 / 3.0),
		},
		{
			end.x + (control.x - end.x) * (2.0 / 3.0),
			end.y + (control.y - end.y) * (2.0 / 3.0),
		},
		end,
	};
}

bool ConicIsValid(RationalConic const& conic) {
	return PointIsFinite(conic.p0) && PointIsFinite(conic.p1) && PointIsFinite(conic.p2) &&
		conic.weight > 0.0 && std::isfinite(conic.weight);
}

Point ConicPointAt(RationalConic const& conic, double t) {
	double mt = 1.0 - t;
	double a = mt * mt;
	double b = 2.0 * conic.weight * t * mt;
	double c = t * t;
	double denominator = a + b + c;
	if (!(denominator > 0.0) || !std::isfinite(denominator))
		return conic.p2;

	return {
		(a * conic.p0.x + b * conic.p1.x + c * conic.p2.x) / denominator,
		(a * conic.p0.y + b * conic.p1.y + c * conic.p2.y) / denominator,
	};
}

void IncludeCubicRoot(BoundsAccumulator& bounds, CubicBezier const& cubic, double t) {
	if (t > 0.0 && t < 1.0 && std::isfinite(t))
		IncludePoint(bounds, CubicPointAt(cubic, t));
}

void IncludeCubicCoordinateExtrema(BoundsAccumulator& bounds, CubicBezier const& cubic, double p0, double p1, double p2, double p3) {
	double a = -p0 + 3.0 * p1 - 3.0 * p2 + p3;
	double b = 3.0 * p0 - 6.0 * p1 + 3.0 * p2;
	double c = -3.0 * p0 + 3.0 * p1;

	double derivative_a = 3.0 * a;
	double derivative_b = 2.0 * b;
	double derivative_c = c;

	if (std::abs(derivative_a) <= kPointEpsilon) {
		if (std::abs(derivative_b) > kPointEpsilon)
			IncludeCubicRoot(bounds, cubic, -derivative_c / derivative_b);
		return;
	}

	double discriminant = derivative_b * derivative_b - 4.0 * derivative_a * derivative_c;
	if (discriminant < 0.0)
		return;

	double root = std::sqrt(discriminant);
	IncludeCubicRoot(bounds, cubic, (-derivative_b - root) / (2.0 * derivative_a));
	IncludeCubicRoot(bounds, cubic, (-derivative_b + root) / (2.0 * derivative_a));
}

void IncludeCubicBounds(BoundsAccumulator& bounds, CubicBezier const& cubic) {
	IncludePoint(bounds, cubic.p0);
	IncludePoint(bounds, cubic.p3);
	IncludeCubicCoordinateExtrema(bounds, cubic, cubic.p0.x, cubic.p1.x, cubic.p2.x, cubic.p3.x);
	IncludeCubicCoordinateExtrema(bounds, cubic, cubic.p0.y, cubic.p1.y, cubic.p2.y, cubic.p3.y);
}

void IncludeConicRoot(BoundsAccumulator& bounds, RationalConic const& conic, double t) {
	if (t > 0.0 && t < 1.0 && std::isfinite(t))
		IncludePoint(bounds, ConicPointAt(conic, t));
}

void IncludeConicCoordinateExtrema(BoundsAccumulator& bounds,
	RationalConic const& conic,
	double p0,
	double p1,
	double p2) {
	// N(t) / D(t), where N and D are quadratics.  The cubic terms
	// cancel in N'D - ND', leaving this quadratic derivative numerator.
	double numerator_a = p0 - 2.0 * conic.weight * p1 + p2;
	double numerator_b = -2.0 * p0 + 2.0 * conic.weight * p1;
	double numerator_c = p0;
	double denominator_a = 2.0 * (1.0 - conic.weight);
	double denominator_b = 2.0 * (conic.weight - 1.0);
	double derivative_a = numerator_a * denominator_b - numerator_b * denominator_a;
	double derivative_b = 2.0 * (numerator_a - numerator_c * denominator_a);
	double derivative_c = numerator_b - numerator_c * denominator_b;

	if (!std::isfinite(derivative_a) || !std::isfinite(derivative_b) || !std::isfinite(derivative_c))
		return;

	double scale = std::max({1.0, std::abs(derivative_a), std::abs(derivative_b), std::abs(derivative_c)});
	double epsilon = std::numeric_limits<double>::epsilon() * scale * 16.0;
	if (std::abs(derivative_a) <= epsilon) {
		if (std::abs(derivative_b) > epsilon)
			IncludeConicRoot(bounds, conic, -derivative_c / derivative_b);
		return;
	}

	double discriminant = derivative_b * derivative_b - 4.0 * derivative_a * derivative_c;
	double discriminant_epsilon = std::numeric_limits<double>::epsilon() *
		(std::abs(derivative_b * derivative_b) + std::abs(4.0 * derivative_a * derivative_c)) * 16.0;
	if (discriminant < -discriminant_epsilon)
		return;

	double root = std::sqrt(std::max(0.0, discriminant));
	double q = -0.5 * (derivative_b + std::copysign(root, derivative_b));
	if (std::abs(q) <= epsilon) {
		IncludeConicRoot(bounds, conic, -derivative_b / (2.0 * derivative_a));
		return;
	}

	IncludeConicRoot(bounds, conic, q / derivative_a);
	IncludeConicRoot(bounds, conic, derivative_c / q);
}

void IncludeConicBounds(BoundsAccumulator& bounds, RationalConic const& conic) {
	IncludePoint(bounds, conic.p0);
	IncludePoint(bounds, conic.p2);
	IncludeConicCoordinateExtrema(bounds, conic, conic.p0.x, conic.p1.x, conic.p2.x);
	IncludeConicCoordinateExtrema(bounds, conic, conic.p0.y, conic.p1.y, conic.p2.y);
}

void EnsureRawCurrent(bool& has_current,
	Point& current,
	bool& has_contour_start,
	Point& contour_start) {
	if (has_current)
		return;

	has_current = true;
	current = {};
	has_contour_start = true;
	contour_start = {};
}

} // namespace

bool TryGetBounds(PathData const& path, Rect& bounds) {
	BoundsAccumulator accumulator;
	bool has_current = false;
	bool has_contour_start = false;
	Point contour_start {};
	Point current {};

	for (auto const& command : path.commands) {
		switch (command.verb) {
			case PathVerb::MoveTo:
				IncludePoint(accumulator, command.p1);
				current = command.p1;
				has_current = true;
				contour_start = command.p1;
				has_contour_start = true;
				break;
			case PathVerb::LineTo:
				EnsureRawCurrent(has_current, current, has_contour_start, contour_start);
				IncludePoint(accumulator, current);
				IncludePoint(accumulator, command.p1);
				current = command.p1;
				break;
			case PathVerb::QuadTo:
				EnsureRawCurrent(has_current, current, has_contour_start, contour_start);
				IncludeCubicBounds(accumulator, QuadAsCubic(current, command.p1, command.p2));
				current = command.p2;
				break;
			case PathVerb::ConicTo: {
				EnsureRawCurrent(has_current, current, has_contour_start, contour_start);
				RationalConic conic {current, command.p1, command.p2, command.weight};
				if (ConicIsValid(conic))
					IncludeConicBounds(accumulator, conic);
				else {
					// Invalid/non-positive rational weights have no stable conic
					// interpretation; match the other geometry queries by using
					// a line to the declared endpoint.
					IncludePoint(accumulator, current);
					IncludePoint(accumulator, command.p2);
				}
				current = command.p2;
				break;
			}
			case PathVerb::CubicTo:
				EnsureRawCurrent(has_current, current, has_contour_start, contour_start);
				IncludeCubicBounds(accumulator, {current, command.p1, command.p2, command.p3});
				current = command.p3;
				break;
			case PathVerb::Close:
				if (has_current && has_contour_start) {
					IncludePoint(accumulator, current);
					IncludePoint(accumulator, contour_start);
					current = contour_start;
				}
				break;
		}
	}

	if (!accumulator.has_point)
		return false;

	bounds = {
		accumulator.min_x,
		accumulator.min_y,
		accumulator.max_x - accumulator.min_x,
		accumulator.max_y - accumulator.min_y,
	};
	return true;
}

bool TryGetControlPointBounds(PathData const& path, Rect& bounds) {
	BoundsAccumulator accumulator;

	for (auto const& command : path.commands) {
		switch (command.verb) {
			case PathVerb::MoveTo:
			case PathVerb::LineTo:
				IncludePoint(accumulator, command.p1);
				break;
			case PathVerb::QuadTo:
			case PathVerb::ConicTo:
				IncludePoint(accumulator, command.p1);
				IncludePoint(accumulator, command.p2);
				break;
			case PathVerb::CubicTo:
				IncludePoint(accumulator, command.p1);
				IncludePoint(accumulator, command.p2);
				IncludePoint(accumulator, command.p3);
				break;
			case PathVerb::Close:
				break;
		}
	}

	if (!accumulator.has_point)
		return false;

	bounds = {
		accumulator.min_x,
		accumulator.min_y,
		accumulator.max_x - accumulator.min_x,
		accumulator.max_y - accumulator.min_y,
	};
	return true;
}

} // namespace drawing
} // namespace ass
} // namespace agi
