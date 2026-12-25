#include "geometry_edit.h"
#include "semantics.h"
#include "command_scan.h"

#include <libaegisub/util.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <span>
#include <stdexcept>
#include <utility>

namespace aegisub::ass {
namespace {
namespace drawing = agi::ass::drawing;
using drawing::PathData;
using drawing::PathVerb;
using drawing::Point;

// Keep the authored clip grid. Even equivalent rescalings can change
// renderer antialiasing. New paths converted from rectangles start at 1.
constexpr double max_fixed_coordinate = std::numeric_limits<std::int32_t>::max() / 64.0;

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

char const *AttachmentError(AttachmentIssue issue) {
	switch (issue) {
		case AttachmentIssue::None: return nullptr;
		case AttachmentIssue::EscapedBlock: return "Renderers disagree on escaped geometry blocks.";
		case AttachmentIssue::Malformed: return "Malformed origin or clip.";
		case AttachmentIssue::DepthLimit: return "Geometry animation nesting is too deep.";
	}
	throw std::logic_error("invalid attachment issue");
}

// Both linked and tracked edits replace the original argument intervals in
// source order. Never expose a partial result on a later failure.
class AttachmentWriter {
	std::string_view source;
	std::string output;
	size_t consumed = 0;

	public:
	explicit AttachmentWriter(std::string_view source) : source(source) {}

	void Replace(size_t begin, size_t length, std::string const& replacement) {
		if (begin < consumed || begin > source.size() || length > source.size() - begin)
			throw std::logic_error("invalid geometry replacement range");
		output.append(source.substr(consumed, begin - consumed));
		output += replacement;
		consumed = begin + length;
	}

	void Finish(GeometryTagResult& result, bool converted_rectangle, size_t clip_count) {
		// Rectangular clips and vector clips occupy separate renderer slots;
		// vector clips are first-wins. Converting one of multiple clip tags
		// would change their composition or precedence.
		if (converted_rectangle && clip_count > 1) {
			result.success = false;
			result.error = "Converting a rectangle alongside other clip tags would change ASS clip precedence.";
			return;
		}
		output.append(source.substr(consumed));
		result.text = std::move(output);
	}
};

class ProjectedAttachments {
	GeometryProjection const& projection;
	GeometryTagResult result;
	size_t clip_count = 0;
	bool converted_rectangle = false;

	bool Fail(std::string message) {
		result.success = false;
		result.error = std::move(message);
		return false;
	}

	bool ProjectClip(PathData& path, int scale, std::string& replacement) {
		double const factor = std::ldexp(1., scale - 1);
		if (auto const *error = projection.path(path, max_fixed_coordinate / factor, 64 * factor))
			return Fail(error);
		path = drawing::TransformPath(std::move(path), {.m11 = factor, .m22 = factor});
		replacement = std::to_string(scale) + "," + drawing::SerializeAssFilled(path);
		return true;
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
			if (auto const *error = projection.path(path, max_fixed_coordinate, 64))
				return Fail(error);
			auto const a = path.commands[0].p1, b = path.commands[2].p1;
			bool const integral = a.x == std::round(a.x) && a.y == std::round(a.y) && b.x == std::round(b.x) && b.y == std::round(b.y);
			if (projection.preserves_rectangles && integral) {
				replacement = Number(a.x) + "," + Number(a.y) + "," + Number(b.x) + "," + Number(b.y);
				return true;
			}
			if (args.animated) {
				return Fail("Animated rectangular clip cannot be represented after this transform; vector clips do not animate in ASS.");
			}
			converted_rectangle = true;
			replacement = "1," + drawing::SerializeAssFilled(path);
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
				double const coordinate = ArgToDouble(shape.substr(offset, lexeme.length));
				if (std::abs(coordinate) > max_fixed_coordinate)
					return Fail("Vector clip input exceeds the ASS coordinate range.");
			}
			offset += lexeme.length;
		}
		auto path = drawing::ParseAss(shape, drawing::AssDrawingCompatMode::Libass);
		if (path.empty()) return true;
		double const factor = std::ldexp(1., 1 - args.scale);
		path = drawing::TransformPath(std::move(path), {.m11 = factor, .m22 = factor});
		return ProjectClip(path, args.scale, replacement);
	}

	public:
	explicit ProjectedAttachments(GeometryProjection const& projection) : projection(projection) {}

	GeometryTagResult Run(std::string_view text) {
		result.text = text;
		AttachmentWriter writer(text);
		ScanAttachments(text, [&](GeometryAttachment const& args) {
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
			if (projection.identity) return;
			if (!args.exact) {
				Fail("Inexact origin or clip binding.");
				return;
			}
			std::string replacement;
			if (args.origin) {
				Point mapped{.x = args.coordinates[0], .y = args.coordinates[1]};
				if (auto const *error = projection.point(mapped, max_fixed_coordinate)) {
					Fail(error);
					return;
				}
				replacement = Number(mapped.x) + "," + Number(mapped.y);
			}
			else if (!Clip(args, replacement) || replacement.empty()) {
				return;
			}
			auto const begin = static_cast<size_t>(args.arguments.data() - text.data());
			writer.Replace(begin, args.arguments.size(), replacement);
		});
		if (result.success) writer.Finish(result, converted_rectangle, clip_count);
		return std::move(result);
	}
};

struct Insertion {
	TextSpan span;
	Fields allowed, animated;
};

// Check the bytes in their final surroundings. A trailing comment or a missing
// delimiter can extend a command even if the isolated bundle parses cleanly.
void CheckInsertions(std::string const& text, std::span<Insertion const> ranges) {
	if (ranges.empty()) return;
	auto const tree = ParseDialogueText(text);
	for (auto const target : {Target::Libass, Target::VSFilter}) {
		auto const view = TargetView(tree, target);
		auto const operations = Bind(*view, target);
		auto next = operations.begin();
		for (auto const& [span, allowed, animated] : ranges) {
			while (next != operations.end() && next->consumed.start < span.start) ++next;
			size_t cursor = span.start;
			Fields written = 0;
			for (; next != operations.end() && next->consumed.start < span.End(); ++next) {
				auto const& op = *next;
				auto const& tag = view->Tags()[op.node];
				if (!ExactGeometryCommand(*view, op, target) || op.consumed.End() > span.End() || !op.writes ||
					(!tag.parent && op.consumed.start != cursor)) throw std::invalid_argument("invalid geometry insertion");
				if (!tag.parent) cursor = op.consumed.End();
				if (tag.parent || op.definition->shape == Shape::Transform) {
					if (op.writes & ~animated) throw std::invalid_argument("unauthorized geometry animation");
				}
				else {
					if ((op.writes & ~allowed) || (op.writes & written)) throw std::invalid_argument("conflicting geometry insertion");
					written |= op.writes;
				}
			}
			if (cursor != span.End()) throw std::invalid_argument("incomplete geometry insertion");
		}
	}
}
}

PoseText RewritePose(PoseSource const& source, PoseUpdate const& update) {
	if (source.issue) throw std::invalid_argument(source.issue->Describe());
	auto const affected = update.replace | update.animate;
	if ((affected & ~source.fields) || (affected & source.animated) || (update.animate & ~PoseAxes))
		throw std::invalid_argument("unsupported pose replacement");
	auto const& tree = *source.tree;
	auto const& blocks = tree.Blocks();
	bool const append = update.order == PoseUpdate::Order::After;
	PoseText result;
	auto& text = result.text;
	text.reserve(tree.Source().size() + update.line.size() + update.run.size() + 2);
	std::vector<Insertion> ranges;
	auto insert = [&](std::string_view tags, Fields allowed) {
		if (tags.empty()) return;
		ranges.push_back({.span = {.start = text.size(), .length = tags.size()}, .allowed = allowed & update.replace, .animated = allowed & update.animate});
		text += tags;
		result.tag_count += static_cast<size_t>(std::ranges::count(tags, '\\'));
	};
	auto line = [&] { insert(update.line, field::Position | field::Alignment | field::Origin); };
	auto run = [&] {
		if (!update.run.empty()) {
			++result.run_insertions;
		}
		insert(update.run, field::Style);
	};
	bool initial = true;
	if (blocks.empty() || blocks.front().kind != BlockKind::Override || (!append && blocks.front().span.length == 2)) {
		if (!update.line.empty() || !update.run.empty()) {
			text += '{';
			line();
			run();
			text += '}';
		}
		initial = false;
	}
	auto next = source.sites.begin();
	for (auto const& block : blocks) {
		if (block.kind != BlockKind::Override) {
			text += tree.Slice(block.span);
			continue;
		}
		auto first = next;
		bool has_reset = false, replay = false;
		while (next != source.sites.end() && next->span.start < block.span.End()) {
			has_reset |= next->writes == field::Style;
			replay |= next->replay;
			++next;
		}
		size_t const open = text.size();
		text += '{';
		if (initial && !append) {
			line();
			if (!has_reset) run();
		}
		size_t cursor = block.span.start + 1;
		for (auto it = first; it != next; ++it) {
			auto const& site = *it;
			if (site.span.start < cursor || site.span.End() >= block.span.End()) throw std::logic_error("overlapping pose sites");
			text.append(tree.Source(), cursor, site.span.start - cursor);
			cursor = site.span.End();
			if (site.writes == field::Style) {
				text += tree.Slice(site.span);
				if (!append && site.replay) run();
			}
			else if ((site.writes & update.replace) == 0) {
				text += tree.Slice(site.span);
				++result.tag_count;
			}
			else if (site.writes & ~update.replace) throw std::invalid_argument("partial geometry command");
		}
		text.append(tree.Source(), cursor, block.span.End() - 1 - cursor);
		if (append) {
			if (initial) line();
			if (initial || replay) run();
		}
		if (append && !initial && first != next && text.size() == open + 1) text.resize(open);
		else text += '}';
		initial = false;
	}
	CheckInsertions(text, ranges);
	return result;
}

std::string RewritePlacement(std::string text, std::string_view position, std::string_view run, Fields axes) {
	if (position.empty() || (axes & ~(PoseAxes | field::Border | field::Shadow | field::Blur)))
		throw std::invalid_argument("invalid placement update");
	auto const source = BindPose(ParseDialogueText(std::move(text)), field::Position | axes);
	return RewritePose(source, {.replace = source.fields, .animate = axes & PoseAxes, .line = position, .run = run, .order = PoseUpdate::Order::After}).text;
}

GeometryTagResult RewriteGeometry(std::string_view text, GeometryProjection const& projection) {
	return ProjectedAttachments(projection).Run(text);
}

PreparedAffineGeometry::PreparedAffineGeometry(std::string_view text) : source(text) {
	ScanAttachments(source, [&](GeometryAttachment const& args) {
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
		Tag tag{.begin = static_cast<size_t>(args.arguments.data() - source.data()), .length = args.arguments.size(), .exact = args.exact, .origin = args.origin, .rectangle = args.rectangle, .scale = args.scale};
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
					auto const parsed = agi::util::try_parse(number_begin, tag.shape.data() + end, value);
					if (parsed.ec != std::errc{} || parsed.ptr == number_begin || !std::isfinite(value) || std::abs(value) > max_fixed_coordinate) {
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

GeometryTagResult PreparedAffineGeometry::Transform(drawing::Matrix3x2 const& transform, bool origins) const {
	GeometryTagResult result{.text = source};
	auto fail = [&](std::string message) {
		result.success = false;
		result.error = std::move(message);
		return result;
	};
	if (!error.empty())
		return fail(error);
	if (!std::isfinite(transform.m11) || !std::isfinite(transform.m12) || !std::isfinite(transform.m21) ||
		!std::isfinite(transform.m22) || !std::isfinite(transform.dx) || !std::isfinite(transform.dy))
		return fail("Geometry linking requires a finite affine transform.");
	bool const axis_aligned = transform.m12 == 0 && transform.m21 == 0 && transform.m11 > 0 && transform.m22 > 0;
	if (axis_aligned && transform.m11 == 1 && transform.m22 == 1 && transform.dx == 0 && transform.dy == 0)
		return result;
	auto project = [&](double x, double y, double& nx, double& ny) {
		auto const mapped = drawing::TransformPoint({.x = x, .y = y}, transform);
		nx = mapped.x;
		ny = mapped.y;
		return std::isfinite(nx) && std::isfinite(ny) && std::abs(nx) <= max_fixed_coordinate && std::abs(ny) <= max_fixed_coordinate;
	};
	AttachmentWriter writer(source);
	bool converted_rectangle = false;
	auto const clip_count = static_cast<size_t>(std::ranges::count_if(tags, [](Tag const& tag) { return !tag.origin; }));
	for (auto const& tag : tags) {
		if (tag.origin && !origins)
			continue;
		if (!tag.exact) return fail("Inexact origin or clip binding.");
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
			else if (axis_aligned && std::ranges::all_of(points, [](double v) { return std::abs(v - std::round(v)) < 1e-8; }))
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
		writer.Replace(tag.begin, tag.length, replacement);
	}
	writer.Finish(result, converted_rectangle, clip_count);
	return result;
}
} // namespace aegisub::ass
