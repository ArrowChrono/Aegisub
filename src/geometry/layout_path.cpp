#include "layout_path.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <numbers>

namespace aegisub::path_layout {
using namespace agi::ass::drawing;
namespace {
Point operator+(Point a, Point b) { return {.x = a.x + b.x, .y = a.y + b.y}; }
Point operator-(Point a, Point b) { return {.x = a.x - b.x, .y = a.y - b.y}; }
Point operator*(Point a, double v) { return {.x = a.x * v, .y = a.y * v}; }
double Dot(Point a, Point b) { return a.x * b.x + a.y * b.y; }
double Norm(Point a) { return std::hypot(a.x, a.y); }
Point Mix(Point a, Point b, double t) { return {.x = std::lerp(a.x, b.x, t), .y = std::lerp(a.y, b.y, t)}; }
void Check(Point p) {
	if (!(std::abs(p.x) <= 4194304 && std::abs(p.y) <= 4194304)) throw std::invalid_argument("Coordinate out of range");
}
constexpr double tie = 1e-6;
// The degree-five stationary equation is monotone between consecutive
// derivative roots. Keep tangencies too, even without a change of sign.
using Polynomial = std::array<double, 6>;
double Value(Polynomial const& a, int n, double t) {
	double v = a[n];
	while (n > 0) v = std::fma(v, t, a[--n]);
	return v;
}
std::vector<double> Roots(Polynomial const& a, int n) {
	while (n && a[n] == 0) --n;
	if (!n) return {};
	if (n == 1) {
		double t = -a[0] / a[1];
		if (t >= 0 && t <= 1) return {t};
		return {};
	}
	Polynomial d{};
	double scale = std::abs(a[0]);
	for (int i = 1; i <= n; ++i) {
		d[i - 1] = i * a[i];
		scale += std::abs(a[i]);
	}
	auto stops = Roots(d, n - 1);
	stops.push_back(1);
	std::vector<double> result;
	double l = 0, fl = a[0];
	if (fl == 0) result.push_back(0);
	for (double r : stops) {
		double fr = Value(a, n, r);
		if (fl * fr < 0) {
			double low = l, high = r;
			for (int i = 0; i < 58; ++i) {
				double m = std::midpoint(low, high);
				double fm = Value(a, n, m);
				if (fm == 0) {
					low = high = m;
					break;
				}
				if (std::signbit(fm) == std::signbit(fl))
					low = m;
				else
					high = m;
			}
			result.push_back(std::midpoint(low, high));
		}
		if (std::abs(fr) <= scale * 8 * std::numeric_limits<double>::epsilon()) result.push_back(r);
		l = r;
		fl = fr;
	}
	return result;
}
Curve PowerBasis(Curve const& c, Point anchor) {
	return {c[0] - anchor, (c[1] - c[0]) * 3, (c[2] - c[1] * 2 + c[0]) * 3, c[3] - c[2] * 3 + c[1] * 3 - c[0]};
}
void NearestCandidates(Curve const& c, Point anchor, auto&& consider) {
	auto power = PowerBasis(c, anchor);
	Polynomial poly{};

	for (int a = 0; a < 4; ++a)
		for (int b = 1; b < 4; ++b) poly[a + b - 1] += b * Dot(power[a], power[b]);
	auto roots = Roots(poly, 5);
	consider(0);
	for (size_t j = 0; j < roots.size(); ++j) {
		double t = roots[j];
		double l = j ? roots[j - 1] : 0, r = j + 1 < roots.size() ? roots[j + 1] : 1;
		if (Value(poly, 5, (l + t) / 2) <= 0 && Value(poly, 5, (r + t) / 2) >= 0) consider(t);
	}
	consider(1);
}
}
double ClosestParameter(Curve const& curve, Point anchor) {
	double best = std::numeric_limits<double>::infinity(), parameter = 0;
	NearestCandidates(curve, anchor, [&](double t) {
		auto delta = Split(curve, t).first[3] - anchor;
		double distance = Dot(delta, delta);
		if (distance < best) {
			best = distance;
			parameter = t;
		}
	});
	return parameter;
}
std::vector<double> Centers(std::vector<double> const& advances, double length, double start, double gap, bool justify) {
	if (advances.empty() || !(start >= 0 && start < length) || !std::isfinite(length) || !std::isfinite(gap))
		throw std::invalid_argument("Invalid spacing");
	double remaining = length - start - std::accumulate(advances.begin(), advances.end(), 0.);
	if (justify && advances.size() > 1) {
		if (remaining < 0) throw std::invalid_argument("Insufficient length");
		gap = remaining / (advances.size() - 1);
	}
	std::vector<double> result;
	for (double width : advances) {
		double center = start + width * .5;
		if (!(width > 0 && start >= 0 && start + width <= length + 1e-8) || (!result.empty() && center <= result.back()))
			throw std::invalid_argument("Insufficient length or reversed spacing");
		result.push_back(center);
		start += width + gap;
	}
	return result;
}
Point Anchor(Point target, int alignment, double width, double ascent, double descent, bool baseline, double angle,
			 double aspect) {
	if (alignment < 1 || alignment > 9 || !(aspect > 0)) throw std::invalid_argument("Invalid layout");
	double dx = width * (1 - (alignment - 1) % 3) * .5;
	double dy = (baseline ? ascent : (ascent + descent) * .5) - (ascent + descent) * (2 - (alignment - 1) / 3) * .5;
	double theta = -angle * std::numbers::pi / 180;
	return {.x = target.x - dx * std::cos(theta) + dy * std::sin(theta) / aspect,
			.y = target.y - dx * std::sin(theta) * aspect - dy * std::cos(theta)};
}
std::pair<Curve, Curve> Split(Curve const& c, double t) {
	auto a = Mix(c[0], c[1], t), b = Mix(c[1], c[2], t), d = Mix(c[2], c[3], t);
	auto e = Mix(a, b, t), f = Mix(b, d, t), g = Mix(e, f, t);
	return {{c[0], a, e, g}, {g, f, d, c[3]}};
}
Imported Import(std::string_view source, int scale, bool filled) {
	if (scale < 1 || scale > 31 || source.size() > 1048576) throw std::invalid_argument("Invalid drawing scale or size");
	std::vector<Coordinate> coords;
	auto tokens = LexDrawing(source, &coords);
	size_t offset = 0, index = 0;
	std::vector<PathVerb> expected;
	bool pending = false, different = false;
	for (auto token : tokens) {
		char ch = source[offset];
		offset += token.length;
		if (token.type == LexemeType::Error) throw std::invalid_argument("Invalid drawing");
		if (token.type != LexemeType::Command) continue;
		if (ch == 's' || ch == 'c' || ch == 'p') throw std::invalid_argument("B-spline");
		auto end = source.find_first_of("mlnbspc", offset);
		size_t begin = index;
		while (index < coords.size() && coords[index].begin < end) {
			double v = coords[index++].value * 64;
			if (!(std::abs(v) <= 2147483647)) throw std::invalid_argument("Drawing range");
			different |= std::trunc(v) != std::nearbyint(v);
		}
		auto count = index - begin;
		if (ch == 'm' || ch == 'n') {
			if (count != 2 || pending || (expected.empty() && ch != 'm')) throw std::invalid_argument("Incomplete contour");
			if (ch == 'm' && filled && !expected.empty()) expected.push_back(PathVerb::Close);
			different |= ch == 'n';
			expected.push_back(ch == 'm' ? PathVerb::MoveTo : PathVerb::LineTo);
			pending = true;
		}
		else {
			size_t group = ch == 'b' ? 6 : 2;
			if (!count || count % group || expected.empty()) throw std::invalid_argument("Incomplete segment");
			expected.insert(expected.end(), count / group, ch == 'b' ? PathVerb::CubicTo : PathVerb::LineTo);
			pending = false;
		}
	}
	if (pending || expected.empty() || index != coords.size()) throw std::invalid_argument("Incomplete path");
	if (filled) expected.push_back(PathVerb::Close);
	auto data = filled ? ParseAss(source) : ParseAssOpen(source);
	if (!std::ranges::equal(expected, data.commands, {}, std::identity{}, &PathCommand::verb))
		throw std::invalid_argument("Lost drawing segments");
	double factor = std::ldexp(1., 1 - scale);
	data = TransformPath(std::move(data), {.m11 = factor, .m12 = 0, .m21 = 0, .m22 = factor});
	Path validate(data);
	return {.data = std::move(data), .different = different};
}
Path::Path(PathData const& data) : Path(data, true) {}
std::optional<Hit> Path::Nearest(PathData const& data, Point anchor) {
	// A screen hit only needs the original segments. Keep the unmeasured path private.
	return Path(data, false).Project(anchor, Axis::Nearest);
}
Path::Path(PathData const& data, bool measure_length) {
	if (data.commands.size() > 8192) throw std::invalid_argument("Too many commands");
	Point start{}, p{};
	size_t nodes = 0;
	double total = 0;
	for (size_t i = 0; i < data.commands.size(); ++i) {
		auto const& cmd = data.commands[i];
		if (cmd.verb == PathVerb::MoveTo) {
			Check(cmd.p1);
			contours.emplace_back();
			start = p = cmd.p1;
			continue;
		}
		if (contours.empty() || contours.back().closed) throw std::invalid_argument("Missing move");
		auto& part = contours.back();
		bool line = cmd.verb != PathVerb::CubicTo;
		part.closed = cmd.verb == PathVerb::Close;
		if (line && !part.closed && cmd.verb != PathVerb::LineTo) throw std::invalid_argument("Unsupported curve");
		Point end = part.closed ? start : line ? cmd.p1
											   : cmd.p3;
		Curve c = line ? Curve{p, p, end, end} : Curve{p, cmd.p1, cmd.p2, end};
		Segment seg{.curve = c, .command = i, .line = line, .low = p, .high = p};
		for (auto a : c) {
			Check(a);
			seg.low.x = std::min(seg.low.x, a.x);
			seg.low.y = std::min(seg.low.y, a.y);
			seg.high.x = std::max(seg.high.x, a.x);
			seg.high.y = std::max(seg.high.y, a.y);
		}
		p = end;
		if (Norm(seg.high - seg.low) == 0) continue;
		auto flatten = [&](auto&& self, Curve const& v, double a, double b, int depth) -> void {
			if (++nodes > 1048576) throw std::invalid_argument("Subdivision budget");
			double chord = Norm(v[3] - v[0]);
			double upper = line ? chord : Norm(v[1] - v[0]) + Norm(v[2] - v[1]) + Norm(v[3] - v[2]);
			// Bound the difference from linear parameterization, even on a straight cubic.
			if (!line && (upper - chord > .02 * (b - a) / data.commands.size() ||
						  Norm(v[1] - Mix(v[0], v[3], 1. / 3)) > .01 || Norm(v[2] - Mix(v[0], v[3], 2. / 3)) > .01)) {
				if (depth >= 32) throw std::invalid_argument("Insufficient precision");
				auto [l, r] = Split(v, .5);
				double m = (a + b) * .5;
				self(self, l, a, m, depth + 1);
				self(self, r, m, b, depth + 1);
				return;
			}
			double length = (upper + chord) * .5;
			total += length;
			if (total > 1e9 || part.length + length <= part.length) throw std::invalid_argument("Length precision");
			part.length += length;
			part.intervals.push_back({.end = part.length, .t0 = a, .t1 = b, .segment = part.segments.size()});
		};
		if (measure_length) flatten(flatten, c, 0, 1, 0);
		part.segments.push_back(seg);
	}
}
Hit Path::Sample(Contour const& part, size_t i, double t, bool reverse) {
	auto const& s = part.segments[i];
	auto const& c = s.curve;
	if ((reverse ? t == 0 : t == 1) && (part.closed || (reverse ? i > 0 : i + 1 < part.segments.size()))) {
		auto n = part.segments.size();
		auto hit = Sample(part, (i + (reverse ? n - 1 : 1)) % n, reverse ? 1 : 0, reverse);
		return {.point = hit.point, .direction = hit.direction, .command = s.command, .parameter = t};
	}
	if (s.line) {
		auto v = c[3] - c[0];
		return {.point = Mix(c[0], c[3], t),
				.direction = v * ((reverse ? -1. : 1.) / Norm(v)),
				.command = s.command,
				.parameter = t};
	}
	auto [l, r] = Split(c, t);
	Point tangent{};
	bool backward = (reverse && t > 0) || t == 1;
	auto const& v = backward ? l : r;
	for (int k = 1; k <= 3; ++k) {
		tangent = backward ? v[3] - v[3 - k] : v[k] - v[0];
		if (Norm(tangent) > 1e-11) break;
	}
	double len = Norm(tangent);
	if (len > 0) tangent = tangent * ((reverse ? -1. : 1.) / len);
	return {.point = l[3], .direction = tangent, .command = s.command, .parameter = t};
}
Hit Path::At(size_t i, double distance, bool reverse, size_t *cursor) const {
	auto const& part = contours.at(i);
	double len = part.length;
	if (!len || !std::isfinite(distance)) throw std::invalid_argument("Invalid distance");
	if (part.closed) {
		distance = std::fmod(distance, len);
		if (distance < 0) distance += len;
	}
	else if (distance < 0 || distance > len)
		throw std::invalid_argument("Outside path");
	if (reverse) distance = len - distance;
	auto const& table = part.intervals;
	size_t j;
	if (cursor) {
		j = std::min(*cursor, table.size() - 1);
		while (j && table[j - 1].end >= distance) --j;
		while (table[j].end < distance) ++j;
		*cursor = j;
	}
	else
		j = std::ranges::lower_bound(table, distance, {}, &Interval::end) - table.begin();
	auto const& v = table[j];
	double from = j ? table[j - 1].end : 0;
	return Sample(part, v.segment, std::lerp(v.t0, v.t1, (distance - from) / (v.end - from)), reverse);
}
std::optional<Hit> Path::Project(Point anchor, Axis axis, bool reverse, std::optional<size_t> contour) const {
	Check(anchor);
	double best = std::numeric_limits<double>::infinity();
	std::vector<std::pair<double, Hit>> candidates;
	for (size_t k = 0; k < Count(); ++k) {
		if (contour && k != *contour) continue;
		auto const& part = contours[k];
		for (size_t i = 0; i < part.segments.size(); ++i) {
			auto const& s = part.segments[i];
			auto const& c = s.curve;
			Point delta{.x = std::clamp(anchor.x, s.low.x, s.high.x) - anchor.x,
						.y = std::clamp(anchor.y, s.low.y, s.high.y) - anchor.y};
			if ((axis == Axis::X && delta.x) || (axis == Axis::Y && delta.y) ||
				Dot(delta, delta) > (best + tie) * (best + tie))
				continue;
			auto coord = [axis](Point p) {
				return axis == Axis::X ? p.x : p.y;
			};
			bool fixed = axis != Axis::Nearest && coord(s.low) != coord(s.high);
			auto consider = [&](double t) {
				auto hit = Sample(part, i, t, reverse);
				if (axis != Axis::Nearest && std::abs(coord(hit.point - anchor)) > 1e-7) return;
				if (axis == Axis::X) hit.point.x = anchor.x;
				if (axis == Axis::Y) hit.point.y = anchor.y;
				auto offset = hit.point - anchor;
				double dist = std::sqrt(Dot(offset, offset));
				if (dist <= best + tie) {
					best = std::min(best, dist);
					candidates.emplace_back(dist, hit);
				}
			};
			if (s.line) {
				auto v = c[3] - c[0];
				double t = fixed ? coord(anchor - c[0]) / coord(v) : Dot(anchor - c[0], v) / Dot(v, v);
				consider(std::clamp(t, 0., 1.));
			}
			else {
				if (fixed) {
					auto power = PowerBasis(c, anchor);
					Polynomial poly{};

					for (int a = 0; a < 4; ++a) poly[a] = coord(power[a]);
					for (double t : Roots(poly, 3)) consider(t);
				}
				else {
					NearestCandidates(c, anchor, consider);
				}
			}
		}
	}
	if (reverse) std::ranges::reverse(candidates);
	for (auto const& [d, hit] : candidates)
		if (d <= best + tie) return hit;
	return {};
}
}
