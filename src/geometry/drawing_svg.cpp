#include "drawing_svg.h"

#include <pugixml.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <iterator>
#include <map>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <utility>

namespace aegisub::drawing {
namespace {
using namespace agi::ass::drawing;
using Text = std::string_view;
using Node = pugi::xml_node;
using Matrix = Matrix3x2;

[[noreturn]] void Fail(Text message, Text detail = {}) {
	throw std::runtime_error("SVG: " + std::string(message) + (detail.empty() ? "" : " " + std::string(detail.substr(0, 80))));
}

std::string SvgNumber(double value) {
	std::array<char, 64> buffer{};
	auto [end, error] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
	if (error != std::errc{}) Fail("cannot format SVG number");
	return {buffer.data(), end};
}

void Spend(size_t& remaining, size_t amount, Text resource) {
	if (amount > remaining) Fail("budget exceeded for", resource);
	remaining -= amount;
}

void Check(double v) {
	if (!std::isfinite(v) || std::abs(v) > 33554431.984375) Fail("coordinate outside signed D6 range");
}

void CheckPath(PathData const& path, SvgLimits& budget) {
	Spend(budget.max_segments, path.commands.size(), "path segments");
	for (auto const& c : path.commands) {
		for (auto p : {c.p1, c.p2, c.p3}) {
			Check(p.x);
			Check(p.y);
		}
		if (c.verb == PathVerb::ConicTo) {
			if (!(c.weight > 0) || !std::isfinite(c.weight)) Fail("invalid conic weight");
			// Pinned Skia caps each conic at 2^5 quadratic subdivisions.
			Spend(budget.max_conics, 1, "conics");
		}
	}
}

Text Trim(Text s) {
	constexpr Text space = " \r\n\t";
	s.remove_suffix(s.size() - (s.find_last_not_of(space) + 1));
	return s.empty() ? s : s.substr(s.find_first_not_of(space));
}

Text Take(Text& s, char delimiter) {
	auto end = s.find(delimiter);
	auto value = Trim(s.substr(0, end));
	s = end == Text::npos ? Text{} : Trim(s.substr(end + 1));
	return value;
}

double Number(Text& s) {
	if (s.starts_with('+')) {
		s.remove_prefix(1);
		if (s.starts_with('-')) Fail("invalid number", s);
	}
	if (s.empty()) Fail("missing number");
	double v = 0;
	auto [end, error] = std::from_chars(s.data(), s.data() + s.size(), v);
	if (error != std::errc{}) Fail("expected number near", s);
	Check(v);
	s = Trim(s.substr(end - s.data()));
	return v;
}

double Length(Text s) {
	s = Trim(s);
	auto n = Number(s);
	if (!s.empty() && s != "px") Fail("unsupported length unit", s);
	return n;
}

double Attr(Node node, char const *name, double fallback = 0) {
	auto a = node.attribute(name);
	return a ? Length(a.value()) : fallback;
}

double Next(Text& s) {
	auto v = Number(s);
	if (s.starts_with(',')) {
		s = Trim(s.substr(1));
		if (s.empty()) Fail("trailing comma");
	}
	return v;
}

// Compose in SVG order: the local mapping acts first.
Matrix Compose(Matrix const& parent, Matrix const& local) {
	auto origin = TransformPoint({.x = local.dx, .y = local.dy}, parent);
	Matrix result{
		.m11 = parent.m11 * local.m11 + parent.m21 * local.m12,
		.m12 = parent.m12 * local.m11 + parent.m22 * local.m12,
		.m21 = parent.m11 * local.m21 + parent.m21 * local.m22,
		.m22 = parent.m12 * local.m21 + parent.m22 * local.m22,
		.dx = origin.x,
		.dy = origin.y,
	};
	for (double v : {result.m11, result.m12, result.m21, result.m22, result.dx, result.dy}) Check(v);
	return result;
}

Matrix Translate(double x, double y) { return {.dx = x, .dy = y}; }

Matrix ParseOperation(Text name, Text args) {
	std::array<double, 6> a{};
	size_t count = 0;
	while (!args.empty()) {
		if (count == a.size()) Fail("too many arguments for", name);
		a[count++] = Next(args);
	}
	if (name == "matrix" && count == 6) return {.m11 = a[0], .m12 = a[1], .m21 = a[2], .m22 = a[3], .dx = a[4], .dy = a[5]};
	if (name == "translate" && (count == 1 || count == 2)) return Translate(a[0], a[1]);
	if (name == "scale" && (count == 1 || count == 2)) return {.m11 = a[0], .m22 = count == 1 ? a[0] : a[1]};
	auto angle = a[0] * std::numbers::pi / 180;
	if (name == "rotate" && (count == 1 || count == 3)) {
		double c = std::cos(angle), s = std::sin(angle);
		return Compose(Translate(a[1], a[2]), Compose({.m11 = c, .m12 = s, .m21 = -s, .m22 = c}, Translate(-a[1], -a[2])));
	}
	if (name == "skewX" && count == 1) return {.m21 = std::tan(angle)};
	if (name == "skewY" && count == 1) return {.m12 = std::tan(angle)};
	Fail("invalid transform", name);
}

Matrix Transform(Matrix m, Text s) {
	s = Trim(s);
	while (!s.empty()) {
		auto name = Take(s, '(');
		if (s.find(')') == Text::npos) Fail("invalid transform", name);
		m = Compose(m, ParseOperation(name, Take(s, ')')));
		if (s.starts_with(',')) s = Trim(s.substr(1));
	}
	return m;
}

Matrix Viewport(Node node) {
	auto offset = Translate(Attr(node, "x"), Attr(node, "y"));
	Text box = Trim(node.attribute("viewBox").value());
	if (!node.attribute("viewBox")) {
		if (Attr(node, "width", 1) <= 0 || Attr(node, "height", 1) <= 0) Fail("invalid viewport dimensions");
		return offset;
	}
	double x = Next(box), y = Next(box), w = Next(box), h = Next(box);
	double width = Attr(node, "width", w), height = Attr(node, "height", h);
	if (!box.empty() || w <= 0 || h <= 0 || width <= 0 || height <= 0) Fail("invalid viewBox or viewport dimensions");
	double sx = width / w, sy = height / h;
	auto ratio = Trim(node.attribute("preserveAspectRatio").as_string("xMidYMid"));
	auto align = Take(ratio, ' ');
	if (align != "none") {
		auto factor = [](Text key) {
			if (key == "Min") return 0.;
			if (key == "Mid") return .5;
			if (key == "Max") return 1.;
			Fail("invalid viewBox alignment", key);
		};
		if (align.size() != 8 || align[0] != 'x' || align[4] != 'Y' || (!ratio.empty() && ratio != "meet" && ratio != "slice")) Fail("invalid preserveAspectRatio", align);
		sx = sy = ratio == "slice" ? std::max(sx, sy) : std::min(sx, sy);
		offset.dx += (width - w * sx) * factor(align.substr(1, 3));
		offset.dy += (height - h * sy) * factor(align.substr(5));
	}
	return Compose(offset, {.m11 = sx, .m22 = sy, .dx = -x * sx, .dy = -y * sy});
}

using Paint = std::optional<agi::Color>;

Paint ParsePaint(Text text) {
	if (text == "none") return {};
	if (text.starts_with('#') || text.starts_with("rgb(")) {
		if (auto color = agi::Color::ParseLiteral(std::string(text))) return color;
	}
	static std::map<Text, agi::Color> const colors = {
		{"black", {0, 0, 0}},
		{"white", {255, 255, 255}},
		{"red", {255, 0, 0}},
		{"green", {0, 128, 0}},
		{"blue", {0, 0, 255}},
		{"yellow", {255, 255, 0}},
		{"gray", {128, 128, 128}},
		{"silver", {192, 192, 192}},
		{"aqua", {0, 255, 255}},
		{"lime", {0, 255, 0}},
		{"fuchsia", {255, 0, 255}},
		{"purple", {128, 0, 128}},
		{"maroon", {128, 0, 0}},
		{"navy", {0, 0, 128}},
		{"olive", {128, 128, 0}},
		{"teal", {0, 128, 128}},
	};
	if (auto it = colors.find(text); it != colors.end()) return it->second;
	Fail("unsupported paint", text);
}

struct Style {
	Paint fill = agi::Color{}, stroke;
	double width = 1, fill_opacity = 1, stroke_opacity = 1, opacity = 1;
	int cap = 0, join = 0;
	bool even_odd = false;

	void Apply(Text name, Text value, bool group) {
		if (value == "inherit") return;
		if (name == "fill")
			fill = ParsePaint(value);
		else if (name == "stroke")
			stroke = ParsePaint(value);
		else if (name == "stroke-width") {
			width = Length(value);
			if (width < 0) Fail("negative stroke width");
		}
		else if (name == "fill-rule") {
			if (value != "evenodd" && value != "nonzero") Fail("invalid fill rule", value);
			even_odd = value == "evenodd";
		}
		else if (name == "stroke-linecap") {
			if (value == "butt")
				cap = 0;
			else if (value == "round")
				cap = 1;
			else if (value == "square")
				cap = 2;
			else
				Fail("invalid stroke-linecap", value);
		}
		else if (name == "stroke-linejoin") {
			if (value == "miter")
				join = 0;
			else if (value == "round")
				join = 1;
			else if (value == "bevel")
				join = 2;
			else
				Fail("invalid stroke-linejoin", value);
		}
		else if (name == "opacity" || name == "fill-opacity" || name == "stroke-opacity") {
			auto level = std::clamp(Length(value), 0., 1.);
			if (name == "fill-opacity")
				fill_opacity = level;
			else if (name == "stroke-opacity")
				stroke_opacity = level;
			else if (group)
				Fail("unsupported group opacity");
			else
				opacity = level;
		}
		else
			Fail("unsupported style property", name);
	}

	void Read(Node node, bool group) {
		for (auto name : {"fill", "stroke", "stroke-width", "stroke-linecap", "stroke-linejoin", "fill-rule", "opacity", "fill-opacity", "stroke-opacity"})
			if (auto a = node.attribute(name)) Apply(name, Trim(a.value()), group);
		Text css = node.attribute("style").value();
		while (!css.empty()) {
			auto declaration = Take(css, ';');
			if (declaration.empty()) continue;
			auto name = Take(declaration, ':');
			Apply(name, declaration, group);
		}
	}
};

PathData Primitive(Node node, Text tag, size_t remaining) {
	if (tag == "path") {
		auto d = Trim(node.attribute("d").value());
		return d.empty() ? PathData{} : ParseSvgPath(std::string(d));
	}
	if (tag == "line") return {{{.verb = PathVerb::MoveTo, .p1 = {.x = Attr(node, "x1"), .y = Attr(node, "y1")}}, {.verb = PathVerb::LineTo, .p1 = {.x = Attr(node, "x2"), .y = Attr(node, "y2")}}}};
	if (tag == "polyline" || tag == "polygon") {
		PathData path;
		auto s = Trim(node.attribute("points").value());
		while (!s.empty()) {
			Spend(remaining, 1, "points");
			path.commands.push_back({.verb = path.empty() ? PathVerb::MoveTo : PathVerb::LineTo, .p1 = {.x = Next(s), .y = Next(s)}});
		}
		if (tag == "polygon" && !path.empty()) path.commands.push_back({.verb = PathVerb::Close});
		return path;
	}
	Shape shape;
	double x = 0, y = 0;
	if (tag == "rect") {
		x = Attr(node, "x");
		y = Attr(node, "y");
		shape.width = Attr(node, "width");
		shape.height = Attr(node, "height");
		auto rx = Attr(node, "rx", Attr(node, "ry")), ry = Attr(node, "ry", rx);
		if (rx < 0 || ry < 0) Fail("negative corner radius");
		if (rx && ry) shape.radii.fill({.x = std::min(rx, shape.width / 2), .y = std::min(ry, shape.height / 2)});
	}
	else {
		shape.kind = ShapeKind::Ellipse;
		double rx = Attr(node, tag == "circle" ? "r" : "rx"), ry = Attr(node, tag == "circle" ? "r" : "ry");
		x = Attr(node, "cx") - rx;
		y = Attr(node, "cy") - ry;
		shape.width = 2 * rx;
		shape.height = 2 * ry;
	}
	if (shape.width < 0 || shape.height < 0) Fail("negative dimension", tag);
	if (!shape.width || !shape.height) return {};
	return TransformPath(MakeShape(shape), Translate(x, y));
}

struct Reader {
	SvgLimits source, output;
	SvgDocument doc;
	std::map<Text, Node> ids;
	std::vector<Node> references;
	// Bound group-only expansion too, including repeated large transform lists.
	size_t visits = 100000, attribute_bytes = 16 * 1024 * 1024;

	void Index(Node node, size_t depth) {
		if (depth > 128) Fail("element nesting limit exceeded");
		Text tag = node.name();
		if (node.type() != pugi::node_element) Fail("unsupported XML content or external resource", tag);
		static constexpr auto supported = std::to_array<Text>({"svg", "g", "defs", "use", "path", "rect", "circle", "ellipse", "line", "polyline", "polygon", "title", "desc"});
		if (std::ranges::find(supported, tag) == std::end(supported)) Fail("unsupported element", tag);
		for (auto a : node.attributes()) {
			Text key = a.name(), value = a.value();
			if (key == "id" && !ids.emplace(value, node).second) Fail("duplicate id", value);
			if (key == "href" || key == "xlink:href") {
				if (tag != "use" || !value.starts_with('#') || value.size() < 2) Fail("external or invalid reference", value);
			}
			static constexpr auto unsupported = std::to_array<Text>({"clip-path", "mask", "filter", "stroke-dasharray", "stroke-dashoffset", "vector-effect", "display", "visibility", "class", "paint-order"});
			if (value.find("url(") != Text::npos || std::ranges::find(unsupported, key) != std::end(unsupported)) Fail("unsupported resource or attribute", key);
		}
		if (tag == "title" || tag == "desc") return;
		for (auto child : node.children()) Index(child, depth + 1);
	}

	void Emit(PathData path, Matrix const& m, agi::Color color, double opacity) {
		if (path.empty()) return;
		Spend(output.max_layers, 1, "layers");
		path = TransformPath(std::move(path), m);
		CheckPath(path, output);
		color.a = static_cast<unsigned char>(255 - std::lround(255 * opacity));
		doc.layers.push_back({.path = std::move(path), .color = color});
	}

	void Visit(Node node, Matrix m, Style style, size_t depth) {
		if (depth > 128) Fail("expanded nesting limit exceeded");
		Spend(visits, 1, "expanded nodes");
		Text tag = node.name();
		if (tag == "defs" || tag == "title" || tag == "desc") return;
		for (auto a : node.attributes()) Spend(attribute_bytes, Text(a.value()).size() + 1, "expanded attributes");
		bool group = tag == "svg" || tag == "g" || tag == "use";
		style.Read(node, group);
		m = Transform(m, node.attribute("transform").value());
		if (tag == "use") {
			if (references.size() >= source.max_use_depth) Fail("use depth exceeded");
			Text href = node.attribute("href").as_string(node.attribute("xlink:href").value());
			if (href.empty()) Fail("missing use href");
			auto it = ids.find(href.substr(1));
			if (it == ids.end()) Fail("unresolved reference", href);
			if (std::ranges::find(references, it->second) != references.end()) Fail("cyclic use reference", href);
			references.push_back(it->second);
			Visit(it->second, Compose(m, Translate(Attr(node, "x"), Attr(node, "y"))), style, depth + 1);
			references.pop_back();
			return;
		}
		if (group) {
			if (tag == "svg") m = Compose(m, Viewport(node));
			for (auto child : node.children()) Visit(child, m, style, depth + 1);
			return;
		}
		Spend(source.max_primitives, 1, "expanded primitives");
		auto path = Primitive(node, tag, source.max_segments);
		CheckPath(path, source);
		if (path.empty()) return;
		if (style.fill && tag != "line" && style.fill_opacity * style.opacity > 0)
			Emit(style.even_odd ? SimplifyFill(path, true) : path, m, *style.fill, style.fill_opacity * style.opacity);
		// A nonuniform transform must distort the outline, not just the centerline.
		if (style.stroke && style.width > 0 && style.stroke_opacity * style.opacity > 0)
			Emit(Stroke(path, style.width, style.cap, style.join), m, *style.stroke, style.stroke_opacity * style.opacity);
	}
};
} // namespace

PathData SvgDocument::CombinedPath() const {
	PathData result;
	for (auto const& layer : layers)
		result.commands.insert(result.commands.end(), layer.path.commands.begin(), layer.path.commands.end());
	return result;
}

SvgDocument ImportSvg(std::string_view xml, SvgLimits limits) {
	if (xml.size() > limits.max_bytes) Fail("input byte budget exceeded");
	if (xml.find('\0') != Text::npos) Fail("embedded NUL");
	pugi::xml_document document;
	auto result = document.load_buffer(xml.data(), xml.size(), pugi::parse_default | pugi::parse_doctype | pugi::parse_pi, pugi::encoding_utf8);
	if (!result) Fail("invalid XML", result.description());
	auto root = document.document_element();
	if (Text(root.name()) != "svg" || root.previous_sibling() || root.next_sibling()) Fail("expected a single svg root without DTD or processing instructions");
	Reader reader{.source = limits, .output = limits, .doc = {}, .ids = {}, .references = {}};
	reader.Index(root, 0);
	reader.Visit(root, {}, {}, 0);
	return std::move(reader.doc);
}

std::string ExportSvg(std::span<SvgLayer const> layers, SvgLimits limits) {
	Spend(limits.max_layers, layers.size(), "layers");
	Spend(limits.max_primitives, layers.size(), "primitives");
	std::string result = R"(<svg xmlns="http://www.w3.org/2000/svg")";
	Rect bounds;
	bool first = true;
	for (auto const& layer : layers) {
		CheckPath(layer.path, limits);
		Rect box;
		if (!TryGetBounds(layer.path, box)) Fail("empty or invalid layer");
		if (first) {
			bounds = box;
			first = false;
		}
		else {
			auto x = std::min(bounds.x, box.x), y = std::min(bounds.y, box.y);
			bounds = {.x = x, .y = y, .width = std::max(bounds.x + bounds.width, box.x + box.width) - x, .height = std::max(bounds.y + bounds.height, box.y + box.height) - y};
		}
	}
	if (!first) {
		auto x = SvgNumber(bounds.x), y = SvgNumber(bounds.y);
		result += " x=\"" + x + "\" y=\"" + y + "\" viewBox=\"" + x + " " + y + " " + SvgNumber(std::max(1., bounds.width)) + " " + SvgNumber(std::max(1., bounds.height)) + "\"";
	}
	result += ">";
	for (auto const& layer : layers) {
		result += "<path fill=\"" + layer.color.GetHexFormatted() + "\"";
		if (layer.color.a) result += " fill-opacity=\"" + SvgNumber((255 - layer.color.a) / 255.) + "\"";
		result += " d=\"" + WriteSvgPath(layer.path) + "\"/>";
		if (result.size() > limits.max_bytes) Fail("output byte budget exceeded");
	}
	result += "</svg>";
	if (result.size() > limits.max_bytes) Fail("output byte budget exceeded");
	return result;
}
} // namespace aegisub::drawing
