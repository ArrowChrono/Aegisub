#include "path_layout.h"

#include "geometry_edit.h"
#include "workspace.h"
#include "../ass_dialogue.h"
#include "../ass_file.h"
#include "../ass_style.h"
#include "../translation_service.h"

#include <libaegisub/ass/text.h>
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
		int w, h, lw, lh;
		file.GetResolution(ScriptResolutionType::PlayRes, w, h);
		file.GetLayoutResolution(lw, lh);
		if (w <= 0 || h <= 0) throw Refusal(_("The script resolution is invalid."));
		double aspect = layout_aspect > 0  ? layout_aspect
						: lw > 0 && lh > 0 ? static_cast<double>(lw) * h / (static_cast<double>(lh) * w)
										   : 1;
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

Imported Reference(AssFile const& file, AssDialogue const& line, bool body) {
	using namespace agi::ass::drawing;
	Imported imported{};
	if (!body) {
		ass::SyntaxTree tree(line.Text.get(), ass::TextSyntax::Literal, ass::LeafMode::Omit);
		auto ops = ass::Bind(tree, ass::Target::Libass);
		auto masks = ass::SelectClips(tree, ops);
		if (!masks.exact) throw std::invalid_argument("clip");
		if (masks.path)
			imported = Import(tree.Slice(masks.path->parameters.back()), masks.path_scale, true);
		else if (masks.rectangle_edges) {
			auto [x, y, r, b] = *masks.rectangle_edges;
			double l = x, t = y, right = r, bottom = b;
			imported.data.commands = {{.verb = PathVerb::MoveTo, .p1 = {.x = l, .y = t}},
									  {.verb = PathVerb::LineTo, .p1 = {.x = right, .y = t}},
									  {.verb = PathVerb::LineTo, .p1 = {.x = right, .y = bottom}},
									  {.verb = PathVerb::LineTo, .p1 = {.x = l, .y = bottom}},
									  {.verb = PathVerb::Close}};
		}
		else
			throw std::invalid_argument("clip");
	}
	else {
		auto capture = CaptureStyles(file);
		auto source = Read(capture, line, line.Text.get(), false);
		if (!source.position) throw std::invalid_argument("anchor");
		auto const& first = source.views.front();
		for (auto const& view : source.views) {
			if (view.runs.size() != 1 || view.alignment.number != first.alignment.number)
				throw std::invalid_argument("drawing");
			auto const& run = view.runs.front();
			if (!(run.cursor.drawing.number > 0) || run.cursor.drawing.number != first.runs.front().cursor.drawing.number ||
				run.cursor.baseline.number != 0 || run.attributes.angle_z.number != 0 || run.scale_x.number != 100 ||
				run.scale_y.number != 100 || run.text != first.runs.front().text)
				throw std::invalid_argument("pose");
		}
		auto const& run = first.runs.front();
		imported = Import(first.tree->Slice(run.text), static_cast<int>(*run.cursor.drawing.number), false);
		Rect bounds;
		if (!TryGetBounds(imported.data, bounds)) throw std::invalid_argument("bounds");
		int alignment = static_cast<int>(*first.alignment.number);
		imported.data =
			TransformPath(std::move(imported.data),
						  {.dx = source.position->x - bounds.x - bounds.width * ((alignment - 1) % 3) * .5,
						   .dy = source.position->y - bounds.y - bounds.height * (2 - (alignment - 1) / 3) * .5});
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
