#include "libaegisub/ass/drawing.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>

namespace agi {
namespace ass {
namespace drawing {

namespace {

constexpr double kAssGridScale = 64.0;
constexpr std::int64_t kAssGridScaleInt = 64;
constexpr double kConicApproximationTolerance = 1.0 / 128.0;
constexpr int kConicMaxRecursionDepth = 10;

struct LoweringState {
	PathData lowered;
	bool implicit_close_contours = false;
	bool has_current = false;
	Point current {};
	bool has_subpath_start = false;
	Point subpath_start {};
	bool figure_has_segments = false;
	std::size_t current_move_index = 0;
	bool last_emitted_was_line = false;
	Point last_line_start {};
};

struct CubicBezier {
	Point p0 {};
	Point p1 {};
	Point p2 {};
	Point p3 {};
};

struct FormattedPoint {
	std::string x;
	std::string y;
};

std::int64_t QuantizeCoordinate(double value) {
	if (!std::isfinite(value))
		return 0;
	constexpr double max_coordinate = static_cast<double>(std::numeric_limits<std::int64_t>::max()) / kAssGridScale;
	constexpr double min_coordinate = static_cast<double>(std::numeric_limits<std::int64_t>::min()) / kAssGridScale;
	if (value >= max_coordinate)
		return std::numeric_limits<std::int64_t>::max();
	if (value <= min_coordinate)
		return std::numeric_limits<std::int64_t>::min();

	return static_cast<std::int64_t>(std::llround(value * kAssGridScale));
}

Point PointFromGrid(std::int64_t x, std::int64_t y) {
	return {
		static_cast<double>(x) / kAssGridScale,
		static_cast<double>(y) / kAssGridScale,
	};
}

Point QuantizePoint(Point const& point) {
	return PointFromGrid(QuantizeCoordinate(point.x), QuantizeCoordinate(point.y));
}

bool PointIsFinite(Point const& point) {
	return std::isfinite(point.x) && std::isfinite(point.y);
}

bool SameQuantizedPoint(Point const& lhs, Point const& rhs) {
	return QuantizeCoordinate(lhs.x) == QuantizeCoordinate(rhs.x) &&
		QuantizeCoordinate(lhs.y) == QuantizeCoordinate(rhs.y);
}

bool CubicCollapsesToPoint(Point const& start, Point const& c1, Point const& c2, Point const& end) {
	return SameQuantizedPoint(start, c1) &&
		SameQuantizedPoint(start, c2) &&
		SameQuantizedPoint(start, end);
}

long double CrossGrid(std::int64_t ax, std::int64_t ay, std::int64_t bx, std::int64_t by) {
	return static_cast<long double>(ax) * static_cast<long double>(by) -
		static_cast<long double>(ay) * static_cast<long double>(bx);
}

long double DotGrid(std::int64_t ax, std::int64_t ay, std::int64_t bx, std::int64_t by) {
	return static_cast<long double>(ax) * static_cast<long double>(bx) +
		static_cast<long double>(ay) * static_cast<long double>(by);
}

bool LinePointsAreMergeable(Point const& start, Point const& middle, Point const& end) {
	auto x0 = QuantizeCoordinate(start.x);
	auto y0 = QuantizeCoordinate(start.y);
	auto x1 = QuantizeCoordinate(middle.x);
	auto y1 = QuantizeCoordinate(middle.y);
	auto x2 = QuantizeCoordinate(end.x);
	auto y2 = QuantizeCoordinate(end.y);

	auto ax = x1 - x0;
	auto ay = y1 - y0;
	auto bx = x2 - x1;
	auto by = y2 - y1;
	return CrossGrid(ax, ay, bx, by) == 0.0L && DotGrid(ax, ay, bx, by) >= 0.0L;
}

bool CubicCollapsesToLine(Point const& start, Point const& c1, Point const& c2, Point const& end) {
	auto x0 = QuantizeCoordinate(start.x);
	auto y0 = QuantizeCoordinate(start.y);
	auto x1 = QuantizeCoordinate(c1.x);
	auto y1 = QuantizeCoordinate(c1.y);
	auto x2 = QuantizeCoordinate(c2.x);
	auto y2 = QuantizeCoordinate(c2.y);
	auto x3 = QuantizeCoordinate(end.x);
	auto y3 = QuantizeCoordinate(end.y);

	auto dx = x3 - x0;
	auto dy = y3 - y0;
	auto denominator = DotGrid(dx, dy, dx, dy);
	if (denominator <= 0.0L)
		return false;

	if (CrossGrid(x1 - x0, y1 - y0, dx, dy) != 0.0L ||
		CrossGrid(x2 - x0, y2 - y0, dx, dy) != 0.0L)
		return false;

	auto dot1 = DotGrid(x1 - x0, y1 - y0, dx, dy);
	auto dot2 = DotGrid(x2 - x0, y2 - y0, dx, dy);
	return dot1 >= 0.0L && dot1 <= denominator &&
		dot2 >= 0.0L && dot2 <= denominator;
}

Point Add(Point const& lhs, Point const& rhs) {
	return {lhs.x + rhs.x, lhs.y + rhs.y};
}

Point Subtract(Point const& lhs, Point const& rhs) {
	return {lhs.x - rhs.x, lhs.y - rhs.y};
}

Point Scale(Point const& point, double factor) {
	return {point.x * factor, point.y * factor};
}

double DistanceSquared(Point const& lhs, Point const& rhs) {
	double dx = lhs.x - rhs.x;
	double dy = lhs.y - rhs.y;
	return dx * dx + dy * dy;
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

Point ConicPointAt(Point const& start, Point const& control, Point const& end, double weight, double t) {
	double mt = 1.0 - t;
	double a = mt * mt;
	double b = 2.0 * weight * t * mt;
	double c = t * t;
	double denominator = a + b + c;
	if (!(denominator > 0.0) || !std::isfinite(denominator))
		return end;

	return {
		(a * start.x + b * control.x + c * end.x) / denominator,
		(a * start.y + b * control.y + c * end.y) / denominator,
	};
}

Point ConicDerivativeAt(Point const& start, Point const& control, Point const& end, double weight, double t) {
	double mt = 1.0 - t;
	double a = mt * mt;
	double b = 2.0 * weight * t * mt;
	double c = t * t;
	double da = -2.0 * mt;
	double db = 2.0 * weight * (1.0 - 2.0 * t);
	double dc = 2.0 * t;
	double denominator = a + b + c;
	double denominator_derivative = da + db + dc;
	if (!(denominator > 0.0) || !std::isfinite(denominator))
		return {};

	Point numerator {
		a * start.x + b * control.x + c * end.x,
		a * start.y + b * control.y + c * end.y,
	};
	Point numerator_derivative {
		da * start.x + db * control.x + dc * end.x,
		da * start.y + db * control.y + dc * end.y,
	};
	double inverse_denominator_squared = 1.0 / (denominator * denominator);
	return {
		(numerator_derivative.x * denominator - numerator.x * denominator_derivative) * inverse_denominator_squared,
		(numerator_derivative.y * denominator - numerator.y * denominator_derivative) * inverse_denominator_squared,
	};
}

CubicBezier ApproximateConicSpanAsCubic(Point const& start,
	Point const& control,
	Point const& end,
	double weight,
	double t0,
	double t1) {
	Point span_start = ConicPointAt(start, control, end, weight, t0);
	Point span_end = ConicPointAt(start, control, end, weight, t1);
	Point derivative_start = ConicDerivativeAt(start, control, end, weight, t0);
	Point derivative_end = ConicDerivativeAt(start, control, end, weight, t1);
	double parameter_span = t1 - t0;

	return {
		span_start,
		Add(span_start, Scale(derivative_start, parameter_span / 3.0)),
		Subtract(span_end, Scale(derivative_end, parameter_span / 3.0)),
		span_end,
	};
}

double ConicSpanCubicErrorSquared(Point const& start,
	Point const& control,
	Point const& end,
	double weight,
	double t0,
	double t1,
	CubicBezier const& cubic) {
	double max_distance_squared = 0.0;
	constexpr double samples[] = {0.25, 0.5, 0.75};
	for (double sample : samples) {
		double t = t0 + (t1 - t0) * sample;
		max_distance_squared = std::max(max_distance_squared,
			DistanceSquared(ConicPointAt(start, control, end, weight, t), CubicPointAt(cubic, sample)));
	}
	return max_distance_squared;
}

void RemoveTrailingEmptyMove(LoweringState& state) {
	if (!state.implicit_close_contours)
		return;

	if (!state.lowered.commands.empty() &&
		state.lowered.commands.back().verb == PathVerb::MoveTo &&
		!state.figure_has_segments) {
		state.lowered.commands.pop_back();
	}
}

void EnsureCurrent(LoweringState& state) {
	if (state.has_current)
		return;

	state.current_move_index = state.lowered.commands.size();
	state.lowered.commands.push_back({PathVerb::MoveTo, {}, {}, {}});
	state.has_current = true;
	state.current = {};
	state.has_subpath_start = true;
	state.subpath_start = {};
	state.figure_has_segments = false;
	state.last_emitted_was_line = false;
}

void AppendMoveTo(LoweringState& state, Point point) {
	RemoveTrailingEmptyMove(state);
	point = QuantizePoint(point);
	state.current_move_index = state.lowered.commands.size();
	state.lowered.commands.push_back({PathVerb::MoveTo, point, {}, {}});
	state.has_current = true;
	state.current = point;
	state.has_subpath_start = true;
	state.subpath_start = point;
	state.figure_has_segments = false;
	state.last_emitted_was_line = false;
}

void AppendLineTo(LoweringState& state, Point point) {
	EnsureCurrent(state);
	point = QuantizePoint(point);
	if (SamePoint(state.current, point))
		return;

	if (state.last_emitted_was_line &&
		!state.lowered.commands.empty() &&
		state.lowered.commands.back().verb == PathVerb::LineTo &&
		LinePointsAreMergeable(state.last_line_start, state.current, point)) {
		state.lowered.commands.back().p1 = point;
		state.current = point;
		state.figure_has_segments = true;
		return;
	}

	state.last_line_start = state.current;
	state.lowered.commands.push_back({PathVerb::LineTo, point, {}, {}});
	state.current = point;
	state.figure_has_segments = true;
	state.last_emitted_was_line = true;
}

void AppendCubicTo(LoweringState& state, Point control1, Point control2, Point end_point) {
	EnsureCurrent(state);
	if (!PointIsFinite(control1) || !PointIsFinite(control2) || !PointIsFinite(end_point))
		return;

	control1 = QuantizePoint(control1);
	control2 = QuantizePoint(control2);
	end_point = QuantizePoint(end_point);

	if (CubicCollapsesToPoint(state.current, control1, control2, end_point))
		return;

	if (CubicCollapsesToLine(state.current, control1, control2, end_point)) {
		AppendLineTo(state, end_point);
		return;
	}

	state.lowered.commands.push_back({PathVerb::CubicTo, control1, control2, end_point});
	state.current = end_point;
	state.figure_has_segments = true;
	state.last_emitted_was_line = false;
}

void AppendConicSpan(LoweringState& state,
	Point const& start,
	Point const& control,
	Point const& end,
	double weight,
	double t0,
	double t1,
	int remaining_depth) {
	CubicBezier cubic = ApproximateConicSpanAsCubic(start, control, end, weight, t0, t1);
	double tolerance_squared = kConicApproximationTolerance * kConicApproximationTolerance;
	if (remaining_depth > 0 &&
		ConicSpanCubicErrorSquared(start, control, end, weight, t0, t1, cubic) > tolerance_squared) {
		double mid = (t0 + t1) * 0.5;
		AppendConicSpan(state, start, control, end, weight, t0, mid, remaining_depth - 1);
		AppendConicSpan(state, start, control, end, weight, mid, t1, remaining_depth - 1);
		return;
	}

	AppendCubicTo(state, cubic.p1, cubic.p2, cubic.p3);
}

void AppendQuadTo(LoweringState& state, Point control, Point end_point) {
	EnsureCurrent(state);
	if (!PointIsFinite(control) || !PointIsFinite(end_point))
		return;

	Point start = state.current;
	AppendCubicTo(state,
		Add(start, Scale(Subtract(control, start), 2.0 / 3.0)),
		Add(end_point, Scale(Subtract(control, end_point), 2.0 / 3.0)),
		end_point);
}

void AppendConicTo(LoweringState& state, Point control, Point end_point, double weight) {
	EnsureCurrent(state);
	if (!PointIsFinite(control) || !PointIsFinite(end_point) || !(weight > 0.0) || !std::isfinite(weight)) {
		AppendLineTo(state, end_point);
		return;
	}

	Point start = state.current;
	AppendConicSpan(state, start, control, end_point, weight, 0.0, 1.0, kConicMaxRecursionDepth);
}

void AppendClose(LoweringState& state) {
	if (!state.has_subpath_start)
		return;

	if (!state.figure_has_segments) {
		RemoveTrailingEmptyMove(state);
		state.has_subpath_start = false;
		state.last_emitted_was_line = false;
		return;
	}

	if (state.implicit_close_contours && !SamePoint(state.current, state.subpath_start)) {
		auto reset_point = state.subpath_start;
		AppendMoveTo(state, reset_point);
		return;
	}

	if (!state.implicit_close_contours && !SamePoint(state.current, state.subpath_start))
		AppendLineTo(state, state.subpath_start);

	state.current = state.subpath_start;
	state.has_current = true;
	state.has_subpath_start = false;
	state.figure_has_segments = false;
	state.last_emitted_was_line = false;
}

std::string FormatCoordinate(double value) {
	auto grid = QuantizeCoordinate(value);
	if (grid == 0)
		return "0";

	bool negative = grid < 0;
	std::uint64_t magnitude = negative
		? static_cast<std::uint64_t>(-(grid + 1)) + 1
		: static_cast<std::uint64_t>(grid);


	// Emit the shortest decimal which both renderer parsers map back to `grid`:
	// xy-VSFilter truncates token*64 while libass rounds it to nearest.  Moving
	// the decimal slightly away from zero gives their safe interval an overlap;
	// three fractional digits are sufficient for every 32-bit D6 coordinate.
	constexpr std::uint64_t scales[] = {1, 10, 100, 1000};
	if (magnitude <= static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
		for (std::size_t digits = 0; digits < std::size(scales); ++digits) {
			auto scale = scales[digits];
			auto decimal = (magnitude * scale + kAssGridScaleInt - 1) / kAssGridScaleInt;
			// Strict comparison rejects the half-grid tie, making the result
			// independent of the renderer's tie-breaking mode.
			if (128 * decimal >= (2 * magnitude + 1) * scale)
				continue;

			std::string text;
			if (negative)
				text.push_back('-');
			text += std::to_string(decimal / scale);
			auto fraction = decimal % scale;
			if (fraction == 0)
				return text;

			std::string fraction_text = std::to_string(fraction);
			if (fraction_text.size() < digits)
				fraction_text.insert(fraction_text.begin(), digits - fraction_text.size(), '0');
			while (!fraction_text.empty() && fraction_text.back() == '0')
				fraction_text.pop_back();
			text.push_back('.');
			text += fraction_text;
			return text;
		}
	}

	// Defensive fallback for coordinates outside the renderer-supported range:
	// exact D6 is always representable with at most six fractional digits.
	auto whole = magnitude / kAssGridScaleInt;
	auto remainder = magnitude % kAssGridScaleInt;
	std::string text = negative ? "-" : "";
	text += std::to_string(whole);
	if (remainder == 0)
		return text;

	std::uint64_t decimal = remainder * 15625;
	std::size_t digits = 6;
	while (decimal % 10 == 0) {
		decimal /= 10;
		--digits;
	}
	std::string fraction = std::to_string(decimal);
	if (fraction.size() < digits)
		fraction.insert(fraction.begin(), digits - fraction.size(), '0');
	return text + "." + fraction;
}

FormattedPoint FormatPoint(Point const& point) {
	return {FormatCoordinate(point.x), FormatCoordinate(point.y)};
}

void AppendToken(std::string& text, std::string_view token) {
	if (!text.empty())
		text.push_back(' ');
	text.append(token);
}

void AppendPointText(std::string& text, Point const& point) {
	auto formatted = FormatPoint(point);
	AppendToken(text, formatted.x);
	AppendToken(text, formatted.y);
}

std::string SerializeLoweredAss(PathData const& lowered) {
	std::string text;
	text.reserve(lowered.commands.size() * 24);

	char last_command = 0;
	for (auto const& command : lowered.commands) {
		switch (command.verb) {
			case PathVerb::MoveTo:
				if (last_command != 'm') {
					AppendToken(text, "m");
					last_command = 'm';
				}
				AppendPointText(text, command.p1);
				break;
			case PathVerb::LineTo:
				if (last_command != 'l') {
					AppendToken(text, "l");
					last_command = 'l';
				}
				AppendPointText(text, command.p1);
				break;
			case PathVerb::CubicTo:
				if (last_command != 'b') {
					AppendToken(text, "b");
					last_command = 'b';
				}
				AppendPointText(text, command.p1);
				AppendPointText(text, command.p2);
				AppendPointText(text, command.p3);
				break;
			case PathVerb::QuadTo:
			case PathVerb::ConicTo:
			case PathVerb::Close:
				break;
		}
	}

	return text;
}

std::string SerializePath(PathData const& path, bool implicit_close_contours) {
	LoweringState state;
	state.implicit_close_contours = implicit_close_contours;
	state.lowered.commands.reserve(path.commands.size());

	for (auto const& command : path.commands) {
		switch (command.verb) {
			case PathVerb::MoveTo:
				if (PointIsFinite(command.p1))
					AppendMoveTo(state, command.p1);
				break;
			case PathVerb::LineTo:
				if (PointIsFinite(command.p1))
					AppendLineTo(state, command.p1);
				break;
			case PathVerb::QuadTo:
				AppendQuadTo(state, command.p1, command.p2);
				break;
			case PathVerb::ConicTo:
				AppendConicTo(state, command.p1, command.p2, command.weight);
				break;
			case PathVerb::CubicTo:
				AppendCubicTo(state, command.p1, command.p2, command.p3);
				break;
			case PathVerb::Close:
				AppendClose(state);
				break;
		}
	}

	RemoveTrailingEmptyMove(state);
	return SerializeLoweredAss(state.lowered);
}

} // namespace

std::string SerializeAss(PathData const& path) {
	return SerializePath(path, false);
}

std::string SerializeAssFilled(PathData const& path) {
	return SerializePath(path, true);
}

} // namespace drawing
} // namespace ass
} // namespace agi
