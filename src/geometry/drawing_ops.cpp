#include "drawing_ops.h"
#include "layout_path.h"
#include "include/utils/SkParsePath.h"
#include "include/core/SkString.h"
#include "include/core/SkContourMeasure.h"
#include <algorithm>
#include "include/core/SkRRect.h"
#include <numbers>
#include <libaegisub/ass/drawing.h>
#include "include/core/SkPathBuilder.h"
#include "include/core/SkMatrix.h"
#include "include/pathops/SkPathOps.h"
#include "src/core/SkStroke.h"
#include "src/core/SkGeometry.h"
#include "src/pathops/SkIntersections.h"
#include <cmath>
#include <optional>

namespace aegisub::drawing {
namespace {
using namespace agi::ass::drawing;

SkPath toSk(PathData const& path, Point origin) {
	auto pt = [origin](Point p) {
		double x = p.x - origin.x, y = p.y - origin.y;
		auto local = SkPoint::Make(static_cast<float>(x), static_cast<float>(y));
		// Reject input quantization beyond half an ASS D6 step before PathOps
		// can silently merge distant vertices or erase a narrow contour.
		if (std::abs(local.x() - x) > 1. / 128 || std::abs(local.y() - y) > 1. / 128)
			throw std::invalid_argument("Drawing coordinates exceed the precision budget");
		return local;
	};
	SkPathBuilder out;
	for (auto const& c : path.commands) {
		switch (c.verb) {
			case PathVerb::MoveTo: out.moveTo(pt(c.p1)); break;
			case PathVerb::LineTo: out.lineTo(pt(c.p1)); break;
			case PathVerb::QuadTo: out.quadTo(pt(c.p1), pt(c.p2)); break;
			case PathVerb::ConicTo: {
				auto w = static_cast<float>(c.weight);
				if (!(w > 0) || !std::isfinite(w)) {
					throw std::invalid_argument("Invalid drawing geometry");
				}
				out.conicTo(pt(c.p1), pt(c.p2), w);
				break;
			}
			case PathVerb::CubicTo: out.cubicTo(pt(c.p1), pt(c.p2), pt(c.p3)); break;
			case PathVerb::Close: out.close(); break;
		}
	}
	if (!out.isFinite()) {
		throw std::invalid_argument("Invalid drawing geometry");
	}
	return out.detach();
}

// Raw geometry only. PathData has no fill-rule field.
PathData fromSk(SkPath const& path, Point origin) {
	if (!path.isFinite()) throw std::invalid_argument("Nonfinite geometry");
	auto pt = [origin](SkPoint p) { return Point{.x = p.x() + origin.x, .y = p.y() + origin.y}; };
	PathData out;
	out.commands.reserve(path.verbs().size());
	auto iter = path.iter();
	while (auto rec = iter.next()) {
		auto p = rec->fPoints;
		switch (rec->fVerb) {
			case SkPathVerb::kMove: out.commands.push_back({.verb = PathVerb::MoveTo, .p1 = pt(p[0])}); break;
			case SkPathVerb::kLine: out.commands.push_back({.verb = PathVerb::LineTo, .p1 = pt(p[1])}); break;
			case SkPathVerb::kQuad: out.commands.push_back({.verb = PathVerb::QuadTo, .p1 = pt(p[1]), .p2 = pt(p[2])}); break;
			case SkPathVerb::kConic: out.commands.push_back({.verb = PathVerb::ConicTo, .p1 = pt(p[1]), .p2 = pt(p[2]), .weight = rec->conicWeight()}); break;
			case SkPathVerb::kCubic: out.commands.push_back({.verb = PathVerb::CubicTo, .p1 = pt(p[1]), .p2 = pt(p[2]), .p3 = pt(p[3])}); break;
			case SkPathVerb::kClose: out.commands.push_back({.verb = PathVerb::Close}); break;
		}
	}
	return out;
}

// Only for resolved, non-crossing contours from PathOps.
PathData filled(std::optional<SkPath> const& result, Point origin) {
	if (!result || result->isInverseFillType()) {
		throw std::invalid_argument("Invalid drawing geometry");
	}
	// AsWinding sums endpoint chords. Include interior vertices even on curves
	// monotone in both axes. A cubic can cross its chord at the midpoint,
	// so use two interior points. Keep the exact curve segments, not a polyline.
	if (result->getFillType() != SkPathFillType::kEvenOdd || std::ranges::count(result->verbs(), SkPathVerb::kMove) < 2) return fromSk(*result, origin);
	SkPathBuilder contours;
	contours.setFillType(SkPathFillType::kEvenOdd);
	auto iter = result->iter();
	while (auto rec = iter.next()) {
		auto p = rec->fPoints;
		SkPoint parts[10];
		switch (rec->fVerb) {
			case SkPathVerb::kMove: contours.moveTo(p[0]); break;
			case SkPathVerb::kLine: contours.lineTo(p[1]); break;
			case SkPathVerb::kQuad: {
				SkChopQuadAtHalf(p.data(), parts);
				contours.quadTo(parts[1], parts[2]).quadTo(parts[3], parts[4]);
				break;
			}
			case SkPathVerb::kConic: {
				SkConic halves[2];
				SkConic arc(p.data(), rec->conicWeight());
				if (!arc.chopAt(.5f, halves)) throw std::invalid_argument("Invalid conic subdivision");
				for (auto const& half : halves) contours.conicTo(half.fPts[1], half.fPts[2], half.fW);
				break;
			}
			case SkPathVerb::kCubic: {
				SkChopCubicAt(p.data(), parts, 1.f / 3, 2.f / 3);
				for (int i = 0; i < 3; ++i) contours.cubicTo(parts[3 * i + 1], parts[3 * i + 2], parts[3 * i + 3]);
				break;
			}
			case SkPathVerb::kClose: contours.close(); break;
		}
	}
	auto path = contours.detach();
	auto winding = AsWinding(path);
	if (!winding) {
		// AsWinding tests containment with a horizontal ray from the leftmost
		// edge. A ray through a nearly coincident vertex can count it twice.
		// Swap axes for an independent ray without perturbing any coordinates.
		auto const swap = SkMatrix::MakeAll(0, 1, 0, 1, 0, 0, 0, 0, 1);
		winding = AsWinding(path.makeTransform(swap));
		if (winding) winding = winding->makeTransform(swap);
	}
	if (!winding) {
		throw std::invalid_argument("Invalid drawing geometry");
	}
	return fromSk(*winding, origin);
}
Point Origin(PathData const& p) { return p.empty() ? Point{} : p.commands.front().p1; }
}
PathData ParseSvgPath(std::string const& text) {
	if (text.find(char{}) != std::string::npos) throw std::invalid_argument("Embedded null in SVG path");
	auto p = SkParsePath::FromSVGString(text.c_str());
	if (!p) throw std::invalid_argument("Invalid SVG path");
	return fromSk(*p, {});
}
std::string WriteSvgPath(PathData const& p) { return SkParsePath::ToSVGString(toSk(p, {})).c_str(); }
PathData SimplifyFill(PathData const& p, bool even_odd) {
	auto o = Origin(p);
	auto path = toSk(p, o);
	if (even_odd) path.setFillType(SkPathFillType::kEvenOdd);
	return filled(Simplify(path), o);
}
PathData Combine(std::vector<PathData> const& paths, Operation operation) {
	if (paths.empty()) throw std::invalid_argument("No operands");
	return Combine(paths, std::vector<Operation>(paths.size() - 1, operation));
}
static PathData ResolveGroup(std::span<SkPath const> paths, std::span<Operation const> operations, Point origin) {
	static constexpr std::array ops{kUnion_SkPathOp, kDifference_SkPathOp, kIntersect_SkPathOp, kXOR_SkPathOp};
	auto op = [&](size_t i) { return ops.at(static_cast<size_t>(operations[i - 1])); };
	if (paths.size() == 2) return filled(Op(paths[0], paths[1], op(1)), origin);
	// Re-intersecting a complex boundary after each subtraction can lose tiny
	// segments. Disjoint winding masks form their union without resolving any
	// intersections, regardless of their individual contour orientations.
	if (paths.size() > 2 && std::ranges::all_of(operations, [](Operation value) { return value == Operation::Difference; })) {
		auto cutters = paths.subspan(1);
		bool separate = true;
		for (size_t i = 1; separate && i < cutters.size(); ++i) {
			auto bounds = cutters[i].getBounds();
			separate = std::ranges::none_of(cutters.first(i), [&](SkPath const& prior) {
				auto b = prior.getBounds();
				return bounds.left() <= b.right() && bounds.right() >= b.left() && bounds.top() <= b.bottom() && bounds.bottom() >= b.top();
			});
		}
		if (separate) {
			SkPathBuilder mask;
			for (auto const& cutter : cutters) mask.addPath(cutter);
			return filled(Op(paths.front(), mask.detach(), kDifference_SkPathOp), origin);
		}
	}
	SkOpBuilder builder;
	for (size_t i = 0; i < paths.size(); ++i) builder.add(paths[i], i ? op(i) : kUnion_SkPathOp);
	return filled(builder.resolve(), origin);
}
PathData Combine(std::vector<PathData> const& paths, std::span<Operation const> operations) {
	if (paths.empty() || operations.size() != paths.size() - 1) throw std::invalid_argument("Invalid operation count");
	auto o = Origin(paths.front());
	std::vector<SkPath> inputs;
	inputs.reserve(paths.size());
	for (auto const& p : paths) inputs.push_back(toSk(p, o));
	return ResolveGroup(inputs, operations, o);
}

struct LiveGroup::State {
	Point origin;
	std::vector<PathData> operands;
	std::vector<SkPath> inputs;
	std::vector<Operation> operations;
	std::optional<PathData> result;
};
LiveGroup::LiveGroup() : state(std::make_unique<State>()) {}
LiveGroup::~LiveGroup() = default;
PathData LiveGroup::Evaluate(PathData const& contours, std::span<Operation const> operations) {
	using namespace agi::ass::drawing;
	auto const& cmds = contours.commands;
	if (operations.empty() || cmds.empty() || cmds.front().verb != PathVerb::MoveTo) throw std::invalid_argument("Invalid group operations");
	auto& s = *state;
	auto origin = Origin(contours);
	if (!SamePoint(s.origin, origin, 0) || !std::ranges::equal(operations, s.operations)) {
		s = {};
		s.origin = origin;
		s.operations.assign(operations.begin(), operations.end());
		s.operands.resize(operations.size() + 1);
		s.inputs.resize(s.operands.size());
	}
	auto first = cmds.begin();
	for (size_t i = 0; i < s.operands.size(); ++i) {
		if (first == cmds.end()) throw std::invalid_argument("Invalid group operations");
		auto last = std::find_if(first + 1, cmds.end(), [](auto const& c) { return c.verb == PathVerb::MoveTo; });
		if (!SameCommands(std::span(first, last), s.operands[i].commands)) {
			s.result.reset();
			PathData next;
			next.commands.assign(first, last);
			s.inputs[i] = toSk(next, origin);
			s.operands[i] = std::move(next);
		}
		first = last;
	}
	if (first != cmds.end()) throw std::invalid_argument("Invalid group operations");
	if (!s.result) s.result = ResolveGroup(s.inputs, operations, origin);
	return *s.result;
}
PathData Stroke(PathData const& p, double width, int cap, int join) {
	auto w = static_cast<float>(width);
	if (!(w > 0) || !std::isfinite(w) || cap < 0 || cap > 2 || join < 0 || join > 2) throw std::invalid_argument("Invalid stroke parameters");
	auto o = Origin(p);
	SkStroke stroke;
	stroke.setWidth(w);
	stroke.setCap(static_cast<SkPaint::Cap>(cap));
	stroke.setJoin(static_cast<SkPaint::Join>(join));
	SkPathBuilder band;
	stroke.strokePath(toSk(p, o), &band);
	return fromSk(band.detach(), o);
}
PathData Offset(PathData const& p, double distance) {
	if (distance == 0) return p;
	using agi::ass::drawing::PathVerb;
	if (!std::isfinite(distance)) throw std::invalid_argument("Invalid offset");
	PathData open, closed;
	for (auto first = p.commands.begin(); first != p.commands.end();) {
		auto last = std::find_if(first + 1, p.commands.end(), [](auto const& cmd) { return cmd.verb == PathVerb::MoveTo; });
		auto& part = (last - 1)->verb == PathVerb::Close ? closed : open;
		part.commands.insert(part.commands.end(), first, last);
		first = last;
	}
	// An open centerline has zero interior. Dilation creates a band and erosion removes it.
	PathData area;
	if (!closed.empty()) {
		area = SimplifyFill(closed, false);
		// An oversized stroke can fold back across a curved contour. No disk
		// of the erosion radius fits once either dimension is exhausted.
		if (distance < 0) {
			agi::ass::drawing::Rect bounds;
			if (!TryGetBounds(area, bounds) || std::min(bounds.width, bounds.height) <= -2 * distance) return {};
		}
		if (!area.empty()) area = Combine({area, Stroke(area, 2 * std::abs(distance))}, distance < 0 ? Operation::Difference : Operation::Union);
	}
	if (distance < 0 || open.empty()) return area;
	auto band = SimplifyFill(Stroke(open, 2 * distance, 1, 1), false);
	return area.empty() ? band : Combine({area, band}, Operation::Union);
}
PathData MakeShape(Shape const& s) {
	auto rect = SkRect::MakeWH(static_cast<float>(s.width), static_cast<float>(s.height));
	if (rect.isEmpty() || !rect.isFinite()) throw std::invalid_argument("Invalid shape dimensions");
	SkPathBuilder b;
	if (s.kind == ShapeKind::Ellipse)
		b.addOval(rect);
	else if (s.kind == ShapeKind::Rectangle) {
		SkVector radii[4];
		for (size_t i = 0; i < 4; ++i) {
			auto r = s.radii[i];
			if (!(r.x >= 0 && r.y >= 0) || !std::isfinite(r.x + r.y)) throw std::invalid_argument("Invalid radius");
			radii[i] = {.fX = static_cast<float>(r.x), .fY = static_cast<float>(r.y)};
		}
		auto rr = SkRRect::MakeRectRadii(rect, radii);
		if (rr.isRect())
			b.addRect(rect);
		else
			b.addRRect(rr);
	}
	else {
		bool star = s.kind == ShapeKind::Star;
		int n = s.kind == ShapeKind::Triangle ? 3 : s.sides;
		if (n < 3 || n > 1024) throw std::invalid_argument("Invalid polygon");
		if (star) n *= 2;
		for (int i = 0; i < n; ++i) {
			double angle = 2 * std::numbers::pi * i / n;
			double radius = star && i % 2 ? .25 : .5;
			SkPoint p{.fX = static_cast<float>(s.width * (.5 + radius * std::sin(angle))), .fY = static_cast<float>(s.height * (.5 - radius * std::cos(angle)))};
			if (i)
				b.lineTo(p);
			else
				b.moveTo(p);
		}
		b.close();
	}
	return fromSk(b.detach(), {});
}
PathData ReverseContour(PathData path, size_t contour) {
	using namespace agi::ass::drawing;
	auto& commands = path.commands;
	auto first = commands.begin();
	while (first != commands.end() && !(first->verb == PathVerb::MoveTo && contour-- == 0)) ++first;
	if (first == commands.end()) throw std::invalid_argument("Missing contour");
	auto end = std::find_if(first + 1, commands.end(), [](auto const& c) { return c.verb == PathVerb::MoveTo; });
	bool closed = (end - 1)->verb == PathVerb::Close;
	auto last = end - closed;
	Point start = first->p1;
	for (auto it = first + 1; it != last; ++it) {
		if (it->verb == PathVerb::CubicTo) std::swap(it->p1, it->p2);
		auto& endpoint = it->verb == PathVerb::CubicTo ? it->p3 : it->verb == PathVerb::LineTo ? it->p1
																							   : it->p2;
		std::swap(start, endpoint);
	}
	std::reverse(first + 1, last);
	if (!closed)
		first->p1 = start;
	else if (!SamePoint(first->p1, start, 0)) {
		// Keep the authored start. The old implicit edge is now the first line.
		if ((last - 1)->verb == PathVerb::LineTo) {
			std::move_backward(first + 1, last - 1, last);
			*(first + 1) = {.verb = PathVerb::LineTo, .p1 = start};
		}
		else
			commands.insert(first + 1, PathCommand{.verb = PathVerb::LineTo, .p1 = start});
	}
	return path;
}

PathData RoundCorners(PathData const& path, double radius) {
	using agi::ass::drawing::PathVerb;
	if (!std::isfinite(radius) || radius < 0) throw std::invalid_argument("Invalid radius");
	if (!radius) return path;
	auto origin = Origin(path);
	auto local = [&](Point p) { return SkPoint::Make(static_cast<float>(p.x - origin.x), static_cast<float>(p.y - origin.y)); };
	SkPathBuilder builder;
	auto const& cmds = path.commands;
	for (size_t first = 0, end; first < cmds.size(); first = end) {
		if (cmds[first].verb != PathVerb::MoveTo) throw std::invalid_argument("Expected a contour");
		end = first + 1;
		while (end < cmds.size() && cmds[end].verb == PathVerb::LineTo) ++end;
		bool closed = end < cmds.size() && cmds[end].verb == PathVerb::Close;
		size_t n = end - first;
		if (closed) ++end;
		if (n < 3) throw std::invalid_argument("Expected a polyline");
		auto at = [&](size_t i) { return cmds[first + i % n].p1; };
		Point start = at(0);
		if (closed) start = {.x = (start.x + at(n - 1).x) / 2, .y = (start.y + at(n - 1).y) / 2};
		builder.moveTo(local(start));
		for (size_t i = closed ? 0 : 1; i < (closed ? n : n - 1); ++i) {
			auto a = at(i + n - 1), b = at(i), c = at(i + 1);
			double ux = a.x - b.x, uy = a.y - b.y, vx = c.x - b.x, vy = c.y - b.y;
			double left = std::hypot(ux, uy), right = std::hypot(vx, vy);
			if (!(left > 0 && right > 0)) throw std::invalid_argument("Zero length edge");
			// Each endpoint can consume at most half the shared edge.
			double angle = std::atan2(std::abs(ux * vy - uy * vx), ux * vx + uy * vy);
			double limit = .5 * std::min(left, right) * std::tan(angle / 2);
			builder.arcTo(local(b), local(c), static_cast<float>(std::min(radius, limit)));
		}
		if (closed)
			builder.close();
		else
			builder.lineTo(local(at(n - 1)));
	}
	return fromSk(builder.detach(), origin);
}

PathData ExtractSegment(PathData const& path, size_t contour, double start, double end) {
	if (!(start >= 0 && start < end && std::isfinite(end))) throw std::invalid_argument("Invalid interval");
	auto origin = Origin(path);
	SkContourMeasureIter iter(toSk(path, origin), false);
	auto measure = iter.next();
	while (measure && contour--) measure = iter.next();
	SkPathBuilder result;
	if (!measure || !measure->getSegment(static_cast<float>(start), static_cast<float>(end), &result, true)) throw std::invalid_argument("Missing segment");
	return fromSk(result.detach(), origin);
}

static PathData LowerCurves(PathData const& path, double& error) {
	using namespace agi::ass::drawing;
	PathData result;
	error = 0;
	auto append = [&](PathCommand const& cmd) {
		if (result.commands.size() >= 8192) throw std::invalid_argument("Too many editable segments");
		result.commands.push_back(cmd);
	};
	auto mix = [](Point a, Point b, double t) { return Point{.x = std::lerp(a.x, b.x, t), .y = std::lerp(a.y, b.y, t)}; };
	auto lower = [&](auto&& self, Point a, Point control, Point b, double weight, int depth) -> void {
		if (!(weight > 0) || !std::isfinite(weight)) throw std::invalid_argument("Invalid conic weight");
		// The rational and ordinary quadratic differ by 2t(1-t)(w-1)(control-Q(t))/denominator.
		// Q lies inside the control triangle and the denominator is at least min(1,w).
		auto distance = [&](Point p) { return std::hypot(p.x - control.x, p.y - control.y); };
		double bound = .5 * std::abs(weight - 1) / std::min(1., weight) * std::max(distance(a), distance(b));
		if (bound > 1. / 128) {
			if (depth >= 16) throw std::invalid_argument("Conic approximation exceeds the editing budget");
			auto l = mix(a, control, weight / (1 + weight));
			auto r = mix(b, control, weight / (1 + weight));
			auto mid = mix(l, r, .5);
			double w = std::sqrt((1 + weight) / 2);
			self(self, a, l, mid, w, depth + 1);
			self(self, mid, r, b, w, depth + 1);
			return;
		}
		error = std::max(error, bound);
		append({.verb = PathVerb::CubicTo, .p1 = mix(a, control, 2. / 3), .p2 = mix(b, control, 2. / 3), .p3 = b});
	};
	Point current{};
	for (auto const& cmd : path.commands) {
		if (cmd.verb == PathVerb::QuadTo || cmd.verb == PathVerb::ConicTo) {
			lower(lower, current, cmd.p1, cmd.p2, cmd.verb == PathVerb::QuadTo ? 1 : cmd.weight, 0);
			current = cmd.p2;
		}
		else {
			append(cmd);
			current = cmd.verb == PathVerb::CubicTo ? cmd.p3 : cmd.p1;
		}
	}
	return result;
}

PathData EditablePath(PathData const& path, double& error) {
	auto result = LowerCurves(path, error);
	path_layout::Path validate(result);
	return result;
}

ReferenceCopy CopyReference(PathData const& path, size_t preferred_contour) {
	ReferenceCopy copy;
	copy.path = LowerCurves(path, copy.error);
	path_layout::Path layout(copy.path);
	if (preferred_contour < layout.Count() && layout.Length(preferred_contour)) copy.contour = preferred_contour;
	while (copy.contour < layout.Count() && !layout.Length(copy.contour)) ++copy.contour;
	if (copy.contour == layout.Count()) throw std::invalid_argument("No usable path segment");
	return copy;
}

PathData SimplifyPolyline(PathData const& path, double tolerance) {
	using namespace agi::ass::drawing;
	if (!(tolerance >= 0) || !std::isfinite(tolerance) || path.commands.size() > 8192) throw std::invalid_argument("Invalid polyline or tolerance");
	auto const& cmds = path.commands;
	PathData result;
	for (size_t first = 0, end; first < cmds.size(); first = end) {
		if (cmds[first].verb != PathVerb::MoveTo) throw std::invalid_argument("Expected a polyline");
		end = first + 1;
		while (end < cmds.size() && cmds[end].verb == PathVerb::LineTo) ++end;
		bool closed = end < cmds.size() && cmds[end].verb == PathVerb::Close;
		auto last = end - 1;
		if (closed && last > first && SamePoint(cmds[first].p1, cmds[last].p1, 0)) --last;
		// Iterative Douglas-Peucker. Keep the authored start and the explicit end of the closing edge.
		std::vector<size_t> pending{last};
		size_t begin = first;
		auto offset = result.commands.size();
		result.commands.push_back(cmds[first]);
		while (!pending.empty()) {
			size_t stop = pending.back();
			auto a = cmds[begin].p1, b = cmds[stop].p1;
			double dx = b.x - a.x, dy = b.y - a.y, length2 = dx * dx + dy * dy;
			double maximum = tolerance;
			size_t split = begin;
			for (size_t i = begin + 1; i < stop; ++i) {
				auto p = cmds[i].p1;
				double x = p.x - a.x, y = p.y - a.y;
				double t = length2 ? std::clamp((x * dx + y * dy) / length2, 0., 1.) : 0;
				double distance = std::hypot(x - t * dx, y - t * dy);
				if (distance > maximum) {
					maximum = distance;
					split = i;
				}
			}
			if (split != begin) {
				pending.push_back(split);
				continue;
			}
			if (stop != begin) result.commands.push_back(cmds[stop]);
			begin = stop;
			pending.pop_back();
		}
		if (closed) {
			if (result.commands.size() - offset < 3) throw std::invalid_argument("Simplification collapsed a contour");
			result.commands.push_back(cmds[end++]);
		}
	}
	return result;
}
PathData SmoothPolyline(PathData const& path, double tension) {
	using namespace agi::ass::drawing;
	if (!(tension > 0) || !std::isfinite(tension)) throw std::invalid_argument("Invalid smoothing tension");
	auto result = path;
	auto const& cmds = path.commands;
	for (size_t i = 0; i < cmds.size(); ++i) {
		if (cmds[i].verb == PathVerb::MoveTo) continue;
		if (!i || cmds[i].verb != PathVerb::LineTo) throw std::invalid_argument("Expected open polylines");
		auto p = cmds[i - 1].p1, q = cmds[i].p1;
		auto prev = i > 1 && cmds[i - 1].verb == PathVerb::LineTo ? cmds[i - 2].p1 : p;
		auto next = i + 1 < cmds.size() && cmds[i + 1].verb == PathVerb::LineTo ? cmds[i + 1].p1 : q;
		result.commands[i] = {.verb = PathVerb::CubicTo, .p1 = {.x = p.x + (q.x - prev.x) / tension, .y = p.y + (q.y - prev.y) / tension}, .p2 = {.x = q.x - (next.x - p.x) / tension, .y = q.y - (next.y - p.y) / tension}, .p3 = q};
	}
	return result;
}
void ReconnectCubics(PathData& path, size_t node) {
	using namespace agi::ass::drawing;
	auto& cmds = path.commands;
	if (!node || node >= cmds.size() || node + 1 == cmds.size() || cmds[node].verb != PathVerb::CubicTo || cmds[node + 1].verb != PathVerb::CubicTo) throw std::invalid_argument("Expected adjoining cubics");
	auto const& prev = cmds[node - 1];
	auto start = prev.verb == PathVerb::CubicTo ? prev.p3 : prev.verb == PathVerb::LineTo || prev.verb == PathVerb::MoveTo ? prev.p1
																														   : prev.p2;
	auto const& a = cmds[node];
	auto& b = cmds[node + 1];
	auto length = [](Point p, Point q) { return std::hypot(q.x - p.x, q.y - p.y); };
	auto extend = [](Point p, Point q, double scale) { return Point{.x = std::lerp(p.x, q.x, scale), .y = std::lerp(p.y, q.y, scale)}; };
	// At a split the adjacent tangent lengths are proportional to the original parameter intervals.
	double left = length(a.p2, a.p3), right = length(b.p1, a.p3);
	if (left > 0 && right > 0) {
		double t = left / (left + right);
		path_layout::Curve original{start, extend(start, a.p1, 1 / t), extend(b.p3, b.p2, 1 / (1 - t)), b.p3};
		auto [l, r] = path_layout::Split(original, t);
		if (SamePoint(l[2], a.p2) && SamePoint(l[3], a.p3) && SamePoint(r[1], b.p1)) {
			b.p1 = original[1];
			b.p2 = original[2];
			cmds.erase(cmds.begin() + node);
			return;
		}
	}
	// For unrelated segments preserve the outer tangents and limit handle growth near a cusp.
	left = length(start, a.p3);
	right = length(a.p3, b.p3);
	b.p1 = extend(start, a.p1, left ? std::min(3., 1 + right / left) : 1.);
	b.p2 = extend(b.p3, b.p2, right ? std::min(3., 1 + left / right) : 1.);
	cmds.erase(cmds.begin() + node);
}
namespace {
// Work in display pixels relative to the pointer, even at large script origins.
struct SnapSegment {
	SkDCubic curve;
	bool cubic;
	[[nodiscard]] SkDLine Line() const { return {{curve[0], curve[3]}}; }
};

template <class Emit>
void TangentPoints(SkDCubic const& curve, SkDPoint anchor, Emit emit) {
	// F(t) = cross(B(t)-anchor, B'(t)). Split the quartic at the roots
	// of its cubic derivative so bisection also finds closely spaced tangents.
	auto d = curve[0] - anchor;
	auto c = curve[1] - curve[0];
	c *= 3.;
	auto b = curve[2] - curve[1];
	b *= 3.;
	b -= c;
	auto a = curve[3] - curve[0];
	a -= b;
	a -= c;
	auto cross = [](SkDVector u, SkDVector v) { return u.fX * v.fY - u.fY * v.fX; };
	double roots[3];
	int n = SkDCubic::RootsValidT(4 * cross(b, a), 6 * cross(c, a), 6 * cross(d, a) + 2 * cross(c, b), 2 * cross(d, b), roots);
	std::sort(roots, roots + n);
	auto f = [&](double t) { return cross(curve.ptAtT(t) - anchor, curve.dxdyAtT(t)); };
	double lo = 0;
	for (int i = 0; i <= n; ++i) {
		double hi = i == n ? 1 : roots[i];
		double left = f(lo), right = f(hi);
		if (left * right < 0) {
			for (int j = 0; j < 48; ++j) {
				double mid = (lo + hi) * .5;
				if (f(mid) * left > 0)
					lo = mid;
				else
					hi = mid;
			}
			emit((lo + hi) * .5);
		}
		if (i < n && std::abs(right) < 1e-8) emit(roots[i]);
		if (i < n) lo = roots[i];
	}
}
}

std::optional<SnapHit> SnapGeometry(PathData const& path, Point pointer, Point scale, SnapOptions options, std::optional<size_t> moving, std::optional<Point> anchor) {
	using namespace agi::ass::drawing;
	if (!(scale.x > 0 && scale.y > 0)) throw std::invalid_argument("Invalid snap scale");
	std::optional<SnapHit> best;
	double distance = 25;
	auto local = [&](Point p) { return SkDPoint{.fX = (p.x - pointer.x) * scale.x, .fY = (p.y - pointer.y) * scale.y}; };
	auto consider = [&](SkDPoint p, SnapKind kind) {
		double d = p.fX * p.fX + p.fY * p.fY;
		if (d < distance || (!best && d == distance)) {
			distance = d;
			best = SnapHit{.point = {.x = pointer.x + p.fX / scale.x, .y = pointer.y + p.fY / scale.y}, .kind = kind};
		}
	};
	// Never compare every pair in a dense imported drawing. Only keep local
	// control hulls and bound the number of intersection solves per event.
	std::vector<SnapSegment> nearby;
	int pairs = 128;
	auto visit = [&](size_t from, size_t to, bool cubic) {
		if (moving == from || moving == to) return;
		auto const& start = path.commands[from];
		auto const& end = path.commands[to];
		auto p = local(start.verb == PathVerb::CubicTo ? start.p3 : start.p1);
		auto q = local(cubic ? end.p3 : end.p1);
		if (!cubic && p.fX == q.fX && p.fY == q.fY) return;
		SnapSegment segment{};
		segment.cubic = cubic;
		auto& curve = segment.curve;
		curve[0] = p;
		curve[1] = cubic ? local(end.p1) : p;
		curve[2] = cubic ? local(end.p2) : q;
		curve[3] = q;
		for (auto axis : {&SkDPoint::fX, &SkDPoint::fY}) {
			auto [low, high] = std::minmax({p.*axis, curve[1].*axis, curve[2].*axis, q.*axis});
			if (low > 5 || high < -5) return;
		}
		if (cubic) {
			auto emit = [&](double t, SnapKind kind) {if(t>0 && t<1) consider(curve.ptAtT(t),kind); };
			double roots[2];
			if (options.extrema) {
				double coords[]{p.fX, p.fY, curve[1].fX, curve[1].fY, curve[2].fX, curve[2].fY, q.fX, q.fY};
				for (int axis : {0, 1}) {
					int count = SkDCubic::FindExtrema(coords + axis, roots);
					for (int i = 0; i < count; ++i) {
						double t = roots[i];
						double a = coords[axis] - 2 * coords[axis + 2] + coords[axis + 4];
						double b = coords[axis + 2] - 2 * coords[axis + 4] + coords[axis + 6];
						if (std::lerp(a, b, t) != 0) emit(t, SnapKind::Extremum);
					}
				}
			}
			if (options.inflections) {
				int count = curve.findInflections(roots);
				for (int i = 0; i < count; ++i) emit(roots[i], SnapKind::Inflection);
			}
			if (options.tangents && anchor) TangentPoints(curve, local(*anchor), [&](double t) { emit(t, SnapKind::Tangent); });
		}
		if (!options.intersections || !pairs) return;
		for (auto const& other : nearby) {
			SkIntersections hits;
			hits.allowNear(false);
			hits.setMax(cubic && other.cubic ? 9 : cubic || other.cubic ? 3
																		: 2);
			if (cubic && other.cubic)
				hits.intersect(curve, other.curve);
			else if (cubic)
				hits.intersect(curve, other.Line());
			else if (other.cubic)
				hits.intersect(other.curve, segment.Line());
			else
				hits.intersect(segment.Line(), other.Line());
			for (int i = 0; i < hits.used(); ++i)
				if (!hits.isCoincident(i) && hits[0][i] > 0 && hits[0][i] < 1 && hits[1][i] > 0 && hits[1][i] < 1) consider(hits.pt(i), SnapKind::Intersection);
			if (!--pairs) return;
		}
		nearby.push_back(segment);
	};
	size_t first = 0;
	for (size_t i = 0; i < path.commands.size(); ++i) {
		auto verb = path.commands[i].verb;
		if (verb == PathVerb::MoveTo)
			first = i;
		else if (!i || (verb != PathVerb::Close && verb != PathVerb::LineTo && verb != PathVerb::CubicTo))
			throw std::invalid_argument("Expected editable path");
		else if (verb == PathVerb::Close)
			visit(i - 1, first, false);
		else {
			visit(i - 1, i, verb == PathVerb::CubicTo);
			// A single line retraces itself, but a single cubic has a distinct closing chord.
			if (options.implicit_close && (i > first + 1 || verb == PathVerb::CubicTo) &&
				(i + 1 == path.commands.size() || path.commands[i + 1].verb == PathVerb::MoveTo))
				visit(i, first, false);
		}
	}
	return best;
}
PathData SplitSegment(PathData path, size_t index, double t) {
	using namespace agi::ass::drawing;
	if (!index || !(t > 0 && t < 1)) throw std::invalid_argument("Split requires an interior point");
	auto& c = path.commands.at(index);
	auto const& prev = path.commands[index - 1];
	auto start = prev.verb == PathVerb::CubicTo ? prev.p3 : prev.verb == PathVerb::QuadTo || prev.verb == PathVerb::ConicTo ? prev.p2
																															: prev.p1;
	auto left = c;
	if (c.verb == PathVerb::CubicTo) {
		auto [a, b] = path_layout::Split({start, c.p1, c.p2, c.p3}, t);
		left = {.verb = c.verb, .p1 = a[1], .p2 = a[2], .p3 = a[3]};
		c = {.verb = c.verb, .p1 = b[1], .p2 = b[2], .p3 = b[3]};
	}
	else if (c.verb == PathVerb::LineTo)
		left.p1 = {.x = std::lerp(start.x, c.p1.x, t), .y = std::lerp(start.y, c.p1.y, t)};
	else if (c.verb == PathVerb::QuadTo || c.verb == PathVerb::ConicTo) {
		// Homogeneous de Casteljau keeps the original rational arc at double precision.
		double w = c.verb == PathVerb::QuadTo ? 1 : c.weight;
		if (!(w > 0) || !std::isfinite(w)) throw std::invalid_argument("Invalid conic weight");
		auto mix = [t](Point a, Point b, double wb, double weight) {
			double u = t * wb / weight;
			return Point{.x = std::lerp(a.x, b.x, u), .y = std::lerp(a.y, b.y, u)};
		};
		double l = std::lerp(1., w, t), r = std::lerp(w, 1., t), m = std::lerp(l, r, t);
		left.p1 = mix(start, c.p1, w, l);
		c.p1 = mix(c.p1, c.p2, 1, r);
		left.p2 = mix(left.p1, c.p1, r, m);
		left.weight = l / std::sqrt(m);
		c.weight = r / std::sqrt(m);
	}
	else
		throw std::invalid_argument("Expected a segment");
	path.commands.insert(path.commands.begin() + index, left);
	return path;
}
}
