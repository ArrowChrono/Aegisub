#include "path_layout.h"

#include "geometry_edit.h"
#include "../geometry/drawing_ops.h"
#include "workspace.h"
#include "../ass_dialogue.h"
#include "../ass_file.h"
#include "../ass_style.h"
#include "../translation_service.h"

#include <libaegisub/ass/text.h>
#include <libaegisub/color.h>
#include <libaegisub/icu.h>
#include <libaegisub/unicode.h>
#ifndef AEGISUB_SYSTEM_ICU
#include <unicode/uscript.h>
#endif

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <ranges>
#include <span>
#include <stdexcept>
#include <utility>

namespace aegisub::path_layout {
using namespace aegisub::ass;
namespace {
namespace drawing = agi::ass::drawing;
constexpr std::array targets{Target::Libass, Target::VSFilter};
constexpr double coordinate_limit = std::numeric_limits<std::int32_t>::max() / 64.0;

struct Refusal : std::invalid_argument {
	using std::invalid_argument::invalid_argument;
};

[[noreturn]] void Reject(Target target, std::string const& reason) {
	throw Refusal((target == Target::Libass ? "libass: " : "VSFilter: ") + reason);
}

struct Source {
	Snapshot tree;
	std::array<Evaluation, 2> views;
	std::optional<Point> position;
	bool clip = false, origin = false;
	int style_index = -1;
};

bool InRange(double value) { return std::abs(value) <= coordinate_limit; }

// EventCapture borrows mutable style pointers for the shared resolution
// graph. Capture only reads their rendered definitions.
EventCapture CaptureStyles(AssFile const& file) { return EventCapture(const_cast<AssFile&>(file)); }

Source Read(EventCapture& capture, AssDialogue const& line, std::string const& text, bool split) {
	auto duration = static_cast<std::int64_t>(line.End.GetMillisecond()) - line.Start.GetMillisecond();
	if (line.Comment || !line.Effect.get().empty() || line.End <= line.Start || duration <= 0 ||
		duration > std::numeric_limits<int>::max())
		throw Refusal(_("Path layout requires dialogue with a positive duration and an empty Effect field."));
	Source result{.tree = ParseDialogueText(text, LeafMode::Omit)};
	GeometrySource facts;
	ShearSource shear;
	for (auto const& block : result.tree->Blocks()) {
		if (block.kind == BlockKind::Override)
			ReadGeometryBlock(result.tree->Slice(block.span).substr(1, block.span.length - 2), block.span.start == 0, shear,
							  &facts);
		else if (block.kind == BlockKind::Text || block.kind == BlockKind::Drawing)
			facts.Content();
	}
	if (facts.has_move || facts.animated || facts.malformed_position || facts.noncanonical || facts.repeated_alignment)
		throw Refusal(_("The line has animated, conflicting or noncanonical geometry."));
	ScanAttachments(text, [&](GeometryAttachment const& attachment) {
		auto& present = attachment.origin ? result.origin : result.clip;
		if (present || attachment.animated || !attachment.exact || attachment.issue != AttachmentIssue::None)
			throw Refusal(_("Path layout requires at most one exact static clip and one exact origin."));
		present = true;
	});
	auto events = capture.CaptureTargets(line, result.tree, targets);
	for (size_t i = 0; i < events.size(); ++i) {
		auto const& event = events[i];
		if (i == 0)
			result.style_index = event.event_style;
		else if (event.event_style != result.style_index)
			result.style_index = -1;
		auto const& context = event.context;
		auto target = context.target;
		if (!context.styles_complete || event.event_style < 0 || !context.event.alignment || !context.duration_ms ||
			*context.duration_ms <= 0 || !context.effect.empty() || !context.unknown_styles.empty())
			Reject(target, _("The event style or timing could not be resolved."));
		if (split &&
			std::ranges::any_of(event.resets, [](auto const& entry) { return !entry.first.empty() && entry.second < 0; }))
			Reject(target, _("A style reset could not be resolved for splitting."));
		auto& view = result.views[i];
		view = event.At(std::nullopt, EvaluateMode::ValuesOnly);
		auto const& tree = *view.tree;
		if (tree.Blocks() != result.tree->Blocks() || !tree.Diagnostics().empty() || HasUnmodeledMarkup(target, tree) ||
			view.damage || view.uncertain_line || view.runs.empty())
			Reject(target, _("The event contains ambiguous markup or no visible runs."));
		if (!view.alignment.number || !(*view.alignment.number >= 1 && *view.alignment.number <= 9) || !view.Layout().level)
			Reject(target, _("The event alignment or positioning level is unknown."));
		for (auto const& op : view.operations) {
			auto const& tag = tree.Tags()[op.node];
			if (!op.definition || op.binding != Binding::Exact || op.consumed != tag.span || op.transform ||
				op.definition->shape == Shape::Transform || (op.definition->writes & (field::Karaoke | field::Fade)))
				Reject(target, _("Only exact, static commands are supported for path layout.") + " " +
								   std::string(tree.Slice(tag.name)));
			auto fields = op.definition->writes;
			if (fields == field::Style) continue;
			if ((fields & (field::RotateX | field::RotateY | field::ShearX | field::ShearY)) ||
				((fields & (PoseAxes | field::Position | field::Alignment | field::Clip | field::Origin | field::Drawing |
							field::Baseline | field::Wrap)) &&
				 !ExactGeometryCommand(tree, op, target)))
				Reject(target, _("Unsupported or inexact geometry command.") + " " + std::string(tree.Slice(tag.name)));
			if (split && (fields & field::Drawing)) Reject(target, _("Drawing events cannot be split into graphemes."));
		}
		if (!view.issues.empty())
			Reject(target,
				   _("The event has conflicting or unresolved commands.") + " " + std::string(view.issues.front().code));
		if (view.fade || view.timed_clip ||
			std::ranges::any_of(view.runs, [](Run const& run) { return run.timed || run.cursor.karaoke_source; }))
			Reject(target, _("Animated events cannot be laid out statically."));
		if (view.OriginPoint().has_value() != result.origin || (view.RectangleClip() || view.VectorClip()) != result.clip ||
			view.position.has_value() != facts.has_position)
			Reject(target, _("The origin, clip or position could not be bound to its source."));
		if (view.position) {
			auto const& p = *view.position;
			auto const& slots = tree.Tags()[p.source].slots;
			if (slots.size() != 2 || !InRange(p.x) || !InRange(p.y) ||
				(i && (p.x != result.position->x || p.y != result.position->y ||
					   slots != result.views[0].tree->Tags()[result.views[0].position->source].slots)))
				Reject(target, _("The position is out of range or the renderers disagree about its source."));
			result.position = Point{.x = p.x, .y = p.y};
		}
		if (split) {
			if (HasVerticalText(result.tree, context) != false)
				Reject(target, _("Only horizontal text can be split into graphemes."));
			auto const& runs = result.views.front().runs;
			if (i && !std::ranges::equal(runs, view.runs, std::ranges::equal_to{}, &Run::text, &Run::text))
				Reject(target, _("The renderers disagree about the source text ranges."));
		}
	}
	return result;
}

void CheckRun(Evaluation const& before, size_t index, Run const& after, std::optional<double> angle = {},
			  std::optional<double> scale = {}) {
	auto const& original = before.runs[index];
	for (Fields bit = 1; bit <= field::Style; bit <<= 1) {
		if (bit == field::RotateZ && angle) {
			if (after.attributes.angle_z.number != angle)
				Reject(before.target, _("The requested rotation was not applied to every run."));
		}
		else if (bit == field::ScaleX && scale) {
			if (after.scale_x.number != scale) Reject(before.target, _("The requested width was not applied."));
		}
		else if (!original.SameValue(after, bit))
			Reject(before.target, _("A protected style property changed.") + " " + std::to_string(bit));
	}
	if (original.cursor.wrap.number != after.cursor.wrap.number ||
		original.cursor.drawing.number != after.cursor.drawing.number ||
		original.cursor.baseline.number != after.cursor.baseline.number)
		Reject(before.target, _("The wrapping or drawing mode changed."));
}

std::string_view Command(Evaluation const& view, std::optional<size_t> index) {
	return index ? view.tree->Slice(view.tree->Tags()[*index].span) : std::string_view{};
}

enum class Rewrite : std::uint8_t { Split, Scale, Place };

void CheckLine(Evaluation const& before, Evaluation const& after, Rewrite action, bool linked = false) {
	auto expected = *before.Layout().level;
	if (action == Rewrite::Place) expected = PositionLevel::Hard;
	// VSFilter treats the new horizontal scale tag as a soft positioning override.
	else if (action == Rewrite::Scale && after.target == Target::VSFilter && expected == PositionLevel::None)
		expected = PositionLevel::Soft;
	if (after.alignment.number != before.alignment.number || after.Layout().level != expected)
		Reject(after.target, _("The alignment or positioning level changed unexpectedly."));
	if (action != Rewrite::Place && Command(before, before.placement) != Command(after, after.placement))
		Reject(after.target, _("Splitting changed the position."));
	auto clip = [](Evaluation const& view) -> std::optional<size_t> {
		if (auto rectangle = view.RectangleClip()) return rectangle->source;
		return view.vector_clip;
	};
	if (linked) {
		if (auto origin = before.OriginPoint()) {
			auto actual = after.OriginPoint();
			if (!actual || !before.position || !after.position ||
				std::abs((actual->x - origin->x) - (after.position->x - before.position->x)) > 1e-6 ||
				std::abs((actual->y - origin->y) - (after.position->y - before.position->y)) > 1e-6)
				Reject(after.target, _("The origin did not follow the position."));
		}
		auto path = after.VectorClip();
		if (auto original = before.VectorClip()) {
			if (!path || path->inverse != original->inverse || path->scale != original->scale)
				Reject(after.target, _("The linked clip changed polarity or drawing scale."));
		}
		if (auto original = before.RectangleClip()) {
			auto rectangle = after.RectangleClip();
			if (path ? path->inverse != original->inverse || path->scale != 1
					 : !rectangle || rectangle->inverse != original->inverse)
				Reject(after.target, _("The linked rectangle changed polarity or drawing scale."));
		}
	}
	else if (Command(before, before.origin) != Command(after, after.origin) ||
			 Command(before, clip(before)) != Command(after, clip(after)))
		Reject(after.target, _("The fixed clip or origin changed."));
}

bool SimpleText(std::string_view text) {
	for (size_t i = 0; i < text.size();) {
		auto cp = agi::unicode::next(text, i);
		if (cp < 0 || (u_iscntrl(cp) && cp != 0x200d) || u_hasBinaryProperty(cp, UCHAR_BIDI_CONTROL)) return false;
		auto direction = u_charDirection(cp);
		if (direction == U_RIGHT_TO_LEFT || direction == U_RIGHT_TO_LEFT_ARABIC || direction == U_ARABIC_NUMBER)
			return false;
		switch (u_getIntPropertyValue(cp, UCHAR_SCRIPT)) {
			case USCRIPT_COMMON:
			case USCRIPT_INHERITED:
			case USCRIPT_LATIN:
			case USCRIPT_GREEK:
			case USCRIPT_CYRILLIC:
			case USCRIPT_HAN:
			case USCRIPT_HIRAGANA:
			case USCRIPT_KATAKANA:
			case USCRIPT_HANGUL: break;
			default: return false;
		}
	}
	return true;
}

std::vector<std::string> Split(EventCapture& capture, AssDialogue const& line, Source const& source,
							   std::vector<std::string>& measurements) {
	// Hard spaces have the same byte length as their UTF-8 replacement. All
	// other accepted bytes map one-to-one within each individual source run.
	auto const& first = source.views.front();
	std::string visible;
	std::vector<size_t> starts;
	for (auto const& run : first.runs) {
		starts.push_back(visible.size());
		auto raw = first.tree->Slice(run.text);
		for (size_t i = 0; i < raw.size(); ++i) {
			if (raw[i] == '\\' && i + 1 < raw.size()) {
				auto escape = agi::ass::ClassifyTextEscape(raw[i + 1]);
				if (escape == agi::ass::TextEscape::HardSpace) {
					visible += "\xc2\xa0";
					++i;
					continue;
				}
				if (escape != agi::ass::TextEscape::Unrecognized || raw[i + 1] == '{' || raw[i + 1] == '}')
					throw Refusal(_("Line breaks and ambiguous escapes cannot be split."));
			}
			visible += raw[i];
		}
	}
	starts.push_back(visible.size());
	if (!SimpleText(visible))
		throw Refusal(_("The text contains controls or requires contextual shaping or bidirectional layout."));
	std::vector<std::string> units;
	size_t index = 0;
	for (auto cluster : agi::unicode::graphemes(visible)) {
		bool space = cluster == " " || cluster == "\xc2\xa0";
		auto begin = static_cast<size_t>(cluster.data() - visible.data());
		auto end = begin + cluster.size();
		while (starts[index + 1] <= begin) ++index;
		// Keep all non-text bytes, including late line-scoped tags and resets.
		// A cluster can cross several style changes, so retain each intersection.
		std::string unit;
		size_t cursor = 0;
		std::vector<TextSpan> spans;
		for (size_t j = 0; j < first.runs.size(); ++j) {
			auto span = first.runs[j].text;
			unit.append(first.tree->Source(), cursor, span.start - cursor);
			cursor = span.End();
			if (j < index || starts[j] >= end) continue;
			auto left = std::max(begin, starts[j]);
			auto part = TextSpan{.start = span.start + (left - starts[j]), .length = std::min(end, starts[j + 1]) - left};
			unit += first.tree->Slice(part);
			spans.push_back(part);
		}
		unit.append(first.tree->Source(), cursor);
		auto candidate = Read(capture, line, unit, true);
		for (size_t i = 0; i < targets.size(); ++i) {
			auto const& before = source.views[i];
			auto const& after = candidate.views[i];
			CheckLine(before, after, Rewrite::Split);
			if (after.runs.size() != spans.size()) Reject(after.target, _("Splitting changed the text runs."));
			for (size_t j = 0; j < spans.size(); ++j) {
				if (after.tree->Slice(after.runs[j].text) != before.tree->Slice(spans[j]))
					Reject(after.target, _("Splitting changed the grapheme text."));
				CheckRun(before, index + j, after.runs[j]);
			}
		}
		measurements.push_back(unit);
		units.push_back(space ? std::string{} : std::move(unit));
	}
	return units;
}

std::string Number(double value) {
	if (!InRange(value)) throw Refusal(_("The requested coordinate or angle is out of range."));
	if (value == 0) return "0";
	std::array<char, 384> buffer;
	auto converted = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value, std::chars_format::fixed);
	if (converted.ec != std::errc{}) throw Refusal(_("Cannot encode the requested coordinate or angle."));
	return {buffer.data(), converted.ptr};
}

std::string Move(Source const& source, Point p, bool fix_x, bool fix_y) {
	auto text = source.tree->Source();
	if (!source.position) {
		if (fix_x || fix_y) throw Refusal(_("Fixing an axis requires an explicit position."));
		return RewritePlacement(std::move(text), "\\pos(" + Number(p.x) + "," + Number(p.y) + ")");
	}
	auto const& view = source.views.front();
	auto const& slots = view.tree->Tags()[view.position->source].slots;
	auto replace = [&](size_t i, double value) {
		auto raw = view.tree->Slice(slots[i]);
		auto start = raw.find_first_not_of(" \t");
		text.replace(slots[i].start + start, raw.find_last_not_of(" \t") - start + 1, Number(value));
	};
	if (!fix_y && source.position->y != p.y) replace(1, p.y);
	if (!fix_x && source.position->x != p.x) replace(0, p.x);
	return text;
}

double LayoutAspect(AssFile const& file) {
	int w, h, lw, lh;
	file.GetResolution(ScriptResolutionType::PlayRes, w, h);
	file.GetLayoutResolution(lw, lh);
	if (w <= 0 || h <= 0) throw Refusal(_("The script resolution is invalid."));
	return lw > 0 && lh > 0 ? static_cast<double>(lw) * h / (static_cast<double>(lh) * w) : 1.;
}

std::string Link(AssFile const& file, Source const& source, std::string const& text, Point position,
				 std::optional<double> angle, double layout_aspect) {
	if (!source.position) throw Refusal(_("Linking a clip or origin requires an explicit position."));
	auto old = *source.position;
	drawing::Matrix3x2 matrix;
	if (angle) {
		auto original = source.views.front().runs.front().attributes.angle_z.number;
		for (auto const& view : source.views) {
			for (auto const& run : view.runs) {
				if (!original || run.attributes.angle_z.number != original ||
					!(run.scale_x.number > 0 && run.scale_y.number > 0) || run.font.family.get().starts_with('@'))
					Reject(view.target,
						   _("Rotating a linked clip requires one static horizontal pose with positive scale."));
			}
		}
		double aspect = layout_aspect > 0 ? layout_aspect : LayoutAspect(file);
		// With unchanged scale and an implicit origin the scale factors cancel
		// in after * inverse(before). Rotate the offset in layout coordinates.
		double theta = (*original - *angle) * std::numbers::pi / 180;
		matrix.m11 = matrix.m22 = std::cos(theta);
		matrix.m12 = std::sin(theta) * aspect;
		matrix.m21 = -std::sin(theta) / aspect;
	}
	auto mapped = drawing::TransformPoint(old, matrix);
	matrix.dx = position.x - mapped.x;
	matrix.dy = position.y - mapped.y;
	auto linked = PreparedAffineGeometry(text).Transform(matrix, true);
	if (!linked.success) throw Refusal(_(linked.error));
	return std::move(linked.text);
}
}

namespace {
using drawing::Matrix3x2;
using drawing::Rect;
struct DrawingPose {
	TextSpan span;
	int scale;
	double x, y, angle, baseline;
	int alignment;
	bool operator==(DrawingPose const&) const = default;
	[[nodiscard]] Point AnchorOffset(PathData const& path) const {
		Rect b;
		if (!TryGetControlPointBounds(path, b)) throw Refusal(_("Missing control point bounds."));
		double ascent = std::max(0., b.height - baseline);
		return {.x = b.width * ((alignment - 1) % 3) * .5, .y = (ascent + std::max(0., baseline)) * (2 - (alignment - 1) / 3) * .5 - (baseline - b.height + ascent)};
	}
	[[nodiscard]] Matrix3x2 Linear(double aspect) const {
		double a = -angle * std::numbers::pi / 180;
		return {.m11 = x * std::cos(a), .m12 = x * std::sin(a) * aspect, .m21 = -y * std::sin(a) / aspect, .m22 = y * std::cos(a)};
	}
};
DrawingPose Pose(Source const& source) {
	if (source.origin) throw Refusal(_("An independent origin prevents editing in screen coordinates."));
	std::optional<DrawingPose> result;
	for (auto const& view : source.views) {
		if (view.runs.size() != 1) throw Refusal(_("Mixed drawings require local editing."));
		auto const& r = view.runs.front();
		double scale = r.cursor.drawing.number.value_or(0);
		if (!(scale >= 1 && scale <= 31 && std::trunc(scale) == scale && r.scale_x.number > 0 && r.scale_y.number > 0 && r.attributes.angle_z.number && r.cursor.baseline.number)) throw Refusal(_("Unresolved drawing pose."));
		DrawingPose p{.span = r.text, .scale = static_cast<int>(scale), .x = *r.scale_x.number / 100, .y = *r.scale_y.number / 100, .angle = *r.attributes.angle_z.number, .baseline = std::ldexp(*r.cursor.baseline.number, 1 - static_cast<int>(scale)), .alignment = static_cast<int>(*view.alignment.number)};
		if (result && *result != p) throw Refusal(_("The renderers disagree about the drawing pose."));
		result = p;
	}
	return *result;
}
Point DrawingAnchor(AssFile const& file, AssDialogue const& line, Source const& source, int alignment) {
	if (source.position) return *source.position;
	if (source.style_index < 0 || static_cast<size_t>(source.style_index) >= file.Styles.size()) throw Refusal(_("Cannot resolve drawing margins."));
	auto const& style = *std::next(file.Styles.begin(), source.style_index);
	int width, height;
	file.GetResolution(width, height);
	auto p = DefaultAnchor(width, height, alignment, ResolveMargins(line.Margin, style.Margin));
	return {.x = p.x, .y = p.y};
}
enum class Projection : std::uint8_t {
	Write,
	LivePreview
};
std::string Encode(PathData const& p, int scale, double *rounding_error = nullptr, Projection projection = Projection::Write) {
	double factor = std::ldexp(1., scale - 1);
	double grid = factor * 64;
	double maximum = 0;
	auto quantized = [&](Point point) {
		if (!InRange(point.x * factor) || !InRange(point.y * factor)) throw Refusal(_("Drawing exceeds the D6 coordinate range."));
		Point rounded{.x = std::round(point.x * grid) / grid, .y = std::round(point.y * grid) / grid};
		maximum = std::max({maximum, std::abs(point.x - rounded.x), std::abs(point.y - rounded.y)});
		return rounded;
	};
	Point start{}, last{};
	using drawing::PathVerb;
	for (auto const& cmd : p.commands) {
		if (cmd.verb == PathVerb::MoveTo) {
			start = last = cmd.p1;
			quantized(start);
			continue;
		}
		auto end = cmd.verb == PathVerb::Close ? start : cmd.verb == PathVerb::CubicTo ? cmd.p3
													 : cmd.verb == PathVerb::LineTo    ? cmd.p1
																					   : cmd.p2;
		auto q = quantized(end);
		bool collapsed = drawing::SamePoint(q, quantized(last), 0);
		bool distinct = !drawing::SamePoint(last, end, 0);
		auto control = [&](Point point) {
			auto rounded = quantized(point);
			collapsed &= drawing::SamePoint(q, rounded, 0);
			distinct |= !drawing::SamePoint(end, point, 0);
		};
		if (cmd.verb == PathVerb::CubicTo) control(cmd.p2);
		if (cmd.verb == PathVerb::CubicTo || cmd.verb == PathVerb::QuadTo || cmd.verb == PathVerb::ConicTo) control(cmd.p1);
		if (projection == Projection::Write && collapsed && distinct) throw Refusal(_("A short edge would collapse at this drawing level. Keep the original scale."));
		last = end;
	}
	if (rounding_error) *rounding_error = std::max(*rounding_error, maximum);
	// A moving intersection can transiently create a sub-grid edge. Render the
	// quantized draft without making it eligible for a document edit.
	if (projection == Projection::LivePreview) return SerializeAssFilled(p);
	auto text = SerializeAssFilled(TransformPath(p, {.m11 = factor, .m22 = factor}));
	auto read = Import(text, scale, true);
	auto contours = [](PathData const& data) { return std::ranges::count(data.commands, PathVerb::MoveTo, &drawing::PathCommand::verb); };
	if (read.different || contours(p) != contours(read.data)) throw Refusal(_("Drawing conversion would lose a contour or change renderer coordinates."));
	// Rounding can connect a hole to the exterior without collapsing any edge or removing a move.
	if (maximum > 0 && contours(p) > 1) {
		using aegisub::drawing::SimplifyFill;
		if (contours(SimplifyFill(p, false)) != contours(SimplifyFill(read.data, false)))
			throw Refusal(_("Rounding would join or separate filled contours. Keep the original drawing level."));
	}
	return text;
}
}
namespace {
std::pair<TextSpan, int> LocalSpan(Source const& source, size_t caret) {
	std::optional<std::pair<TextSpan, int>> selected;
	for (auto const& view : source.views) {
		auto run = std::ranges::find_if(view.runs, [&](Run const& r) { return r.text.start <= caret && caret < r.text.End(); });
		if (run == view.runs.end() || source.origin) throw Refusal(_("Place the caret inside a drawing."));
		double scale = run->cursor.drawing.number.value_or(0);
		if (!(scale >= 1 && scale <= 31 && scale == std::trunc(scale))) throw Refusal(_("Invalid local drawing scale."));
		auto span = std::pair{run->text, static_cast<int>(scale)};
		if (selected && *selected != span) throw Refusal(_("The renderers disagree about the drawing span."));
		selected = span;
	}
	return *selected;
}
}
PathData LocalDrawing(AssFile const& file, AssDialogue const& line, size_t caret) {
	auto capture = CaptureStyles(file);
	auto source = Read(capture, line, line.Text.get(), false);
	auto [span, scale] = LocalSpan(source, caret);
	auto result = Import(source.tree->Slice(span), scale, false);
	if (result.different) throw Refusal(_("The renderers disagree about the drawing coordinates."));
	return std::move(result.data);
}
std::string ReplaceLocalDrawing(AssFile const& file, AssDialogue const& line, size_t caret, PathData const& path) {
	auto capture = CaptureStyles(file);
	auto source = Read(capture, line, line.Text.get(), false);
	auto [span, scale] = LocalSpan(source, caret);
	if (Import(source.tree->Slice(span), scale, false).different) throw Refusal(_("Ambiguous local drawing."));
	auto data = Encode(path, scale);
	auto text = line.Text.get();
	text.replace(span.start, span.length, data);
	auto candidate = Read(capture, line, text, false);
	auto [after, level] = LocalSpan(candidate, span.start);
	if (level != scale || after.start != span.start || candidate.tree->Slice(after) != data) throw Refusal(_("Local drawing boundaries changed."));
	return text;
}
static std::string ProjectNewDrawing(AssFile const& file, AssDialogue const& line, PathData const& path, std::optional<Point> anchor, agi::Color const *color, double *rounding_error, Projection projection) {
	Rect b;
	if (!TryGetBounds(path, b) || !(b.width > 0 && b.height > 0)) throw Refusal(_("Draw a filled shape first."));
	if (anchor) {
		b.x = anchor->x;
		b.y = anchor->y;
	}
	auto capture = CaptureStyles(file);
	// A new event inherits its style, never the source line's inline overrides.
	auto events = capture.CaptureTargets(line, ParseDialogueText("", LeafMode::Omit), targets);
	auto needs = [&](Fields field, double value) {
		return std::ranges::any_of(events, [&](auto const& event) { return event.context.event.Number(field) != value; });
	};
	std::string text = "{";
	if (needs(field::Alignment, 7)) text += "\\an7";
	text += "\\pos(" + Number(b.x) + "," + Number(b.y) + ")";
	if (color) {
		if (needs(field::Color1, color->r + (color->g << 8) + (color->b << 16))) text += "\\1c" + color->GetAssOverrideFormatted();
		if (needs(field::Alpha1, color->a)) {
			constexpr std::string_view hex = "0123456789ABCDEF";
			text += "\\1a&H";
			text += hex[color->a >> 4];
			text += hex[color->a & 15];
			text += '&';
		}
	}
	if (needs(field::ScaleX, 100)) text += "\\fscx100";
	if (needs(field::ScaleY, 100)) text += "\\fscy100";
	if (needs(field::RotateZ, 0)) text += "\\frz0";
	auto local = TransformPath(path, {.dx = -b.x, .dy = -b.y});
	text += "\\p1}" + Encode(local, 1, rounding_error, projection) + "{\\p0}";
	if (projection == Projection::LivePreview) return text;
	auto candidate = Read(capture, line, text, false);
	auto pose = Pose(candidate);
	if (pose.scale != 1 || pose.x != 1 || pose.y != 1 || pose.angle != 0 || pose.baseline != 0 || pose.alignment != 7) throw Refusal(_("Cannot place the new drawing."));
	return text;
}
std::string PreviewLiveDrawing(AssFile const& file, AssDialogue const& line, PathData const& path) {
	return ProjectNewDrawing(file, line, path, {}, nullptr, nullptr, Projection::LivePreview);
}
std::string NewDrawing(AssFile const& file, AssDialogue const& line, PathData const& path, std::optional<Point> anchor, agi::Color const *color, double *rounding_error) {
	return ProjectNewDrawing(file, line, path, anchor, color, rounding_error, Projection::Write);
}
std::string ReplaceDrawing(AssFile const& file, AssDialogue const& line, PathData const& path, bool pin) {
	auto capture = CaptureStyles(file);
	auto source = Read(capture, line, line.Text.get(), false);
	auto pose = Pose(source);
	auto original = Import(source.tree->Slice(pose.span), pose.scale, false);
	if (original.different) throw Refusal(_("The renderers disagree about the source drawing."));
	auto old = pose.AnchorOffset(original.data);
	auto pos = DrawingAnchor(file, line, source, pose.alignment);
	auto m = pose.Linear(LayoutAspect(file));
	double det = pose.x * pose.y;
	Matrix3x2 inv{.m11 = m.m22 / det, .m12 = -m.m12 / det, .m21 = -m.m21 / det, .m22 = m.m11 / det};
	auto shift = TransformPoint(pos, inv);
	inv.dx = old.x - shift.x;
	inv.dy = old.y - shift.y;
	auto local = TransformPath(path, inv);
	auto encoded = Encode(local, pose.scale);
	auto text = line.Text.get();
	text.replace(pose.span.start, pose.span.length, encoded);
	auto candidate = Read(capture, line, text, false);
	if (pin) {
		auto next = pose.AnchorOffset(Import(encoded, pose.scale, false).data);
		auto delta = TransformPoint({.x = next.x - old.x, .y = next.y - old.y}, m);
		if (delta.x != 0 || delta.y != 0) {
			text = Move(candidate, {.x = pos.x + delta.x, .y = pos.y + delta.y}, false, false);
			candidate = Read(capture, line, text, false);
		}
	}
	auto after = Pose(candidate);
	if (candidate.tree->Slice(after.span) != encoded) throw Refusal(_("Drawing boundaries changed."));
	return text;
}
std::string ShadedPreview(std::string text) {
	auto tree = ParseDialogueText(text, LeafMode::Omit);
	// Reapply after each override block, including resets and explicit alpha tags.
	for (auto const& block : tree->Blocks() | std::views::reverse)
		if (block.kind == BlockKind::Text || block.kind == BlockKind::Drawing)
			text.insert(block.span.start, R"({\alpha&H80&})");
	return text;
}

namespace {
bool HasAnimatedClip(std::span<ass::Operation const> ops) {
	return std::ranges::any_of(ops, [](auto const& op) { return op.transform && (op.writes & field::Clip); });
}
}
std::string BypassClip(AssDialogue const& line, ClipSlot slot) {
	if (slot == ClipSlot::Automatic) throw Refusal(_("Select a clip type."));
	auto const& text = line.Text.get();
	std::optional<std::string> result;
	for (auto target : targets) {
		SyntaxTree tree(text, target == Target::Libass ? TextSyntax::Libass : TextSyntax::VSFilter, LeafMode::Omit);
		auto ops = Bind(tree, target);
		if (!SelectClips(tree, ops).exact || !tree.Diagnostics().empty()) throw Refusal(_("Ambiguous clip."));
		auto candidate = text;
		// A shadowed clip of the same type would become active if left behind.
		for (auto const& op : ops | std::views::reverse) {
			if (!op.definition || (op.definition->name != "clip" && op.definition->name != "iclip")) continue;
			if ((op.parameters.size() == 4) != (slot == ClipSlot::Rectangle)) continue;
			if (op.transform) throw Refusal(_("Animated clip."));
			candidate.erase(op.consumed.start, op.consumed.length);
		}
		if (result && *result != candidate) throw Refusal(_("The renderers disagree about the clip."));
		result = std::move(candidate);
	}
	return *result;
}

std::string SetRectangleClip(AssDialogue const& line, PathData const& path) {
	auto const& cmds = path.commands;
	using drawing::PathVerb;
	if ((cmds.size() != 4 && (cmds.size() != 5 || cmds.back().verb != PathVerb::Close)) || cmds.front().verb != PathVerb::MoveTo)
		throw Refusal(_("Expected one rectangle."));
	std::array<int, 4> edges{};
	for (size_t i = 0; i < 4; ++i) {
		auto p = cmds[i].p1, q = cmds[(i + 1) % 4].p1;
		if ((i && cmds[i].verb != PathVerb::LineTo) || (p.x == q.x) == (p.y == q.y) || !InRange(p.x) || !InRange(p.y) || std::trunc(p.x) != p.x || std::trunc(p.y) != p.y ||
			(p.x == q.x) == (q.x == cmds[(i + 2) % 4].p1.x)) throw Refusal(_("Rectangle clips require axis-aligned integer edges."));
	}
	auto a = cmds[0].p1, b = cmds[2].p1;
	edges = {static_cast<int>(std::min(a.x, b.x)), static_cast<int>(std::min(a.y, b.y)), static_cast<int>(std::max(a.x, b.x)), static_cast<int>(std::max(a.y, b.y))};
	std::optional<std::string> result;
	for (auto target : targets) {
		auto syntax = target == Target::Libass ? TextSyntax::Libass : TextSyntax::VSFilter;
		auto text = line.Text.get();
		SyntaxTree tree(text, syntax, LeafMode::Omit);
		auto ops = Bind(tree, target);
		auto masks = SelectClips(tree, ops);
		if (!masks.exact || !masks.rectangle_edges || !tree.Diagnostics().empty() || HasAnimatedClip(ops)) throw Refusal(_("Select a static rectangle clip."));
		for (size_t i = 4; i-- > 0;) {
			auto span = masks.rectangle->parameters[i];
			text.replace(span.start, span.length, std::to_string(edges[i]));
		}
		SyntaxTree check(text, syntax, LeafMode::Omit);
		auto bound = Bind(check, target);
		auto after = SelectClips(check, bound);
		if (!after.exact || after.rectangle_edges != edges || (result && *result != text)) throw Refusal(_("Cannot preserve clip priority."));
		result = std::move(text);
	}
	return *result;
}

std::string SetVectorClip(AssDialogue const& line, PathData const& path, bool inverse) {
	auto text = line.Text.get();
	std::optional<std::string> result;
	for (auto target : targets) {
		SyntaxTree tree(text, target == Target::Libass ? TextSyntax::Libass : TextSyntax::VSFilter, LeafMode::Omit);
		auto ops = Bind(tree, target);
		auto masks = SelectClips(tree, ops);
		if (!masks.exact || !tree.Diagnostics().empty() || HasAnimatedClip(ops)) throw Refusal(_("Ambiguous or animated clip."));
		auto candidate = text;
		auto data = Encode(path, masks.path_scale);
		if (masks.path) {
			auto span = masks.path->parameters.back();
			if (Import(tree.Slice(span), masks.path_scale, true).different) throw Refusal(_("Ambiguous source clip."));
			candidate.replace(span.start, span.length, data);
		}
		else
			candidate.insert(0, std::string(inverse ? "{\\iclip(" : "{\\clip(") + data + ")}");
		SyntaxTree check(candidate, target == Target::Libass ? TextSyntax::Libass : TextSyntax::VSFilter, LeafMode::Omit);
		auto bound = Bind(check, target);
		auto after = SelectClips(check, bound);
		if (!after.exact || !after.path || check.Slice(after.path->parameters.back()) != data || after.rectangle_edges != masks.rectangle_edges || after.path_scale != masks.path_scale || (result && *result != candidate)) throw Refusal(_("Cannot preserve clip priority."));
		result = std::move(candidate);
	}
	return *result;
}

Imported Reference(AssFile const& file, AssDialogue const& line, bool body, ClipSlot slot, bool *inverse) {
	using namespace agi::ass::drawing;
	Imported imported{};
	if (!body) {
		auto parsed = ParseDialogueText(line.Text.get(), LeafMode::Omit);
		auto libass = TargetView(parsed, Target::Libass);
		auto vs = TargetView(parsed, Target::VSFilter);
		auto const& tree = *libass;
		auto ops = ass::Bind(tree, ass::Target::Libass);
		auto masks = ass::SelectClips(tree, ops);
		auto vs_ops = Bind(*vs, Target::VSFilter);
		auto other = SelectClips(*vs, vs_ops);
		if (HasAnimatedClip(ops) || HasAnimatedClip(vs_ops)) throw Refusal(_("Animated clips cannot be extracted as static paths."));
		auto match = [](ass::Operation const *a, ass::Operation const *b) { return a && b ? a->consumed == b->consumed && a->parameters == b->parameters && a->definition->name == b->definition->name : a == b; };
		if (!masks.exact || !other.exact || masks.rectangle_edges != other.rectangle_edges || masks.path_scale != other.path_scale || !match(masks.path, other.path) || !match(masks.rectangle, other.rectangle)) throw Refusal(_("The clip is ambiguous or the renderers disagree about it."));
		if (masks.path && slot != ClipSlot::Rectangle) {
			if (inverse) *inverse = masks.path->definition->name == "iclip";
			imported = Import(tree.Slice(masks.path->parameters.back()), masks.path_scale, true);
		}
		else if (masks.rectangle_edges && slot != ClipSlot::Vector) {
			if (inverse) *inverse = masks.rectangle->definition->name == "iclip";
			auto [x, y, r, b] = *masks.rectangle_edges;
			if (x >= r || y >= b) throw Refusal(_("The rectangle clip is empty."));
			double l = x, t = y, right = r, bottom = b;
			imported.data.commands = {{.verb = PathVerb::MoveTo, .p1 = {.x = l, .y = t}},
									  {.verb = PathVerb::LineTo, .p1 = {.x = right, .y = t}},
									  {.verb = PathVerb::LineTo, .p1 = {.x = right, .y = bottom}},
									  {.verb = PathVerb::LineTo, .p1 = {.x = l, .y = bottom}},
									  {.verb = PathVerb::Close}};
		}
		else
			throw Refusal(slot == ClipSlot::Rectangle ? _("No rectangle clip was found.") : slot == ClipSlot::Vector ? _("No vector clip was found.")
																													 : _("No clip was found."));
	}
	else {
		auto capture = CaptureStyles(file);
		auto source = Read(capture, line, line.Text.get(), false);
		auto pose = Pose(source);
		imported = Import(source.tree->Slice(pose.span), pose.scale, false);
		auto m = pose.Linear(LayoutAspect(file));
		auto offset = TransformPoint(pose.AnchorOffset(imported.data), m);
		auto anchor = DrawingAnchor(file, line, source, pose.alignment);
		m.dx = anchor.x - offset.x;
		m.dy = anchor.y - offset.y;
		imported.data = TransformPath(std::move(imported.data), m);
	}
	Path validate(imported.data);
	return imported;
}

Inspection Inspect(AssFile const& file, AssDialogue const& line, bool split) {
	try {
		auto capture = CaptureStyles(file);
		auto source = Read(capture, line, line.Text.get(), split);
		Inspection result{.position = source.position, .clip = source.clip, .origin = source.origin};
		result.units =
			split ? Split(capture, line, source, result.measurement_units) : std::vector<std::string>{line.Text.get()};
		result.alignment = static_cast<int>(*source.views.front().alignment.number);
		result.angle = source.views.front().runs.front().attributes.angle_z.number;
		for (auto const& view : source.views)
			for (auto const& run : view.runs)
				if (run.attributes.angle_z.number != result.angle) result.angle.reset();
		return result;
	}
	catch (Refusal const& error) {
		return {.error = error.what()};
	}
}

Placement ScaleWidth(AssFile const& file, AssDialogue const& line, double factor) {
	try {
		auto capture = CaptureStyles(file);
		auto source = Read(capture, line, line.Text.get(), true);
		auto original = source.views.front().runs.front().scale_x.number;
		if (!original || !(*original > 0 && factor > 0) || source.origin)
			throw Refusal(_("Cannot fit this event to the path."));
		double scale = *original * factor;
		auto pose = BindPose(source.tree, field::ScaleX);
		auto text =
			RewritePose(pose, {.replace = field::ScaleX, .run = "\\fscx" + Number(scale), .order = PoseUpdate::Order::After})
				.text;
		auto candidate = Read(capture, line, text, true);
		for (size_t i = 0; i < targets.size(); ++i) {
			auto const& before = source.views[i];
			auto const& after = candidate.views[i];
			CheckLine(before, after, Rewrite::Scale);
			if (before.runs.size() != after.runs.size()) Reject(after.target, _("The number of text runs changed."));
			for (size_t j = 0; j < before.runs.size(); ++j) {
				if (before.runs[j].scale_x.number != original ||
					before.tree->Slice(before.runs[j].text) != after.tree->Slice(after.runs[j].text))
					Reject(after.target, _("Fitting requires a uniform horizontal scale."));
				CheckRun(before, j, after.runs[j], {}, scale);
			}
		}
		return {.text = std::move(text)};
	}
	catch (std::invalid_argument const& e) {
		return {.error = e.what()};
	}
}

Placement Place(AssFile const& file, AssDialogue const& line, Point position, bool fix_x, bool fix_y,
				std::optional<double> angle, bool link, double layout_aspect) {
	try {
		auto capture = CaptureStyles(file);
		auto source = Read(capture, line, line.Text.get(), false);
		if (source.origin && angle) throw Refusal(_("Tangent rotation is unavailable with an explicit origin."));
		auto text = Move(source, position, fix_x, fix_y);
		if (fix_x) position.x = source.position->x;
		if (fix_y) position.y = source.position->y;
		if (angle) {
			auto pose = BindPose(ParseDialogueText(text, LeafMode::Omit), field::RotateZ);
			text = RewritePose(
					   pose, {.replace = field::RotateZ, .run = "\\frz" + Number(*angle), .order = PoseUpdate::Order::After})
					   .text;
		}
		if (link && (source.clip || source.origin)) text = Link(file, source, text, position, angle, layout_aspect);
		auto candidate = Read(capture, line, text, false);
		if (source.clip != candidate.clip || source.origin != candidate.origin)
			throw Refusal(_("An attachment was lost or introduced."));
		for (size_t i = 0; i < targets.size(); ++i) {
			auto const& before = source.views[i];
			auto const& after = candidate.views[i];
			CheckLine(before, after, Rewrite::Place, link);
			if (!after.position || after.position->x != position.x || after.position->y != position.y)
				Reject(after.target, _("The written position does not match the requested anchor."));
			if (before.runs.size() != after.runs.size()) Reject(after.target, _("The number of text runs changed."));
			for (size_t j = 0; j < before.runs.size(); ++j) {
				if (before.tree->Slice(before.runs[j].text) != after.tree->Slice(after.runs[j].text))
					Reject(after.target, _("The event text changed."));
				CheckRun(before, j, after.runs[j], angle);
			}
		}
		return {.text = std::move(text)};
	}
	catch (std::invalid_argument const& error) {
		return {.error = error.what()};
	}
}
}
