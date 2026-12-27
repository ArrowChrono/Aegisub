#include "document.h"
#include "geometry/layout_path.h"
#include <libaegisub/util.h>
#include <algorithm>
#include <format>
#include <cmath>
#include <stdexcept>
namespace aegisub::drawing {
using agi::ass::drawing::PathVerb;
Layer::Layer(PathData data) : path(std::move(data)), handles(path.commands.size(), Handle::Corner) {
	for (size_t i = 1; i + 1 < handles.size(); ++i) {
		auto const& a = path.commands[i];
		auto const& b = path.commands[i + 1];
		if (a.verb != PathVerb::CubicTo || b.verb != PathVerb::CubicTo) continue;
		Point u{.x = a.p3.x - a.p2.x, .y = a.p3.y - a.p2.y}, v{.x = b.p1.x - a.p3.x, .y = b.p1.y - a.p3.y};
		double l = std::hypot(u.x, u.y), r = std::hypot(v.x, v.y);
		if (l * r > 0 && u.x * v.x + u.y * v.y >= (1 - 1e-6) * l * r) handles[i] = std::abs(l - r) < 1e-4 * std::max(l, r) ? Handle::Symmetric : Handle::Smooth;
	}
}
void Layer::MoveHandle(size_t node, bool incoming, Point target, bool release) {
	auto& a = path.commands.at(node);
	auto& b = path.commands.at(node + 1);
	if (a.verb != PathVerb::CubicTo || b.verb != PathVerb::CubicTo) throw std::invalid_argument("Expected adjoining cubic segments");
	auto& mode = handles.at(node);
	if (release) mode = Handle::Corner;
	auto& other = incoming ? b.p1 : a.p2;
	(incoming ? a.p2 : b.p1) = target;
	if (mode == Handle::Corner) return;
	Point d{.x = a.p3.x - target.x, .y = a.p3.y - target.y};
	double length = std::hypot(d.x, d.y);
	if (!length && mode == Handle::Smooth) return;
	double scale = mode == Handle::Symmetric ? 1 : std::hypot(other.x - a.p3.x, other.y - a.p3.y) / length;
	other = {.x = a.p3.x + d.x * scale, .y = a.p3.y + d.y * scale};
}
Layer Layer::Group(PathData const& contours, Operation operation) {
	auto count = std::ranges::count(contours.commands, PathVerb::MoveTo, &agi::ass::drawing::PathCommand::verb);
	if (count < 2) throw std::invalid_argument("A group requires two contours");
	return Group(contours, std::vector<Operation>(count - 1, operation));
}
Layer Layer::Group(PathData const& contours, std::vector<Operation> operations) {
	Layer group(contours);
	group.operations = std::move(operations);
	PathData part;
	for (auto const& cmd : contours.commands) {
		if (cmd.verb == PathVerb::MoveTo && !part.empty()) {
			group.children.emplace_back(std::move(part));
			part = {};
		}
		part.commands.push_back(cmd);
	}
	if (group.children.empty() || group.children.size() != group.operations.size()) throw std::invalid_argument("Invalid group operations");
	group.children.emplace_back(std::move(part));
	return group;
}
PathData Layer::Evaluate() const {
	if (children.empty()) return shape ? MakeShape(*shape) : path;
	std::vector<PathData> paths;
	paths.reserve(children.size());
	for (auto const& child : children) paths.push_back(child.Evaluate());
	return Combine(paths, operations);
}
json::Object SavePreset(PathData const& path, std::optional<Shape> const& shape) {
	agi::ass::drawing::Rect b;
	if (!TryGetBounds(path, b)) throw std::invalid_argument("Empty preset");
	json::Object data;
	data["path"] = SerializeAssFilled(TransformPath(path, {.dx = -b.x, .dy = -b.y}));
	if (shape) {
		data["kind"] = static_cast<int>(shape->kind);
		data["sides"] = shape->sides;
		data["width"] = std::format("{}", shape->width);
		data["height"] = std::format("{}", shape->height);
		json::Array radii;
		for (auto p : shape->radii) {
			radii.emplace_back(std::format("{}", p.x));
			radii.emplace_back(std::format("{}", p.y));
		}
		data["radii"] = std::move(radii);
	}
	ReadPreset(data);
	return data;
}
Preset ReadPreset(json::Object const& entry) {
	auto imported = path_layout::Import(static_cast<json::String const&>(entry.at("path")), 1, true);
	if (imported.different || imported.data.empty()) throw std::invalid_argument("Invalid preset path");
	Preset result{.path = std::move(imported.data)};
	auto number = [](json::UnknownElement const& v) {
		double value;
		if (!agi::util::try_parse(static_cast<json::String const&>(v), &value) || !(value >= 0 && value <= 4194304)) throw std::invalid_argument("Invalid preset dimension");
		return value;
	};
	if (entry.contains("kind")) {
		auto kind = static_cast<json::Integer const&>(entry.at("kind")), sides = static_cast<json::Integer const&>(entry.at("sides"));
		auto const& radii = static_cast<json::Array const&>(entry.at("radii"));
		if (kind < 0 || kind > static_cast<int>(ShapeKind::Star) || sides < 3 || sides > 1024 || radii.size() != 8) throw std::invalid_argument("Invalid preset parameters");
		Shape s{.kind = static_cast<ShapeKind>(kind), .width = number(entry.at("width")), .height = number(entry.at("height")), .sides = static_cast<int>(sides)};
		for (size_t i = 0; i < 4; ++i) s.radii[i] = {.x = number(radii[i * 2]), .y = number(radii[i * 2 + 1])};
		if (!s.width || !s.height) throw std::invalid_argument("Empty preset dimensions");
		result.shape = s;
	}
	else if (entry.contains("radius")) {
		agi::ass::drawing::Rect b;
		if (!TryGetBounds(result.path, b)) throw std::invalid_argument("Empty rectangle");
		Shape s{.width = b.width, .height = b.height};
		double radius = number(entry.at("radius"));
		s.radii.fill({.x = radius, .y = radius});
		result.shape = s;
	}
	return result;
}
void DrawingDocument::Apply(LayersList layers) {
	auto snapshot = std::make_shared<LayersList const>(std::move(layers));
	history.resize(cursor + 1);
	history.push_back(std::move(snapshot));
	if (history.size() > 101)
		history.erase(history.begin());
	else
		++cursor;
}
bool DrawingDocument::Undo() {
	if (!cursor) return false;
	--cursor;
	return true;
}
bool DrawingDocument::Redo() {
	if (cursor + 1 == history.size()) return false;
	++cursor;
	return true;
}
}
