#include "geometry_tags.h"

#include "ass/geometry_source.h"
#include "ass/command_scan.h"

#include <libaegisub/ass/drawing.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace aegisub::motion_track {
namespace {

namespace drawing = agi::ass::drawing;
using ass::GeometryAttachment;
using drawing::PathData;
using drawing::PathVerb;
using drawing::Point;

// Keep the authored clip grid. Even equivalent rescalings can change
// renderer antialiasing. New paths converted from rectangles start at 1.
constexpr double max_fixed_coordinate = std::numeric_limits<std::int32_t>::max() / 64.0;
constexpr double grid_error = 0.01105; // sqrt(2) / (2 * 64), rounded up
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

std::string Number(double value) {
	if (std::abs(value) < 0.0000005)
		value = 0;
	std::array<char, 64> buffer{};
	auto const converted = std::to_chars(buffer.data(), buffer.data() + buffer.size(),
										 value, std::chars_format::fixed, 6);
	std::string result(buffer.data(), converted.ptr);
	while (result.back() == '0')
		result.pop_back();
	if (result.back() == '.')
		result.pop_back();
	return result;
}

char const *AttachmentError(ass::AttachmentIssue issue) {
	switch (issue) {
		case ass::AttachmentIssue::None: return nullptr;
		case ass::AttachmentIssue::EscapedBlock: return "Renderers disagree on escaped geometry blocks.";
		case ass::AttachmentIssue::Malformed: return "Malformed origin or clip.";
		case ass::AttachmentIssue::DepthLimit: return "Geometry animation nesting is too deep.";
	}
	throw std::logic_error("invalid attachment issue");
}

class GeometryTransformer {
	std::array<double, 9> matrix;
	double curve_budget;
	double tolerance = 0;
	double output_factor = 1;
	GeometryTagResult& result;
	bool affine;
	bool identity;
	size_t clip_count = 0;
	bool converted_rectangle = false;

	bool Fail(std::string message) {
		result.success = false;
		result.error = std::move(message);
		return false;
	}

	[[nodiscard]] HomogeneousPoint Transform(Point p) const {
		return {.x = matrix[0] * p.x + matrix[1] * p.y + matrix[2],
				.y = matrix[3] * p.x + matrix[4] * p.y + matrix[5],
				.w = matrix[6] * p.x + matrix[7] * p.y + matrix[8]};
	}

	bool Project(HomogeneousPoint p, Point& out, bool drawing_coordinate = true) {
		if (!std::isfinite(p.w) || std::abs(p.w) < 1e-12)
			return Fail("Clip or origin reaches the projective horizon.");
		out = {.x = p.x / p.w, .y = p.y / p.w};
		// Drawing coordinates are converted to signed fixed-point integers by
		// renderers. Reject unrepresentable output instead of saturating it.
		double const max_coordinate = max_fixed_coordinate / output_factor;
		if (!std::isfinite(out.x) || !std::isfinite(out.y) || std::abs(out.x) > max_coordinate || std::abs(out.y) > max_coordinate)
			return Fail("Transformed clip or origin exceeds the ASS coordinate range.");
		if (drawing_coordinate && tolerance <= 0) {
			double const grid = 64 * output_factor;
			double const dx = out.x - std::round(out.x * grid) / grid;
			double const dy = out.y - std::round(out.y * grid) / grid;
			if (std::hypot(dx, dy) > curve_budget) {
				return Fail("Clip coordinates exceed the error budget at the original drawing scale.");
			}
		}
		return true;
	}

	bool CheckEdge(Point a, Point b) {
		auto const first = Transform(a), last = Transform(b);
		if (first.w * last.w <= 0)
			return Fail("Clip edge crosses the projective horizon.");
		Point unused;
		return Project(first, unused) && Project(last, unused);
	}

	bool FlattenCubic(std::array<HomogeneousPoint, 4> const& curve,
					  PathData& output, int depth = 0) {
		if (output.commands.size() >= max_curve_points)
			return Fail("Projective clip exceeds the curve subdivision limit.");
		bool const same_sign = std::ranges::all_of(curve, [&](auto const& p) {
			return p.w * curve[0].w > 0;
		});
		if (tolerance <= 0) {
			return Fail("Clip drawing scale cannot meet the projective curve tolerance.");
		}
		if (same_sign) {
			std::array<Point, 4> projected{};
			for (size_t i = 0; i < curve.size(); ++i)
				if (!Project(curve[i], projected[i]))
					return false;
			// With equal-sign weights, a rational Bezier lies in the convex
			// hull of its projected controls. Distance to the chord is convex,
			// so this bounds the entire curve, rather than sampled points.
			double const error = std::max(
				DistanceToSegment(projected[1], projected[0], projected[3]),
				DistanceToSegment(projected[2], projected[0], projected[3]));
			if (error <= tolerance) {
				output.commands.push_back({.verb = PathVerb::LineTo, .p1 = projected[3]});
				return true;
			}
		}
		if (depth == 20)
			return Fail("Projective clip cannot meet the curve tolerance or crosses the horizon.");
		auto const a = Midpoint(curve[0], curve[1]);
		auto const b = Midpoint(curve[1], curve[2]);
		auto const c = Midpoint(curve[2], curve[3]);
		auto const d = Midpoint(a, b), e = Midpoint(b, c);
		auto const middle = Midpoint(d, e);
		return FlattenCubic({curve[0], a, d, middle}, output, depth + 1) && FlattenCubic({middle, e, c, curve[3]}, output, depth + 1);
	}

	bool TransformPath(PathData const& input, PathData& output) {
		Point current{}, start{};
		for (auto const& command : input.commands) {
			auto mapped = command;
			switch (command.verb) {
				case PathVerb::MoveTo:
					current = start = command.p1;
					if (!Project(Transform(command.p1), mapped.p1))
						return false;
					break;
				case PathVerb::LineTo:
					if (!CheckEdge(current, command.p1) || !Project(Transform(command.p1), mapped.p1))
						return false;
					current = command.p1;
					break;
				case PathVerb::CubicTo:
					if (!affine) {
						if (!FlattenCubic({Transform(current), Transform(command.p1),
										   Transform(command.p2), Transform(command.p3)},
										  output))
							return false;
						current = command.p3;
						continue;
					}
					if (!Project(Transform(command.p1), mapped.p1) || !Project(Transform(command.p2), mapped.p2) || !Project(Transform(command.p3), mapped.p3))
						return false;
					current = command.p3;
					break;
				case PathVerb::Close:
					if (!CheckEdge(current, start))
						return false;
					current = start;
					break;
				default:
					return Fail("Unsupported clip drawing curve.");
			}
			output.commands.push_back(mapped);
		}
		return true;
	}

	[[nodiscard]] std::string SerializeClip(PathData path, int level) const {
		path = drawing::TransformPath(std::move(path),
									  {.m11 = output_factor, .m12 = 0, .m21 = 0, .m22 = output_factor, .dx = 0, .dy = 0});
		return std::to_string(level) + "," + drawing::SerializeAssFilled(path);
	}

	bool Clip(GeometryAttachment const& args, std::string& replacement) {
		if (args.rectangle) {
			auto const& [x1, y1, x2, y2] = args.coordinates;
			std::array<Point, 4> corners{{{.x = x1, .y = y1}, {.x = x2, .y = y1}, {.x = x2, .y = y2}, {.x = x1, .y = y2}}};
			if (!args.animated && (corners[2].x <= corners[0].x || corners[2].y <= corners[0].y)) {
				replacement = "0,0,0,0";
				return true;
			}
			PathData path;
			path.commands.push_back({.verb = PathVerb::MoveTo, .p1 = corners[0]});
			for (size_t i = 1; i < corners.size(); ++i)
				path.commands.push_back({.verb = PathVerb::LineTo, .p1 = corners[i]});
			path.commands.push_back({.verb = PathVerb::Close});
			PathData transformed;
			if (!TransformPath(path, transformed))
				return false;
			bool const axis_aligned = affine && matrix[1] == 0 && matrix[3] == 0 && matrix[0] > 0 && matrix[4] > 0;
			auto const a = transformed.commands[0].p1, b = transformed.commands[2].p1;
			bool const integral = a.x == std::round(a.x) && a.y == std::round(a.y) && b.x == std::round(b.x) && b.y == std::round(b.y);
			if (axis_aligned && integral) {
				replacement = Number(a.x) + "," + Number(a.y) + "," + Number(b.x) + "," + Number(b.y);
				return true;
			}
			if (args.animated) {
				return Fail("Animated rectangular clip cannot be represented after this transform; vector clips do not animate in ASS.");
			}
			converted_rectangle = true;
			replacement = SerializeClip(std::move(transformed), args.scale);
			return true;
		}
		auto const shape = args.shape;
		auto const lexemes = drawing::LexDrawing(shape);
		if (std::ranges::any_of(lexemes, [](auto const& lexeme) {
				return lexeme.type == drawing::LexemeType::Error;
			}))
			return Fail("Malformed vector clip drawing cannot be transformed safely.");
		size_t offset = 0;
		for (auto const& lexeme : lexemes) {
			if (lexeme.type != drawing::LexemeType::Normal && lexeme.type != drawing::LexemeType::Command) {
				double const coordinate = ass::ArgToDouble(shape.substr(offset, lexeme.length));
				if (std::abs(coordinate) > std::numeric_limits<std::int32_t>::max() / 64.0)
					return Fail("Vector clip input exceeds the ASS coordinate range.");
			}
			offset += lexeme.length;
		}
		auto path = drawing::ParseAss(shape, drawing::AssDrawingCompatMode::Libass);
		if (path.empty()) return true;
		double const factor = 1 / output_factor;
		path = drawing::TransformPath(std::move(path), {.m11 = factor, .m12 = 0, .m21 = 0, .m22 = factor, .dx = 0, .dy = 0});
		PathData transformed;
		if (!TransformPath(path, transformed))
			return false;
		replacement = SerializeClip(std::move(transformed), args.scale);
		return true;
	}

	public:
	GeometryTransformer(TrackTransform const& transform, double curve_tolerance, GeometryTagResult& result)
		: matrix(transform.matrix), curve_budget(curve_tolerance), result(result) {
		affine = matrix[6] == 0 && matrix[7] == 0 && matrix[8] != 0;
		identity = affine && matrix[0] == matrix[8] && matrix[4] == matrix[8] && matrix[1] == 0 && matrix[2] == 0 && matrix[3] == 0 && matrix[5] == 0;
	}

	void Run(std::string_view text) {
		if (!std::ranges::all_of(matrix, [](double value) { return std::isfinite(value); }) || !std::isfinite(curve_budget) || curve_budget <= 0) {
			Fail("Geometry transform or curve tolerance is invalid.");
			return;
		}
		std::string output;
		size_t consumed = 0;
		ass::ScanAttachments(text, [&](GeometryAttachment const& args) {
			if (!result.success) return;
			if (auto const *error = AttachmentError(args.issue)) {
				Fail(error);
				return;
			}
			result.has_geometry = true;
			if (!args.origin) ++clip_count;
			if (args.animated && args.rectangle) {
				result.has_animated_clip = true;
			}
			if (identity) return;
			output_factor = std::ldexp(1., args.scale - 1);
			tolerance = curve_budget - grid_error / output_factor;
			std::string replacement;
			if (args.origin) {
				Point mapped;
				if (!Project(Transform({.x = args.coordinates[0], .y = args.coordinates[1]}), mapped, false)) return;
				replacement = Number(mapped.x) + "," + Number(mapped.y);
			}
			else if (!Clip(args, replacement) || replacement.empty()) {
				return;
			}
			auto const begin = static_cast<size_t>(args.arguments.data() - text.data());
			output.append(text.substr(consumed, begin - consumed));
			output += replacement;
			consumed = begin + args.arguments.size();
		});
		if (!result.success) return;
		output.append(text.substr(consumed));
		// Rectangular clips and vector clips occupy separate renderer slots;
		// vector clips are first-wins. Converting one of multiple clip tags
		// would change their composition or precedence.
		if (converted_rectangle && clip_count > 1) {
			Fail("Converting a rectangle alongside other clip tags would change ASS clip precedence.");
			return;
		}
		result.text = std::move(output);
	}
};

} // namespace

GeometryUsage InspectGeometryTags(std::string_view text) {
	auto const scan = ass::ScanAttachments(text);
	using namespace ass::field;
	constexpr auto full_geometry = Origin | Clip | ShearX | ShearY | RotateX | RotateY;
	return {.requires_geometry = scan.depth_limit || (scan.fields & full_geometry) != 0,
		.has_clip = scan.depth_limit || (scan.fields & Clip) != 0};
}

GeometryTagResult TransformGeometryTags(std::string_view text,
										TrackTransform const& script_transform, double curve_tolerance) {
	GeometryTagResult result;
	result.text = text;
	GeometryTransformer(script_transform, curve_tolerance, result).Run(text);
	return result;
}

PreparedAffineGeometry::PreparedAffineGeometry(std::string_view text) : source(text) {
	ass::ScanAttachments(source, [&](GeometryAttachment const& args) {
		origin_present |= args.origin;
		clip_present |= !args.origin;
		if (auto const *failure = AttachmentError(args.issue)) {
			error = failure;
			return;
		}
		if (args.animated) {
			error = "Animated clips or origins cannot be linked. Disable geometry linking to edit this line.";
			return;
		}
		Tag tag{.begin = static_cast<size_t>(args.arguments.data() - source.data()), .length = args.arguments.size(), .origin = args.origin, .rectangle = args.rectangle, .scale = args.scale};
		if (args.origin || args.rectangle) {
			for (size_t i = 0; i < (args.origin ? 2U : 4U); ++i) tag.coordinates.push_back({.begin = 0, .length = 0, .value = args.coordinates[i]});
		}
		else {
			double const factor = std::ldexp(1.0, 1 - args.scale);
			tag.shape = args.shape;
			auto const lexemes = drawing::LexDrawing(tag.shape);
			if (std::ranges::any_of(lexemes, [](auto const& lexeme) { return lexeme.type == drawing::LexemeType::Error; }))
				error = "Malformed vector clip drawing.";
			size_t offset = 0;
			for (auto lexeme : lexemes) {
				size_t const end = offset + lexeme.length;
				if (lexeme.type == drawing::LexemeType::Normal || lexeme.type == drawing::LexemeType::Command || lexeme.type == drawing::LexemeType::Error) {
					offset = end;
					continue;
				}
				while (offset < end) {
					char const ch = tag.shape[offset];
					if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
						++offset;
						continue;
					}
					double value = 0;
					auto const *begin = tag.shape.data() + offset;
					auto const *number_begin = begin + (ch == '+');
					auto const parsed = std::from_chars(number_begin, tag.shape.data() + end, value);
					if (parsed.ec != std::errc{} || parsed.ptr == number_begin || !std::isfinite(value) || std::abs(value) > std::numeric_limits<std::int32_t>::max() / 64.0) {
						error = "Malformed vector clip drawing.";
						offset = end;
						break;
					}
					double const fixed = std::trunc(value * 64);
					if (fixed != std::nearbyint(value * 64))
						error = "Vector clip coordinates cannot be represented consistently by libass and VSFilter.";
					auto const length = static_cast<size_t>(parsed.ptr - begin);
					tag.coordinates.push_back({.begin = offset, .length = length, .value = fixed / 64 * factor});
					offset += length;
				}
			}
			if (tag.coordinates.size() % 2)
				error = "Incomplete vector clip coordinate pair.";
		}
		tags.push_back(std::move(tag));
	});
}

bool PreparedAffineGeometry::HasOrigin() const {
	return origin_present;
}
bool PreparedAffineGeometry::HasClip() const {
	return clip_present;
}

GeometryTagResult PreparedAffineGeometry::Transform(TrackTransform const& transform, bool origins) const {
	GeometryTagResult result{.text = source};
	auto fail = [&](std::string message) {
		result.success = false;
		result.error = std::move(message);
		return result;
	};
	if (!error.empty())
		return fail(error);
	auto m = transform.matrix;
	for (auto& value : m)
		if (std::abs(value - std::round(value)) < 1e-10)
			value = std::round(value);
	if (!std::ranges::all_of(m, [](double value) { return std::isfinite(value); }) || m[6] != 0 || m[7] != 0 || m[8] != 1)
		return fail("Geometry linking requires a finite affine transform.");
	bool const identity = m == std::array<double, 9>{1, 0, 0, 0, 1, 0, 0, 0, 1};
	if (identity)
		return result;
	auto project = [&](double x, double y, double& nx, double& ny) {
		nx = m[0] * x + m[1] * y + m[2];
		ny = m[3] * x + m[4] * y + m[5];
		return std::isfinite(nx) && std::isfinite(ny) && std::abs(nx) <= max_fixed_coordinate && std::abs(ny) <= max_fixed_coordinate;
	};
	size_t consumed = 0;
	bool converted_rectangle = false;
	auto const clip_count = static_cast<size_t>(std::ranges::count_if(tags, [](Tag const& tag) { return !tag.origin; }));
	std::string output;
	output.reserve(source.size());
	for (auto const& tag : tags) {
		if (tag.origin && !origins)
			continue;
		result.has_geometry = true;
		bool const empty_rectangle = tag.rectangle && (tag.coordinates[2].value <= tag.coordinates[0].value || tag.coordinates[3].value <= tag.coordinates[1].value);
		std::vector<double> points;
		points.reserve(tag.coordinates.size());
		for (size_t i = 0; !empty_rectangle && i < tag.coordinates.size(); i += 2) {
			double const x = tag.coordinates[i].value, y = tag.coordinates[i + 1].value;
			double nx, ny;
			if (!project(x, y, nx, ny))
				return fail("Transformed clip or origin exceeds the ASS coordinate range.");
			points.push_back(nx);
			points.push_back(ny);
		}
		std::string replacement;
		if (tag.origin)
			replacement = Number(points[0]) + "," + Number(points[1]);
		else if (tag.rectangle) {
			if (empty_rectangle)
				replacement = "0,0,0,0";
			else if (m[1] == 0 && m[3] == 0 && m[0] > 0 && m[4] > 0 && std::ranges::all_of(points, [](double v) { return std::abs(v - std::round(v)) < 1e-8; }))
				replacement = Number(std::round(points[0])) + "," + Number(std::round(points[1])) + "," + Number(std::round(points[2])) + "," + Number(std::round(points[3]));
			else {
				converted_rectangle = true;
				replacement = "1,m";
				bool first = true;
				for (auto pair : std::array<std::array<double, 2>, 4>{{{tag.coordinates[0].value, tag.coordinates[1].value}, {tag.coordinates[2].value, tag.coordinates[1].value}, {tag.coordinates[2].value, tag.coordinates[3].value}, {tag.coordinates[0].value, tag.coordinates[3].value}}}) {
					double x, y;
					if (!project(pair[0], pair[1], x, y))
						return fail("Transformed clip or origin exceeds the ASS coordinate range.");
					replacement += " " + Number(std::round(x * 32) / 32) + " " + Number(std::round(y * 32) / 32);
					if (first) {
						replacement += " l";
						first = false;
					}
				}
			}
		}
		else if (points.empty())
			replacement = source.substr(tag.begin, tag.length);
		else {
			replacement = std::to_string(tag.scale) + ",";
			size_t shape_consumed = 0;
			for (size_t i = 0; i < tag.coordinates.size(); ++i) {
				auto const& coordinate = tag.coordinates[i];
				replacement.append(tag.shape, shape_consumed, coordinate.begin - shape_consumed);
				double const scaled = std::ldexp(points[i], tag.scale - 1);
				if (std::abs(scaled) > max_fixed_coordinate) {
					return fail("Transformed clip exceeds the ASS coordinate range at its drawing scale.");
				}
				auto const raw = std::string_view(tag.shape).substr(coordinate.begin, coordinate.length);
				drawing::AppendCoordinate(replacement, raw, Number(std::round(scaled * 32) / 32), i != 0 && coordinate.begin == shape_consumed);
				shape_consumed = coordinate.begin + coordinate.length;
			}
			replacement.append(tag.shape, shape_consumed);
		}
		output.append(source, consumed, tag.begin - consumed);
		output += replacement;
		consumed = tag.begin + tag.length;
	}
	if (converted_rectangle && clip_count > 1)
		return fail("Converting a rectangle alongside other clip tags would change ASS clip precedence.");
	output.append(source, consumed);
	result.text = std::move(output);
	return result;
}
}
