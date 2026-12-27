#include "visual_tool_vector_clip_shared.h"

#include "geometry/drawing_ops.h"
#include "video_overlay_draw_context.h"
#include "video_overlay_helpers.h"
#include "visual_feature.h"

#include <libaegisub/util.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <ranges>
#include <stdexcept>

namespace aegisub::visual_vector_clip {
namespace {
bool FitsAfterTruncation(double value) {
	// Truncation toward zero accepts fractions just outside either integer limit.
	return value > std::numeric_limits<int>::min() - 1.0 && value < std::numeric_limits<int>::max() + 1.0;
}
}

bool IsIntegerEncodable(float coordinate) {
	return FitsAfterTruncation(coordinate);
}

using namespace agi::ass::drawing;
namespace {
Point ScriptPoint(Vector2D p) { return {.x = p.X(), .y = p.Y()}; }
Vector2D DisplayPoint(Point p) { return {static_cast<float>(p.x), static_cast<float>(p.y)}; }
PathCommand Command(SplineCurve const& curve) {
	if (curve.type == SplineCurve::POINT) return {.verb = PathVerb::MoveTo, .p1 = ScriptPoint(curve.p1)};
	if (curve.type == SplineCurve::LINE) return {.verb = PathVerb::LineTo, .p1 = ScriptPoint(curve.p2)};
	return {.verb = PathVerb::CubicTo, .p1 = ScriptPoint(curve.p2), .p2 = ScriptPoint(curve.p3), .p3 = ScriptPoint(curve.p4)};
}
}

std::optional<path_layout::Hit> HitSegment(agi::ass::drawing::PathData const& screen, Vector2D pointer, double radius) {
	if (screen.empty()) return {};
	auto hit = path_layout::Path::Nearest(screen, {.x = pointer.X(), .y = pointer.Y()});
	if (hit && std::hypot(hit->point.x - pointer.X(), hit->point.y - pointer.Y()) > radius) return {};
	return hit;
}

Point& Control(PathCommand& command, int point) {
	return point <= 1 ? command.p1 : point == 2 ? command.p2
												: command.p3;
}

bool CycleConstraint(PathData const& path, std::vector<drawing::Handle>& handles, Node key) {
	using drawing::Handle;
	auto [i, n] = key;
	if (n != 3 || i >= path.commands.size() || i + 1 >= path.commands.size() || path.commands[i].verb != PathVerb::CubicTo || path.commands[i + 1].verb != PathVerb::CubicTo) return false;
	if (handles.size() != path.commands.size()) handles.assign(path.commands.size(), Handle::Corner);
	auto& mode = handles[i];
	mode = mode == Handle::Corner ? Handle::Smooth : mode == Handle::Smooth ? Handle::Symmetric
																			: Handle::Corner;
	return true;
}

bool MoveNode(PathData& path, std::vector<drawing::Handle>& handles, Node key, Point target, bool release) {
	auto [i, n] = key;
	auto& cmd = path.commands.at(i);
	if (i && cmd.verb == PathVerb::CubicTo && (n == 1 || n == 2) && handles.size() == path.commands.size()) {
		auto node = n == 1 ? i - 1 : i;
		if (node + 1 < handles.size() && handles[node] != drawing::Handle::Corner && path.commands[node].verb == PathVerb::CubicTo && path.commands[node + 1].verb == PathVerb::CubicTo) {
			drawing::Layer layer(std::move(path));
			layer.handles = std::move(handles);
			layer.MoveHandle(node, n == 2, target, release);
			handles = std::move(layer.handles);
			path = std::move(layer.path);
			return true;
		}
	}
	Control(cmd, n) = target;
	return false;
}

static Point Endpoint(PathCommand const& command) {
	return command.verb == PathVerb::CubicTo ? command.p3 : command.p1;
}

// The clip renderer and hit tests use float segment math, including at ties.
// Derive one segment at a time instead of rebuilding a second editable path.
static SplineCurve Segment(PathData const& path, size_t i) {
	auto const& cmd = path.commands[i];
	if (cmd.verb == PathVerb::MoveTo) return SplineCurve(DisplayPoint(cmd.p1));
	if (!i) throw std::invalid_argument("Missing move");
	auto start = DisplayPoint(Endpoint(path.commands[i - 1]));
	if (cmd.verb == PathVerb::LineTo) return {start, DisplayPoint(cmd.p1)};
	if (cmd.verb == PathVerb::CubicTo) return {start, DisplayPoint(cmd.p1), DisplayPoint(cmd.p2), DisplayPoint(cmd.p3)};
	throw std::invalid_argument("Expected a line or cubic segment");
}
static auto Segments(PathData const& path) {
	return std::views::iota(size_t{}, path.commands.size()) | std::views::transform([&path](size_t i) { return Segment(path, i); });
}
bool SamePath(PathData const& left, PathData const& right) {
	return aegisub::drawing::SameCommands(left.commands, right.commands);
}
static auto HandleIndices(PathVerb verb) {
	int first = verb == PathVerb::MoveTo ? 0 : 1;
	int end = verb == PathVerb::Close ? first : verb == PathVerb::CubicTo ? 4
																		  : first + 1;
	return std::views::iota(first, end);
}
void AppendFeatures(PathData const& path, size_t i, std::vector<Feature>& result) {
	auto cmd = path.commands[i];
	for (int n : HandleIndices(cmd.verb))
		result.push_back({.curve_index = i, .point = n, .position = DisplayPoint(Control(cmd, n)), .square = cmd.verb == PathVerb::CubicTo && n < 3});
}
std::vector<Feature> MakeFeatures(PathData const& path) {
	std::vector<Feature> result;
	result.reserve(path.commands.size());
	for (size_t i = 0; i < path.commands.size(); ++i) AppendFeatures(path, i, result);
	return result;
}

NodeSelection BoxSelection(std::span<Feature const> features, Vector2D first, Vector2D second, NodeSelection initial) {
	for (auto const& f : features)
		if (InBox(first, second, f.position)) initial.emplace(f.curve_index, f.point);
	return initial;
}

NodeSelection ClickSelection(NodeSelection selected, Node key, bool additive, bool moved) {
	if (!moved && additive && selected.erase(key)) return selected;
	if (!additive && (!moved || !selected.contains(key))) selected.clear();
	selected.insert(key);
	return selected;
}

bool EditSegment(PathData& path, size_t index, double t, Mode mode) {
	auto& cmds = path.commands;
	if (!index || index >= cmds.size()) return false;
	auto& cmd = cmds[index];
	if (cmd.verb == PathVerb::MoveTo || cmds[index - 1].verb == PathVerb::Close) return false;
	bool closing = cmd.verb == PathVerb::Close;
	auto start = Endpoint(cmds[index - 1]);
	auto first = index;
	if (closing) {
		while (first && cmds[first].verb != PathVerb::MoveTo) --first;
		if (cmds[first].verb != PathVerb::MoveTo || first + 1 == index) return false;
	}
	auto end = closing ? cmds[first].p1 : Endpoint(cmd);
	auto at = [&](double u) { return Point{.x = std::lerp(start.x, end.x, u), .y = std::lerp(start.y, end.y, u)}; };
	if (mode == Mode::Convert) {
		if (cmd.verb == PathVerb::CubicTo)
			cmd = {.verb = PathVerb::LineTo, .p1 = end};
		else {
			PathCommand curve{.verb = PathVerb::CubicTo, .p1 = at(.25), .p2 = at(.75), .p3 = end};
			if (closing)
				cmds.insert(cmds.begin() + index, curve);
			else
				cmd = curve;
		}
	}
	else if (mode == Mode::Insert && t > 0 && t < 1) {
		if (closing)
			cmds.insert(cmds.begin() + index, PathCommand{.verb = PathVerb::LineTo, .p1 = at(t)});
		else
			path = aegisub::drawing::SplitSegment(std::move(path), index, t);
	}
	else
		return false;
	return true;
}

bool RemovePoint(PathData& path, size_t i, int point, bool refit) {
	auto& cmds = path.commands;
	if (i >= cmds.size()) return false;
	auto verb = cmds[i].verb;
	if (verb == PathVerb::MoveTo && point == 0) {
		if (i + 1 < cmds.size() && cmds[i + 1].verb != PathVerb::MoveTo && cmds[i + 1].verb != PathVerb::Close)
			cmds[i + 1] = {.verb = PathVerb::MoveTo, .p1 = Endpoint(cmds[i + 1])};
		else if (i + 1 < cmds.size() && cmds[i + 1].verb == PathVerb::Close)
			cmds.erase(cmds.begin() + i + 1);
	}
	else if (verb == PathVerb::CubicTo && point >= 1 && point <= 3) {
		if (point < 3) {
			cmds[i] = {.verb = PathVerb::LineTo, .p1 = cmds[i].p3};
			return true;
		}
		if (refit && i + 1 < cmds.size() && cmds[i + 1].verb == PathVerb::CubicTo) {
			aegisub::drawing::ReconnectCubics(path, i);
			return true;
		}
	}
	else if (verb != PathVerb::LineTo || point != 1)
		return false;
	cmds.erase(cmds.begin() + i);
	if (i < cmds.size() && cmds[i].verb == PathVerb::MoveTo) ++i;
	if (i && i < cmds.size() && cmds[i - 1].verb == PathVerb::MoveTo && cmds[i].verb == PathVerb::Close) cmds.erase(cmds.begin() + i);
	return true;
}

std::optional<std::size_t> HitTest(std::span<Feature const> features, Vector2D pointer, float radius) {
	std::optional<std::size_t> result;
	float best = radius * radius;
	for (std::size_t index = 0; index < features.size(); ++index) {
		if (radius > 0) {
			float distance = (features[index].position - pointer).SquareLen();
			if (distance <= best) {
				best = distance;
				result = index;
			}
			continue;
		}
		VisualDraggableFeature feature;
		feature.type = features[index].square ? DRAG_SMALL_SQUARE : DRAG_SMALL_CIRCLE;
		feature.pos = features[index].position;
		if (feature.IsMouseOver(pointer))
			result = index;
	}
	return result;
}

bool InBox(Vector2D first, Vector2D second, Vector2D point) {
	auto const minimum = first.Min(second);
	auto const maximum = first.Max(second);
	return point.X() >= minimum.X() && point.X() <= maximum.X() &&
		   point.Y() >= minimum.Y() && point.Y() <= maximum.Y();
}

std::optional<ClosestPoint> FindClosest(PathData const& path, Vector2D pointer) {
	ClosestPoint result;
	if (!spline_detail::FindClosestParametricPoint(Segments(path), pointer, result.curve_index, result.parameter, result.position, &result.closing))
		return {};
	return result;
}

std::string BuildClipValue(std::string_view drawing, int scale) {
	std::string result = "(";
	if (scale != 1)
		result += std::to_string(scale) + ",";
	result.reserve(result.size() + drawing.size() + 1);
	result += drawing;
	result += ')';
	return result;
}

bool IsEditableDrawing(std::string_view drawing, int scale, ClipDecoder *active) {
	if (active) {
		active->path.commands.clear();
		active->scale = scale;
	}
	std::array<float, 6> group;
	if (scale < 1 || scale > 31)
		return false;
	char command = 0;
	std::size_t count = 0;
	std::size_t group_size = 0;
	for (auto part : std::views::split(drawing, ' ')) {
		std::string_view const token(part.begin(), part.end());
		if (token.empty())
			continue;
		if (token.size() == 1 && (token[0] == 'm' || token[0] == 'l' || token[0] == 'b')) {
			if ((!command && token[0] != 'm') || (command && (count == 0 || count % group_size != 0)))
				return false;
			command = token[0];
			group_size = command == 'b' ? 6 : 2;
			count = 0;
		}
		else {
			double number = 0;
			if (!command || !agi::util::try_parse(token, &number) ||
				!FitsAfterTruncation(number) || !IsIntegerEncodable(static_cast<float>(number)))
				return false;
			if (active) {
				group[count % group_size] = static_cast<float>(number);
				if (count % group_size == group_size - 1)
					active->AppendAssGroup(command, group);
			}
			++count;
		}
	}
	return !command || (count != 0 && count % group_size == 0);
}

bool IsEncodable(PathData const& path, ClipCoordinates coordinates, int scale) {
	if (scale < 1 || scale > 31) return false;
	auto point_encodable = [&](Vector2D point) {
		if (!std::isfinite(point.X()) || !std::isfinite(point.Y())) return false;
		auto const script = coordinates.ToScript(point, scale);
		return IsIntegerEncodable(script.X()) && IsIntegerEncodable(script.Y());
	};
	for (size_t i = 0; i < path.commands.size(); ++i) {
		auto verb = path.commands[i].verb;
		if (verb != PathVerb::MoveTo && (!i || (verb != PathVerb::LineTo && verb != PathVerb::CubicTo))) return false;
		auto curve = Segment(path, i);
		if (!point_encodable(curve.p1))
			return false;
		if (curve.type != SplineCurve::POINT && !point_encodable(curve.p2))
			return false;
		if (curve.type == SplineCurve::BICUBIC) {
			if (!point_encodable(curve.p3) || !point_encodable(curve.p4))
				return false;
			float const length = (curve.p2 - curve.p1).Len() + (curve.p3 - curve.p2).Len() + (curve.p4 - curve.p3).Len();
			if (!std::isfinite(length) || static_cast<double>(length) > std::numeric_limits<int>::max())
				return false;
		}
	}
	return true;
}

bool Convert(PathData& path, ClosestPoint const& closest) {
	return !closest.closing && EditSegment(path, closest.curve_index, closest.parameter, Mode::Convert);
}

bool Insert(PathData& path, ClosestPoint const& closest) {
	auto& cmds = path.commands;
	if (closest.closing) {
		auto [first, last] = *closest.closing;
		if (first > last || last >= cmds.size() || cmds[first].verb != PathVerb::MoveTo ||
			(last + 1 < cmds.size() && cmds[last + 1].verb != PathVerb::MoveTo)) return false;
		auto p = DisplayPoint(Endpoint(cmds[last])) * (1 - closest.parameter) + DisplayPoint(cmds[first].p1) * closest.parameter;
		cmds.insert(cmds.begin() + last + 1, PathCommand{.verb = PathVerb::LineTo, .p1 = ScriptPoint(p)});
		return true;
	}
	auto i = closest.curve_index;
	if (i >= cmds.size()) return false;
	if (cmds[i].verb != PathVerb::MoveTo && closest.parameter > 0 && closest.parameter < 1)
		return EditSegment(path, i, closest.parameter, Mode::Insert);
	// Legacy clips also allow a split exactly at an endpoint or a move.
	auto [left, right] = Segment(path, i).Split(closest.parameter);
	cmds[i] = Command(left);
	cmds.insert(cmds.begin() + i + 1, Command(right));
	return true;
}

void AppendAt(PathData& path, size_t at, Mode mode, Point p) {
	auto& cmds = path.commands;
	if (at > cmds.size() || (mode != Mode::Move && mode != Mode::Line && mode != Mode::Bicubic)) throw std::invalid_argument("Invalid append mode");
	PathCommand next{.verb = PathVerb::MoveTo, .p1 = p};
	if (at && mode == Mode::Line) next.verb = PathVerb::LineTo;
	if (at && mode == Mode::Bicubic) {
		auto start = Endpoint(cmds[at - 1]);
		auto along = [&](double t) { return Point{.x = std::lerp(start.x, p.x, t), .y = std::lerp(start.y, p.y, t)}; };
		next = {.verb = PathVerb::CubicTo, .p1 = along(1. / 3), .p2 = along(2. / 3), .p3 = p};
	}
	cmds.insert(cmds.begin() + at, next);
}
void Append(PathData& path, Mode mode, Vector2D pointer) {
	AppendAt(path, path.commands.size(), mode, ScriptPoint(pointer));
}

void UpdateAppend(PathData& path, Mode mode, Vector2D pointer) {
	if (path.empty() || (mode != Mode::Line && mode != Mode::Bicubic)) throw std::invalid_argument("Vector clip update requires an appended segment");
	auto& cmd = path.commands.back();
	if (cmd.verb != PathVerb::CubicTo) {
		cmd.p1 = ScriptPoint(pointer);
		return;
	}
	auto prev = Segment(path, path.commands.size() - 2);
	auto start = prev.EndPoint();
	auto tangent = start - (prev.type == SplineCurve::BICUBIC ? prev.p3 : prev.p1);
	cmd.p1 = ScriptPoint(start + tangent.Unit() * ((pointer - start).Len() * .25F));
	cmd.p2 = ScriptPoint(start * .25F + pointer * .75F);
	cmd.p3 = ScriptPoint(pointer);
}

void BeginFreehand(PathData& path, Vector2D pointer) {
	path.commands.clear();
	Append(path, Mode::Move, pointer);
}

bool SampleFreehand(PathData& path, Point point, float distance_squared, FreehandSampling sampling, bool final) {
	// Clip sampling includes the exact 30/60 px boundary. Workbench sampling
	// starts strictly beyond 15 px. Both retain the last residual on release.
	bool const reached = sampling == FreehandSampling::Workbench ? distance_squared > 225.F : distance_squared >= (sampling == FreehandSampling::Clip ? 900.F : 3600.F);
	if (!reached && !(final && distance_squared > 0)) return false;
	AppendAt(path, path.commands.size(), Mode::Line, point);
	return true;
}
bool UpdateFreehand(PathData& path, Mode mode, Vector2D pointer, bool final) {
	if (path.empty() || (mode != Mode::Freehand && mode != Mode::FreehandSmooth)) throw std::invalid_argument("Vector clip freehand update requires an active path");
	auto& cmds = path.commands;
	float distance = (DisplayPoint(Endpoint(cmds.back())) - pointer).SquareLen();
	bool changed = SampleFreehand(path, ScriptPoint(pointer), distance, mode == Mode::Freehand ? FreehandSampling::Clip : FreehandSampling::SmoothClip, final);
	if (final && mode == Mode::FreehandSmooth && cmds.size() >= 3) {
		// Preserve the clip tool's length-weighted smoothing and wraparound.
		for (size_t i = 1; i < cmds.size(); ++i) {
			auto segment = Segment(path, i);
			segment.Smooth(DisplayPoint(Endpoint(cmds[i > 1 ? i - 2 : 0])), DisplayPoint(Endpoint(cmds[(i + 1) % cmds.size()])));
			cmds[i] = Command(segment);
		}
		return true;
	}
	return changed;
}

NodeSelection PendingAppendNodes(PathData const& path) {
	if (path.empty()) throw std::invalid_argument("Expected an appended segment");
	NodeSelection pending;
	for (int n : HandleIndices(path.commands.back().verb)) pending.emplace(path.commands.size() - 1, n);
	return pending;
}

std::optional<SnapGuide> SnapTarget(PathData const& path, Vector2D pointer, Vector2D scale, Vector2D size, SnapSettings settings, NodeSelection const& selected, std::optional<Point> anchor) {
	using drawing::SnapKind;
	if (settings.nodes) {
		for (size_t i = 0; i < path.commands.size(); ++i) {
			auto cmd = path.commands[i];
			for (int n : HandleIndices(cmd.verb)) {
				auto p = DisplayPoint(Control(cmd, n));
				if (!selected.contains({i, n}) && ((p - pointer) * scale).SquareLen() <= 25) return SnapGuide{.position = p, .kind = SnapKind::Node};
			}
		}
	}
	std::optional<size_t> moving;
	// Appending a cubic moves both generated handles with the endpoint.
	if (!selected.empty() && selected.begin()->first == selected.rbegin()->first) moving = selected.begin()->first;
	if (auto hit = drawing::SnapGeometry(path, ScriptPoint(pointer), ScriptPoint(scale), settings.geometry, moving, anchor)) return SnapGuide{.position = DisplayPoint(hit->point), .kind = hit->kind};
	auto axis = [&](float value, float extent, float pixels) {
		std::optional<float> best;
		float distance = 5;
		auto consider = [&](float v) {
			float delta = std::abs(value - v) * pixels;
			if (delta < distance) {
				best = v;
				distance = delta;
			}
		};
		if (settings.canvas) {
			consider(0);
			consider(extent / 2);
			consider(extent);
		}
		if (settings.grid) consider(std::round(value / 10) * 10);
		return best;
	};
	auto x = axis(pointer.X(), size.X(), scale.X()), y = axis(pointer.Y(), size.Y(), scale.Y());
	if (!x && !y) return {};
	return SnapGuide{.position = {x.value_or(pointer.X()), y.value_or(pointer.Y())}, .kind = SnapKind::Axis, .vertical = x.has_value(), .horizontal = y.has_value()};
}

void DrawSnap(VideoOverlayDrawContext& context, SnapGuide guide, Vector2D size, agi::Color colour, Vector2D origin) {
	using drawing::SnapKind;
	auto p = guide.position;
	context.SetLineColour(colour, .9f, 2);
	context.SetFillColour(colour, 0.f);
	switch (guide.kind) {
		case SnapKind::Axis:
			context.SetLineColour(colour, .7f, 1);
			if (guide.vertical) video_overlay_helpers::DrawDashedLine(context, {p.X(), origin.Y()}, {p.X(), origin.Y() + size.Y()}, 6);
			if (guide.horizontal) video_overlay_helpers::DrawDashedLine(context, {origin.X(), p.Y()}, {origin.X() + size.X(), p.Y()}, 6);
			break;
		case SnapKind::Node: context.DrawRectangle(p - 6, p + 6); break;
		case SnapKind::Intersection:
			context.DrawLine(p - 7, p + 7);
			context.DrawLine(p + Vector2D(-7, 7), p + Vector2D(7, -7));
			break;
		case SnapKind::Tangent: context.DrawLine(p + Vector2D(-9, 6), p + Vector2D(9, 6)); [[fallthrough]];
		case SnapKind::Extremum: context.DrawCircle(p, 6); break;
		case SnapKind::Inflection: context.DrawTriangle(p + Vector2D(0, -8), p + Vector2D(-7, 5), p + Vector2D(7, 5)); break;
	}
}

void DrawSelectionBox(VideoOverlayDrawContext& context, Vector2D start, Vector2D end) {
	auto first = start.Min(end);
	auto second = start.Max(end);
	video_overlay_helpers::DrawDashedLine(context, first, Vector2D(first.X(), second.Y()), 6);
	video_overlay_helpers::DrawDashedLine(context, Vector2D(first.X(), second.Y()), second, 6);
	video_overlay_helpers::DrawDashedLine(context, second, Vector2D(second.X(), first.Y()), 6);
	video_overlay_helpers::DrawDashedLine(context, Vector2D(second.X(), first.Y()), first, 6);
}

void DrawInsertMarker(VideoOverlayDrawContext& context, Vector2D position, agi::Color colour) {
	context.SetLineColour(colour, .5F, 1);
	context.SetFillColour(colour, 0.F);
	context.DrawCircle(position, 4);
}

void DrawHandles(VideoOverlayDrawContext& context, std::span<Feature const> features, agi::Color line_colour,
                 agi::Color highlight_primary, agi::Color highlight_secondary) {
	std::array<Vector2D, 64> centers;
	while (!features.empty()) {
		auto const& feature = features.front();
		auto const colour = feature.active ? highlight_primary : (feature.selected ? highlight_secondary : line_colour);
		context.SetFillColour(colour, .6F);
		context.SetLineColour(feature.square ? line_colour : colour, .5F, 1);
		if (feature.square) {
			context.DrawRectangle(feature.position - 3, feature.position + 3);
			features = features.subspan(1);
			continue;
		}
		size_t count = 0;
		for (auto const& next : features) {
			if (count == centers.size() || next.square || next.active != feature.active || next.selected != feature.selected) break;
			centers[count++] = next.position;
		}
		if (count == 1)
			context.DrawCircle(feature.position, 3);
		else
			context.DrawCircles(std::span(centers).first(count), 3);
		features = features.subspan(count);
	}
}

void DrawOverlay(VideoOverlayDrawContext& context, OverlayState const& state) {
	auto const& path = state.path;
	if (path.empty()) return;
	auto const spline = Segments(path);
	std::vector<int> starts, counts;
	std::vector<float> points;
	for (auto const& curve : spline) {
		if (curve.type == SplineCurve::POINT) {
			starts.push_back(static_cast<int>(points.size() / 2));
			counts.push_back(0);
		}
		counts.back() += curve.GetPoints(points);
	}
	context.SetLineColour(state.line_colour, .5F, 2);
	context.SetFillColour(agi::Color(0, 0, 0), state.shaded_alpha);
	context.DrawMultiPolygon(points, starts, counts, state.video_position, state.video_size, !state.inverse);

	if (state.mode == Mode::Drag && state.holding && state.pointer_valid)
		DrawSelectionBox(context, state.drag_start, state.pointer);

	bool const has_active = std::ranges::any_of(state.features,
												[](Feature const& feature) { return feature.active; });
	std::optional<ClosestPoint> closest;
	if (state.pointer_valid && (state.mode == Mode::Insert || (state.mode == Mode::Convert && !has_active && points.size() > 2)))
		closest = FindClosest(path, state.pointer);
	if (closest && !has_active && points.size() > 2) {
		std::vector<float> highlighted;
		if (closest->closing) {
			auto const first = spline[closest->closing->last].EndPoint();
			auto const last = spline[closest->closing->first].p1;
			highlighted = {first.X(), first.Y(), last.X(), last.Y()};
		}
		else if (closest->curve_index < spline.size()) {
			auto curve = spline[closest->curve_index];
			if (curve.type == SplineCurve::LINE) highlighted = {curve.p1.X(), curve.p1.Y()};
			if (curve.type != SplineCurve::POINT) curve.GetPoints(highlighted);
		}
		if (!highlighted.empty()) {
			context.SetLineColour(state.highlight_secondary, 1.F, 2);
			context.SetFillColour(state.highlight_secondary, 0.F);
			video_overlay_helpers::DrawLineStripFromFloatPoints(context, highlighted);
		}
	}

	context.SetLineColour(state.line_colour, .9F, 1);
	context.SetFillColour(state.line_colour, 0.F);
	for (auto const& curve : spline) {
		if (curve.type == SplineCurve::BICUBIC) {
			video_overlay_helpers::DrawDashedLine(context, curve.p1, curve.p2, 6);
			video_overlay_helpers::DrawDashedLine(context, curve.p3, curve.p4, 6);
		}
	}
	DrawHandles(context, state.features, state.line_colour, state.highlight_primary, state.highlight_secondary);
	if (state.pointer_valid && (state.mode == Mode::Line || state.mode == Mode::Bicubic)) {
		auto const start = std::ranges::find(std::views::reverse(path.commands), PathVerb::MoveTo, &PathCommand::verb);
		context.SetLineColour(state.line_colour, .9F, 1);
		context.SetFillColour(state.line_colour, 0.F);
		video_overlay_helpers::DrawDashedLine(context, state.pointer, DisplayPoint(start->p1), 6);
		video_overlay_helpers::DrawDashedLine(context, state.pointer, spline.back().EndPoint(), 6);
	}
	if (state.mode == Mode::Insert && closest) DrawInsertMarker(context, closest->position, state.line_colour);
}

}
