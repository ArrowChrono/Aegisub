#include "perspective_ass_state.h"

#include "ass/semantics.h"
#include "ass/workspace.h"
#include "ass_compat.h"
#include "ass_override_visit.h"
#include "ass_font_state.h"
#include "ass_style.h"
#include "ass_style_resolution.h"
#include "ass/command_scan.h"

#include <libaegisub/ass/text.h>
#include <libaegisub/string_utils.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace perspective {
namespace {

struct WorkingState {
	EvaluatedTransformState transform;
	aegisub::ass::StyleValues defaults;
	bool style_valid = true;
	bool position_explicit = false;
	int border_style = 1;
	int drawing_scale = 0;
	double drawing_baseline_offset = 0.0;
	int event_wrap_style = 0;
	aegisub::ass::AssFontStateEvaluator font;
	double spacing = 0.0;
	bool underline = false;
	bool strikeout = false;
	int wrap_style = 0;
	double available_wrap_width = 0.0;
};

// Recovered layout only blocks otherwise writable lines. Preserve earlier
// motion, animation and reset diagnostics in both preview and rewrite.
struct Recovery {
	bool geometry = false;
	bool preview_only = false;
};

struct RawTag {
	std::size_t begin = 0;
	std::size_t end = 0;
	std::string raw;
	aegisub::ass::Fields writes = 0;
	bool valid = false;
	bool contains_move = false;
	bool geometry_animation = false;
	bool named_reset = false;
};

struct OverrideSpan {
	std::size_t begin = 0;
	std::size_t end = 0;
};

struct ParsedOverrideSpan {
	OverrideSpan span;
	std::vector<RawTag> tags;
};

bool GapHasVisibleText(std::string_view gap) {
	for (std::size_t position = 0; position < gap.size(); ++position) {
		if (gap[position] == '{' && !agi::ass::IsEscapedOpening(gap, position)) {
			auto const close = gap.find('}', position + 1);
			if (close != std::string_view::npos) {
				position = close;
				continue;
			}
		}
		return true;
	}
	return false;
}

bool FinitePositive(double value) {
	return std::isfinite(value) && value > 0.0 && value <= MaxAbsCoordinate;
}

bool NearlyEqual(double left, double right) {
	double const scale = std::max({1.0, std::abs(left), std::abs(right)});
	return std::abs(left - right) <= 1.0e-9 * scale;
}

bool EquivalentRotation(double left, double right) {
	return std::abs(std::remainder(left - right, 360.0)) <= 1.0e-9;
}

bool SamePoint(Vec2 left, Vec2 right) {
	return NearlyEqual(left.x, right.x) && NearlyEqual(left.y, right.y);
}

bool SameOptionalPoint(std::optional<Vec2> const& left, std::optional<Vec2> const& right) {
	if (left.has_value() != right.has_value())
		return false;
	return !left || SamePoint(*left, *right);
}

bool SameTransform(EvaluatedTransformState const& left, EvaluatedTransformState const& right) {
	return left.alignment == right.alignment
		&& SamePoint(left.position, right.position)
		&& SameOptionalPoint(left.origin, right.origin)
		&& NearlyEqual(left.scale_x, right.scale_x)
		&& NearlyEqual(left.scale_y, right.scale_y)
		&& NearlyEqual(left.shear_x, right.shear_x)
		&& NearlyEqual(left.shear_y, right.shear_y)
		&& NearlyEqual(left.rotation_x, right.rotation_x)
		&& NearlyEqual(left.rotation_y, right.rotation_y)
		&& NearlyEqual(left.rotation_z, right.rotation_z)
		&& NearlyEqual(left.outline_x, right.outline_x)
		&& NearlyEqual(left.outline_y, right.outline_y)
		&& NearlyEqual(left.shadow_x, right.shadow_x)
		&& NearlyEqual(left.shadow_y, right.shadow_y);
}

bool SameRunState(WorkingState const& left, WorkingState const& right) {
	return SameTransform(left.transform, right.transform)
		&& left.border_style == right.border_style
		&& left.drawing_scale == right.drawing_scale
		&& NearlyEqual(left.drawing_baseline_offset, right.drawing_baseline_offset)
		&& left.font.Request().family == right.font.Request().family
		&& NearlyEqual(left.font.Request().height, right.font.Request().height)
		&& NearlyEqual(left.spacing, right.spacing)
		&& left.font.Request().effective_weight == right.font.Request().effective_weight
		&& left.font.Request().italic == right.font.Request().italic
		&& left.underline == right.underline
		&& left.strikeout == right.strikeout
		&& left.font.Request().charset == right.font.Request().charset
		&& left.wrap_style == right.wrap_style
		&& NearlyEqual(left.available_wrap_width, right.available_wrap_width);
}

bool FiniteTransform(EvaluatedTransformState const& state) {
	if (state.alignment < 1 || state.alignment > 9)
		return false;
	for (double const value : {
		state.position.x, state.position.y,
		state.scale_x, state.scale_y,
		state.shear_x, state.shear_y,
		state.rotation_x, state.rotation_y, state.rotation_z,
		state.outline_x, state.outline_y,
		state.shadow_x, state.shadow_y,
	}) {
		if (!std::isfinite(value) || std::abs(value) > MaxAbsCoordinate)
			return false;
	}
	return !state.origin || (std::isfinite(state.origin->x)
		&& std::isfinite(state.origin->y)
		&& std::abs(state.origin->x) <= MaxAbsCoordinate
		&& std::abs(state.origin->y) <= MaxAbsCoordinate);
}

Vec2 DefaultPosition(AssDialogue const& line, AssStyle const& style, Resolution resolution, int alignment) {
	auto const margins = aegisub::ass::ResolveMargins(line.Margin, style.Margin);
	auto const point = aegisub::ass::DefaultAnchor(resolution.width, resolution.height, alignment, margins);
	return {.x = point.x, .y = point.y};
}

void VisitGeometryChannels(WorkingState& state, auto const& apply) {
	using namespace aegisub::ass;
	auto& pose = state.transform;
	apply(field::ScaleX, pose.scale_x);
	apply(field::ScaleY, pose.scale_y);
	apply(field::ShearX, pose.shear_x);
	apply(field::ShearY, pose.shear_y);
	apply(field::RotateX, pose.rotation_x);
	apply(field::RotateY, pose.rotation_y);
	apply(field::RotateZ, pose.rotation_z);
	apply(field::BorderX, pose.outline_x);
	apply(field::BorderY, pose.outline_y);
	apply(field::ShadowX, pose.shadow_x);
	apply(field::ShadowY, pose.shadow_y);
	apply(field::Spacing, state.spacing);
}

AssStateError ResetToStyle(
	WorkingState& state,
	AssStyle const& style,
	AssDialogue const& line,
	Resolution play_resolution,
	std::int64_t capture_time_ms,
	bool preserve_line_wide) {
	if (style.alignment < 1 || style.alignment > 9)
		return AssStateError::InvalidAlignment;
	for (double const value : {
		style.scalex, style.scaley, style.angle, style.outline_w, style.shadow_w,
		style.fontsize, style.spacing,
	}) {
		if (!std::isfinite(value) || std::abs(value) > MaxAbsCoordinate)
			return AssStateError::NonFiniteStyle;
	}
	if (style.fontsize <= 0.0)
		return AssStateError::NonFiniteStyle;

	auto const line_alignment = state.transform.alignment;
	auto const line_position = state.transform.position;
	auto const line_origin = state.transform.origin;
	bool const line_position_explicit = state.position_explicit;
	state.defaults = aegisub::ass::ReadStyleValues(style);
	state.style_valid = true;
	state.position_explicit = false;
	if (preserve_line_wide) {
		state.font.SetCurrentStyle(aegisub::ass::MakeAssFontStyleBaseline(style));
	}
	state.underline = style.underline;
	state.strikeout = style.strikeout;
	auto const margins = aegisub::ass::ResolveMargins(line.Margin, style.Margin);
	state.available_wrap_width = play_resolution.width
		- static_cast<double>(margins[0])
		- static_cast<double>(margins[1]);
	state.transform = {};
	state.transform.event_time_ms = capture_time_ms;
	state.transform.alignment = style.alignment;
	state.transform.position = DefaultPosition(line, style, play_resolution, style.alignment);
	state.border_style = style.borderstyle;
	VisitGeometryChannels(state, [&](aegisub::ass::Fields key, double& value) {
		using namespace aegisub::ass;
		value = state.defaults.Number(key).value();
		// Style distances are unsigned. Explicit shadow axes can be signed.
		if (key & (field::Border | field::Shadow)) {
			value = std::max(0.0, value);
		}
	});
	if (preserve_line_wide) {
		state.transform.alignment = line_alignment;
		state.transform.position = line_position;
		state.transform.origin = line_origin;
		state.position_explicit = line_position_explicit;
	}
	return FiniteTransform(state.transform) ? AssStateError::None : AssStateError::NonFiniteStyle;
}

std::optional<double> NumberParameter(AssOverrideTag const& tag, std::size_t index) {
	if (index >= tag.Params.size() || tag.Params[index].omitted || tag.Params[index].empty)
		return std::nullopt;
	double value = 0.0;
	if (!AssCompat::ParseFloat(tag.Params[index].Get<std::string>(), value)
		|| !std::isfinite(value) || std::abs(value) > MaxAbsCoordinate)
		return std::nullopt;
	return value;
}

std::optional<int> IntegerParameter(AssOverrideTag const& tag, std::size_t index) {
	if (index >= tag.Params.size() || tag.Params[index].omitted || tag.Params[index].empty)
		return std::nullopt;
	int value = 0;
	if (!AssCompat::ParseInteger(tag.Params[index].Get<std::string>(), value))
		return std::nullopt;
	return value;
}

// Re-splits an override block's body with the libass-faithful scanner
// (aegisub::ass) and re-parses every tag span through the
// prototype table. AssOverrideTag's own span cut classifies by prefix
// without skipping spaces after the backslash, so "{\ frz30}" lands as
// junk there while libass renders frz 30; the canonical form -- backslash,
// name, parenthesized arguments -- restores the classification without
// touching the argument bytes.
// Recanonicalizes the nested tag list inside a \t argument region, keeping
// every non-tag byte verbatim. libass parses the nested list with the same
// space-skipping rule as the top level (ass_parse.c), so the prototype
// table's lazy AssDialogueBlockOverride::ParseTags only agrees with it when
// the nested bytes are already canonical -- without this,
// "\t(0,4000,\ frz30)" animated the line for libass while the evaluator and
// the animation check read the body as junk and let the line through as
// static.
std::string CanonicalizeTagRegion(std::string_view region, int depth);

// A compatible scalar can supply a preview without becoming a safe write site.
std::optional<std::string> CanonicalizeScalar(aegisub::ass::RawTag const& scanned, Recovery *recovery) {
	using namespace aegisub::ass;
	auto const *def = RecognizeEditorPrefix(scanned.name);
	if (def == nullptr) {
		return {};
	}
	auto const suffix = scanned.name.substr(def->name.size());
	bool const numeric_font = IsNumericFontField(def->writes);
	bool const cursor = def->writes == field::Drawing || def->writes == field::Baseline || def->writes == field::Wrap;
	bool const displaced = !suffix.empty() || scanned.args.substr(CommandPadding(scanned.args)).starts_with(',');
	if (def->name != "r" && !IsPoseAxis(def->writes) && !numeric_font && !(cursor && displaced)) {
		return {};
	}
	auto const value = def->name == "r" ? ReadResetName(scanned.Command(), Target::Libass).value()
	                                    : ScalarArgument(suffix, scanned.args);
	// A padded bare reset and an empty list can select the same style with different write permissions.
	bool const recovered = numeric_font ? displaced || (!value.empty() && !ParseTagNumber(value))
	                                    : def->name != "r" || (suffix.empty() && value.empty());
	if (recovery != nullptr && recovered) {
		recovery->preview_only |= cursor;
		recovery->geometry |= !cursor;
	}
	// Stripping an outer list can expose a second argument list to the font reader.
	if (numeric_font && def->writes != field::Underline && def->writes != field::Strike && value.find('(') != std::string_view::npos) {
		return "\\" + std::string(scanned.Command());
	}
	// Separate numbers from the name during longest-prefix lookup. A reset keeps literal spaces.
	return "\\" + std::string(def->name) + (def->name == "r" ? "" : " ") + std::string(value);
}

// Inspect placement before canonicalization can supply a missing close.
bool HasRecoveredGeometry(aegisub::ass::RawTag const& scanned) {
	using namespace aegisub::ass;
	if (scanned.name.starts_with("pos") || scanned.name.starts_with("org")) {
		return ExactPlacementArguments(scanned.Command()).empty();
	}
	if (scanned.has_paren || !scanned.name.starts_with('f')) {
		return false;
	}
	auto const *def = RecognizeEditorPrefix(scanned.name);
	if (def == nullptr || !IsPoseAxis(def->writes)) {
		return false;
	}
	// Only bare fsc is a standard two-axis reset.
	auto const suffix = scanned.name.substr(def->name.size());
	return CommandPadding(suffix) != suffix.size() && (def->writes == field::Scale || !ParseTagNumber(suffix));
}

bool HasCompleteCharset(aegisub::ass::RawTag const& scanned) {
	using namespace aegisub::ass;
	if (scanned.has_paren) {
		return scanned.name == "fe" && scanned.bytes.ends_with(')') && ParseTagInteger(scanned.args);
	}
	auto const raw = scanned.name.substr(2);
	return raw.empty() || ParseTagInteger(raw);
}

std::string CanonicalizeTagText(aegisub::ass::RawTag const& scanned, int depth, Recovery *recovery = nullptr) {
	using namespace aegisub::ass;
	// The font reader can recover an integer prefix. Require a complete
	// integer or a bare reset before using its layout for a rewrite.
	if (scanned.name.starts_with("fe")) {
		if (recovery != nullptr && !HasCompleteCharset(scanned)) {
			recovery->preview_only = true;
		}
		return "\\" + std::string(scanned.Command());
	}
	// A negative authored level can preview text but cannot authorize a write.
	if (scanned.name.starts_with('p') && RecognizeEditorPrefix(scanned.name) == Lookup("p")) {
		auto const level = agi::ass::ReadDrawingLevel(scanned.Command().substr(1));
		if (level && level->authored < 0) {
			if (recovery != nullptr) {
				recovery->preview_only = true;
			}
			return "\\p" + std::to_string(level->Effective());
		}
	}
	if (recovery != nullptr && HasRecoveredGeometry(scanned)) {
		recovery->geometry = true;
	}
	if (scanned.has_paren) {
		if (auto scalar = CanonicalizeScalar(scanned, recovery)) {
			return std::move(*scalar);
		}
	}
	// Libass accepts both padded and suffixed transform names by prefix.
	auto const transform = scanned.has_paren && scanned.name.starts_with('t');
	std::string canonical;
	canonical.reserve(1 + scanned.name.size() + (scanned.has_paren ? scanned.args.size() + 2 : 0));
	canonical += '\\';
	canonical += transform ? std::string_view("t") : scanned.name;
	if (scanned.has_paren) {
		canonical += '(';
		if (transform) {
			canonical += CanonicalizeTagRegion(scanned.args, depth);
		}
		else {
			canonical += scanned.args;
		}
		canonical += ')';
	}
	return canonical;
}

std::string CanonicalizeTagRegion(std::string_view region, int depth) {
	std::string result;
	result.reserve(region.size());
	std::size_t cursor = 0;
	if (depth < 32) {
		aegisub::ass::ScanRawTags(region,
											  [&](aegisub::ass::RawTag const& scanned) {
												  auto const begin = static_cast<std::size_t>(
													  scanned.bytes.data() - region.data());
												  auto const end = begin + scanned.bytes.size();
												  result.append(region.substr(cursor, begin - cursor));
												  result += CanonicalizeTagText(scanned, depth + 1);
												  cursor = end;
											  });
	}
	result.append(region.substr(cursor));
	return result;
}

void CanonicalOverrideTags(std::string_view body,
						   std::vector<AssOverrideTag>& out, Recovery& recovery) {
	aegisub::ass::ScanRawTags(body,
										  [&](aegisub::ass::RawTag const& scanned) {
											  out.emplace_back(CanonicalizeTagText(scanned, 0, &recovery));
										  });
}

aegisub::ass::Fields EditorFields(AssOverrideTag const& tag) {
	if (!tag.IsValid()) {
		return 0;
	}
	auto const *def = aegisub::ass::Lookup(std::string_view(tag.Name).substr(1));
	return def != nullptr ? def->writes : 0;
}

struct GeometryAnimation {
	bool move = false;
	bool geometry = false;
};

// Selection of protected channels belongs to the tool. Alias and axis
// dispatch come from the same definitions as semantic evaluation.
GeometryAnimation InspectGeometryAnimation(AssOverrideTag const& tag, unsigned depth = 0) {
	using namespace aegisub::ass;
	GeometryAnimation result;
	if (!tag.IsValid()) {
		return result;
	}
	if (auto const *block = TransformBlock(tag)) {
		if (depth == 32) {
			result.geometry = true;
			return result;
		}
		for (auto const& child : block->Tags) {
			auto const nested = InspectGeometryAnimation(child, depth + 1);
			result.move |= nested.move;
			result.geometry |= nested.geometry;
			if (result.move) {
				break;
			}
		}
	}
	else if (depth != 0 || tag.Name == "\\move") {
		auto const writes = EditorFields(tag);
		constexpr auto protected_fields = field::Position | field::Origin | field::Alignment |
			field::Font | field::Size | field::Weight | field::Italic | field::Underline |
			field::Strike | field::Encoding | field::Drawing | field::Baseline | field::Wrap;
		result.move = tag.Name == "\\move";
		result.geometry = depth != 0 && (IsGeometryScalar(writes) || (writes & protected_fields) != 0);
	}
	return result;
}
void MarkApplyBlocker(AssApplyBlocker& blocker, AssApplyBlocker value) {
	auto const priority = [](AssApplyBlocker candidate) {
		switch (candidate) {
			case AssApplyBlocker::None: return 0;
			case AssApplyBlocker::UnsupportedNamedReset: return 1;
			case AssApplyBlocker::UnsupportedGeometryAnimation: return 2;
			case AssApplyBlocker::UnsupportedMove: return 3;
			case AssApplyBlocker::RecoveredGeometry: return 4;
		}
		return 0;
	};
	if (priority(value) > priority(blocker))
		blocker = value;
}

bool IsNamedReset(AssOverrideTag const& tag) {
	if (tag.Name != "\\r" || tag.Params.empty())
		return false;
	auto const& parameter = tag.Params.front();
	return !parameter.omitted && !parameter.empty
		&& parameter.GetType() == VariableDataType::TEXT
		&& !parameter.Get<std::string>().empty();
}

std::optional<double> TransformPower(
	AssOverrideTag const& tag,
	std::int64_t event_time_ms,
	std::int64_t event_duration_ms) {
	if (tag.Name != "\\t" || tag.Params.empty())
		return std::nullopt;
	auto const& params = tag.Params;
	std::int64_t start = 0;
	std::int64_t end = event_duration_ms;
	double acceleration = 1.0;
	if (params.size() >= 2 && !params[0].omitted && !params[1].omitted) {
		auto const first = IntegerParameter(tag, 0);
		auto const last = IntegerParameter(tag, 1);
		if (!first || !last)
			return std::nullopt;
		start = *first;
		end = *last;
	}
	if (params.size() >= 3 && !params[2].omitted && !params[2].empty) {
		auto const value = NumberParameter(tag, 2);
		if (!value || *value < 0.0) {
			return std::nullopt;
		}
		acceleration = *value;
	}
	// The legacy preview accepts zero power, including before the start.
	// Geometry animation remains ineligible for a rewrite.
	if (acceleration == 0) {
		return 1.;
	}
	auto const finish = aegisub::ass::TransformEnd(end, event_duration_ms).value();
	return aegisub::ass::TransformProgress(static_cast<double>(event_time_ms), static_cast<double>(start), static_cast<double>(finish), acceleration);
}

AssStateError ApplyLineWideTags(
	WorkingState& state,
	AssDialogue const& line,
	AssStyle const& event_style,
	Resolution play_resolution,
	std::int64_t event_time_ms,
	std::int64_t event_duration_ms,
	AssApplyBlocker& blocker) {
	auto const placement = aegisub::ass::ReadSourcePlacement(line.Text.get());
	// Even a rejected move must block a rewrite that could expose it later.
	if (placement.saw_move) MarkApplyBlocker(blocker, AssApplyBlocker::UnsupportedMove);
	if (placement.depth_limit) MarkApplyBlocker(blocker, AssApplyBlocker::UnsupportedGeometryAnimation);
	if (placement.invalid_alignment) return AssStateError::InvalidAlignment;
	if (placement.invalid_number || (placement.invalid_arity && !placement.saw_move))
		return AssStateError::InvalidGeometryParameter;
	if (int const keypad = placement.alignment.value_or(0); keypad != 0) state.transform.alignment = keypad;
	if (placement.start) {
		auto outside = [](auto p) { return std::abs(p.x) > MaxAbsCoordinate || std::abs(p.y) > MaxAbsCoordinate; };
		if (outside(*placement.start) || (placement.motion && outside(placement.motion->end)))
			return AssStateError::InvalidGeometryParameter;
		auto const point = placement.At(static_cast<double>(event_time_ms), static_cast<double>(event_duration_ms));
		state.transform.position = {.x = point.x, .y = point.y};
		state.position_explicit = true;
	}
	else {
		state.transform.position = DefaultPosition(line, event_style, play_resolution, state.transform.alignment);
	}
	if (placement.origin) {
		state.transform.origin = Vec2{.x = placement.origin->x, .y = placement.origin->y};
	}
	return FiniteTransform(state.transform)
		? AssStateError::None : AssStateError::InvalidGeometryParameter;
}

// The preview uses the current style for geometry resets. Font switches
// have a separate event baseline. Only the tool owns mapping to solver fields.
AssStateError ApplyGeometryChannels(WorkingState& state, AssOverrideTag const& tag,
	aegisub::ass::Fields writes, double progress) {
	using namespace aegisub::ass;
	auto const reset = CombinedScaleReset(writes, Target::Libass) ||
		(!tag.Params.empty() && !tag.Params.front().omitted && tag.Params.front().empty);
	auto const argument = reset ? std::optional<double>{} : NumberParameter(tag, 0);
	if (!reset && !argument) {
		return AssStateError::InvalidGeometryParameter;
	}
	VisitGeometryChannels(state, [&](Fields key, double& value) {
		if ((writes & key) == 0) {
			return;
		}
		auto const target = reset ? state.defaults.Number(key).value() : *argument;
		value = SampleNumericChannel(key, value, target, reset ? 1.0 : progress);
		// The compatibility preview clamps combined shadows after blending.
		// An explicit axis is signed. Animated geometry cannot be rewritten.
		if (writes == field::Shadow) {
			value = std::max(0.0, value);
		}
	});
	return FiniteTransform(state.transform) ? AssStateError::None : AssStateError::InvalidGeometryParameter;
}
AssStateError ApplyTag(
	WorkingState& state,
	AssOverrideTag const& tag,
	AssFile const& file,
	AssDialogue const& line,
	AssStyle const& event_style,
	Resolution play_resolution,
	std::int64_t event_time_ms,
	std::int64_t event_duration_ms,
	double animation_power,
	AssApplyBlocker& blocker,
	int depth = 0) {
	if (!tag.IsValid())
		return AssStateError::None;
	if (IsNamedReset(tag))
		MarkApplyBlocker(blocker, AssApplyBlocker::UnsupportedNamedReset);
	if (tag.Name == "\\move") {
		MarkApplyBlocker(blocker, AssApplyBlocker::UnsupportedMove);
		return AssStateError::None;
	}
	if (tag.Name == "\\t") {
		bool const geometry_animation = InspectGeometryAnimation(tag).geometry;
		if (geometry_animation)
			MarkApplyBlocker(blocker, AssApplyBlocker::UnsupportedGeometryAnimation);
		auto const *block = aegisub::ass::TransformBlock(tag);
		if (block == nullptr) {
			return AssStateError::None;
		}
		if (depth >= 32)
			return geometry_animation
				? AssStateError::InvalidGeometryParameter : AssStateError::None;
		auto const power = TransformPower(tag, event_time_ms, event_duration_ms);
		if (!power)
			return geometry_animation
				? AssStateError::InvalidGeometryParameter : AssStateError::None;
		for (auto const& nested : block->Tags) {
			auto const error = ApplyTag(
				state, nested, file, line, event_style, play_resolution,
				event_time_ms, event_duration_ms, *power, blocker, depth + 1);
			if (error != AssStateError::None)
				return error;
		}
		return AssStateError::None;
	}
	if (tag.Name == "\\pos" || tag.Name == "\\org"
		|| tag.Name == "\\an" || tag.Name == "\\a")
		return AssStateError::None;
	if (!state.style_valid && tag.Name != "\\r")
		return AssStateError::None;

	if (tag.Name == "\\r") {
		AssStyle const* reset_style = &event_style;
		if (!tag.Params.empty() && !tag.Params.front().omitted && !tag.Params.front().empty) {
			auto const name = tag.Params.front().Get<std::string>();
			if (!name.empty())
				reset_style = aegisub::ass_style_resolution::ResolveResetStyle(file, name);
		}
		if (!reset_style) {
			state.style_valid = false;
			return AssStateError::None;
		}
		return ResetToStyle(
			state, *reset_style, line, play_resolution, event_time_ms, true);
	}

	auto const writes = EditorFields(tag);
	if (aegisub::ass::IsGeometryScalar(writes)) {
		return ApplyGeometryChannels(state, tag, writes, animation_power);
	}
	else if (tag.Name == "\\p") {
		auto value = IntegerParameter(tag, 0);
		if (!value && !tag.Params.empty() && tag.Params.front().empty)
			value = 0;
		if (!value || *value < 0 || *value > 16)
			return AssStateError::InvalidGeometryParameter;
		state.drawing_scale = *value;
	}
	else if (tag.Name == "\\pbo") {
		auto value = IntegerParameter(tag, 0);
		if (!value && !tag.Params.empty() && tag.Params.front().empty)
			value = 0;
		if (!value) return AssStateError::InvalidGeometryParameter;
		state.drawing_baseline_offset = *value;
	}
	else if (tag.Name == "\\u" || tag.Name == "\\s") {
		auto const value = IntegerParameter(tag, 0);
		if (tag.Name == "\\u") {
			state.underline = value ? *value != 0 : event_style.underline;
		}
		else {
			state.strikeout = value ? *value != 0 : event_style.strikeout;
		}
	}
	else if (tag.Name == "\\q") {
		auto const value = IntegerParameter(tag, 0);
		state.wrap_style = agi::ass::ResolveWrapMode(value.value_or(state.event_wrap_style), state.event_wrap_style);
	}
	else if (aegisub::ass::IsFontAffectingTag(tag)) {
		state.font.ApplyLeaf(tag, animation_power, MaxAbsCoordinate);
		auto const height = state.font.Request().height;
		if (!std::isfinite(height) || height <= 0.0 || height > MaxAbsCoordinate) {
			return AssStateError::InvalidGeometryParameter;
		}
	}

	return FiniteTransform(state.transform)
		? AssStateError::None : AssStateError::InvalidGeometryParameter;
}

std::vector<OverrideSpan> FindOverrideSpans(std::string_view text) {
	std::vector<OverrideSpan> spans;
	for (std::size_t position = 0; position < text.size();) {
		auto [open, close] = agi::ass::NextBraceBlock(text, position, agi::ass::BraceMode::Source);
		if (close == std::string_view::npos)
			break;
		auto const content = text.substr(open + 1, close - open - 1);
		if (content.find('\\') != std::string_view::npos)
			spans.push_back({open, close + 1});
		position = close + 1;
	}
	return spans;
}

std::vector<RawTag> ParseRawTags(std::string_view content, Recovery& recovery) {
	std::vector<RawTag> tags;
	// The libass-faithful cut replaces the old depth-tracking span walk:
	// for everything but a backslash swallowing through an early ')', the
	// two agree byte for byte, and the scanner also restores the spaced
	// spellings ("{\ frz30}") the prototype table alone cannot classify.
	aegisub::ass::ScanRawTags(content,
										  [&](aegisub::ass::RawTag const& scanned) {
											  RawTag raw;
											  raw.begin = static_cast<std::size_t>(
												  scanned.bytes.data() - content.data());
											  raw.end = raw.begin + scanned.bytes.size();
											  raw.raw.assign(scanned.bytes);
											  AssOverrideTag parsed(CanonicalizeTagText(scanned, 0, &recovery));
											  raw.writes = EditorFields(parsed);
											  raw.valid = parsed.IsValid();
											  auto const animation = InspectGeometryAnimation(parsed);
											  raw.contains_move = animation.move || (scanned.name.starts_with('t') &&
												  aegisub::ass::ContainsAuthoredMove(scanned.args));
											  raw.geometry_animation = animation.geometry;
											  raw.named_reset = raw.valid && IsNamedReset(parsed);
											  tags.push_back(std::move(raw));
										  });
	return tags;
}

std::vector<std::vector<bool>> BuildResetInsertionMap(
	std::string_view source_text,
	std::vector<ParsedOverrideSpan> const& spans) {
	std::vector<std::vector<bool>> needs;
	needs.reserve(spans.size());
	for (auto const& parsed : spans)
		needs.emplace_back(parsed.tags.size(), false);

	for (std::size_t span_index = 0; span_index < spans.size(); ++span_index) {
		auto const& current = spans[span_index];
		for (std::size_t tag_index = 0; tag_index < current.tags.size(); ++tag_index) {
			if (current.tags[tag_index].writes != aegisub::ass::field::Style) {
				continue;
			}

			bool visible_before_next_reset = false;
			bool superseded_by_reset = false;
			for (std::size_t next_tag = tag_index + 1;
				next_tag < current.tags.size(); ++next_tag) {
				if (current.tags[next_tag].writes == aegisub::ass::field::Style) {
					superseded_by_reset = true;
					break;
				}
			}
			if (!superseded_by_reset) {
				size_t scan_end = current.span.end;
				for (std::size_t next_span = span_index + 1;
					next_span < spans.size() && !visible_before_next_reset; ++next_span) {
					auto const gap = source_text.substr(
						scan_end, spans[next_span].span.begin - scan_end);
					if (GapHasVisibleText(gap)) {
						visible_before_next_reset = true;
						break;
					}
					for (auto const& tag : spans[next_span].tags) {
						if (tag.writes == aegisub::ass::field::Style) {
							superseded_by_reset = true;
							break;
						}
					}
					if (superseded_by_reset)
						break;
					scan_end = spans[next_span].span.end;
				}
				if (!visible_before_next_reset && !superseded_by_reset
					&& GapHasVisibleText(source_text.substr(scan_end)))
					visible_before_next_reset = true;
			}
			needs[span_index][tag_index] = visible_before_next_reset && !superseded_by_reset;
		}
	}
	return needs;
}

struct RewriteDelta {
	bool changed = false;
	std::string line_bundle;
	std::string run_bundle;
	// True when the restricted candidate keeps the source's own \org, \fay,
	// \frx and \fry: the rewrite then leaves those tags byte-for-byte instead
	// of removing and re-serializing them through the decimal caps, which is
	// what rounds a high-precision source value away from the state the
	// staged re-verification must match.
	bool keep_restricted_tags = false;
	// Keep each unchanged, nondefault shear axis in its original spelling.
	// This preserves frozen precision even when the other axis changes or
	// inherits the style's default.
	bool keep_shear_x_tags = false;
	bool keep_shear_y_tags = false;
	bool keep_rotation_z_tags = false;
};

bool HasChanges(RewriteDelta const& delta) {
	return delta.changed;
}

bool RemoveTag(
	aegisub::ass::Fields writes,
	PerspectiveScalePolicy scale_policy,
	bool keep_restricted_tags,
	bool keep_shear_x_tags,
	bool keep_shear_y_tags,
	bool keep_rotation_z_tags) {
	using namespace aegisub::ass;
	if (scale_policy == PerspectiveScalePolicy::Preserve && (writes & field::Scale) != 0) {
		return false;
	}
	if (keep_restricted_tags && (writes & (field::Origin | field::ShearY | field::RotateX | field::RotateY)) != 0) {
		return false;
	}
	if ((keep_shear_x_tags && writes == field::ShearX) || (keep_shear_y_tags && writes == field::ShearY) ||
		(keep_rotation_z_tags && writes == field::RotateZ)) {
		return false;
	}
	return IsPoseAxis(writes) || writes == field::Alignment || writes == field::Position || writes == field::Origin;
}

bool AppendTag(std::string& bundle, std::string_view name, std::string const& value) {
	if (value.empty())
		return false;
	bundle.append(name);
	bundle.append(value);
	return true;
}

std::optional<RewriteDelta> MakeRewriteDelta(
	EvaluatedTransformState const& source,
	EvaluatedTransformState const& event_style,
	EvaluatedTransformState const& target,
	SerializedTransformState const& serialized,
	PerspectiveScalePolicy scale_policy,
	PerspectiveRepresentationPolicy representation_policy,
	bool best_fit,
	bool preserve_rotation_z) {
	if (!FiniteTransform(source) || !FiniteTransform(event_style)
		|| !FiniteTransform(target))
		return std::nullopt;
	if (source.event_time_ms != target.event_time_ms)
		return std::nullopt;
	if (scale_policy == PerspectiveScalePolicy::Preserve
		&& (source.scale_x != target.scale_x
			|| source.scale_y != target.scale_y))
		return std::nullopt;

	RewriteDelta delta;
	// A restricted candidate is either the clean subset form the policy
	// filter accepts outright, or it keeps the source's restricted tags
	// exactly. In the kept form the original spelling is the only text that
	// reproduces the value bit for bit, so the rewrite must keep those tags
	// and never re-emit them from rounded digits.
	delta.keep_restricted_tags =
		!best_fit && representation_policy == PerspectiveRepresentationPolicy::FaxFrzOnly && !MatchesPerspectiveRepresentationPolicy(target, representation_policy);
	delta.keep_shear_x_tags = NearlyEqual(source.shear_x, target.shear_x) && !NearlyEqual(target.shear_x, event_style.shear_x);
	delta.keep_shear_y_tags = NearlyEqual(source.shear_y, target.shear_y) && !NearlyEqual(target.shear_y, event_style.shear_y);
	delta.keep_rotation_z_tags = best_fit && preserve_rotation_z && source.rotation_z == target.rotation_z;
	delta.changed = best_fit || source.alignment != target.alignment || !SamePoint(source.position, target.position) || !SameOptionalPoint(source.origin, target.origin) || !NearlyEqual(source.scale_x, target.scale_x) || !NearlyEqual(source.scale_y, target.scale_y) || !NearlyEqual(source.shear_x, target.shear_x) || !NearlyEqual(source.shear_y, target.shear_y) || !NearlyEqual(source.rotation_x, target.rotation_x) || !NearlyEqual(source.rotation_y, target.rotation_y) || !NearlyEqual(source.rotation_z, target.rotation_z);
	if (!delta.changed)
		return delta;

	bool const inherit_alignment = !best_fit && target.alignment == event_style.alignment;
	if (!inherit_alignment && !AppendTag(delta.line_bundle, "\\an",
		FormatAssNumber(target.alignment, 0))) return std::nullopt;
	// A line-wide alignment override changes the renderer's default position.
	// Without the event Style margins here, keep position explicit in that case.
	bool const inherit_position = inherit_alignment
		&& SamePoint(target.position, event_style.position);
	if (!inherit_position && !AppendTag(delta.line_bundle, "\\pos",
										serialized.position))
		return std::nullopt;
	if (target.origin && !delta.keep_restricted_tags) {
		if (!serialized.origin || !AppendTag(delta.line_bundle, "\\org", *serialized.origin))
			return std::nullopt;
	}

	if (scale_policy == PerspectiveScalePolicy::Fit && (best_fit || !NearlyEqual(target.scale_x, event_style.scale_x))) {
		if (!AppendTag(delta.run_bundle, "\\fscx",
					   serialized.scale_x))
			return std::nullopt;
	}
	if (scale_policy == PerspectiveScalePolicy::Fit && (best_fit || !NearlyEqual(target.scale_y, event_style.scale_y))) {
		if (!AppendTag(delta.run_bundle, "\\fscy",
					   serialized.scale_y))
			return std::nullopt;
	}
	if (!delta.keep_shear_x_tags && (best_fit || !NearlyEqual(target.shear_x, event_style.shear_x)) && !AppendTag(delta.run_bundle, "\\fax", serialized.shear_x))
		return std::nullopt;
	if (!delta.keep_shear_y_tags && !delta.keep_restricted_tags && (best_fit || !NearlyEqual(target.shear_y, event_style.shear_y)) && !AppendTag(delta.run_bundle, "\\fay", serialized.shear_y))
		return std::nullopt;
	if (!delta.keep_restricted_tags) {
		if ((best_fit || !EquivalentRotation(target.rotation_x, event_style.rotation_x)) && !AppendTag(delta.run_bundle, "\\frx",
																									   serialized.rotation_x))
			return std::nullopt;
		if ((best_fit || !EquivalentRotation(target.rotation_y, event_style.rotation_y)) && !AppendTag(delta.run_bundle, "\\fry",
																									   serialized.rotation_y))
			return std::nullopt;
	}
	if (!delta.keep_rotation_z_tags && (best_fit || !EquivalentRotation(target.rotation_z, event_style.rotation_z)) && !AppendTag(delta.run_bundle, "\\frz", best_fit && preserve_rotation_z ? FormatAssNumber(target.rotation_z, 9) : serialized.rotation_z))
		return std::nullopt;

	return delta;
}

RewriteError ValidateRawTags(std::vector<RawTag> const& tags) {
	RewriteError result = RewriteError::None;
	auto const mark = [&](RewriteError error) {
		auto const priority = [](RewriteError candidate) {
			switch (candidate) {
				case RewriteError::UnsupportedNamedReset: return 1;
				case RewriteError::UnsupportedGeometryAnimation: return 2;
				case RewriteError::UnsupportedMove: return 3;
				default: return 0;
			}
		};
		if (priority(error) > priority(result))
			result = error;
	};
	for (auto const& raw : tags) {
		if (!raw.valid)
			continue;
		if (raw.contains_move)
			mark(RewriteError::UnsupportedMove);
		if (raw.geometry_animation)
			mark(RewriteError::UnsupportedGeometryAnimation);
		if (raw.named_reset)
			mark(RewriteError::UnsupportedNamedReset);
	}
	return result;
}

std::string RewriteOverrideContent(
	std::string_view content,
	std::vector<RawTag> const& tags,
	std::vector<bool> const& reset_needs,
	RewriteDelta const& delta,
	PerspectiveScalePolicy scale_policy,
	bool insert_line_initial,
	bool insert_run_initial,
	std::size_t& tag_count) {
	std::string output;
	output.reserve(content.size() + delta.line_bundle.size()
		+ delta.run_bundle.size());
	auto const append_bundle = [&](std::string const& bundle) {
		output.append(bundle);
		tag_count += static_cast<std::size_t>(std::ranges::count(bundle, '\\'));
	};
	std::size_t cursor = 0;
	bool line_inserted = !insert_line_initial || delta.line_bundle.empty();
	bool const initial_run_superseded = insert_run_initial && std::any_of(
		tags.begin(), tags.end(), [](RawTag const& tag) { return tag.writes == aegisub::ass::field::Style; });
	bool run_inserted = !insert_run_initial || delta.run_bundle.empty()
		|| initial_run_superseded;

	for (std::size_t index = 0; index < tags.size(); ++index) {
		auto const& tag = tags[index];
		output.append(content.substr(cursor, tag.begin - cursor));
		if (!line_inserted) {
			append_bundle(delta.line_bundle);
			line_inserted = true;
		}
		if (!run_inserted && tag.writes != aegisub::ass::field::Style) {
			append_bundle(delta.run_bundle);
			run_inserted = true;
		}
		if (!RemoveTag(tag.writes, scale_policy, delta.keep_restricted_tags,
					   delta.keep_shear_x_tags, delta.keep_shear_y_tags, delta.keep_rotation_z_tags)) {
			output.append(tag.raw);
			if (RemoveTag(tag.writes, PerspectiveScalePolicy::Fit, false, false, false, false)) {
				++tag_count;
			}
		}
		if (tag.writes == aegisub::ass::field::Style && reset_needs[index]) {
			append_bundle(delta.run_bundle);
			run_inserted = true;
		}
		cursor = tag.end;
	}
	output.append(content.substr(cursor));
	if (!line_inserted)
		append_bundle(delta.line_bundle);
	if (!run_inserted)
		append_bundle(delta.run_bundle);
	return output;
}
}

char const* DescribeAssStateError(AssStateError error) {
	switch (error) {
		case AssStateError::None: return "Perspective ASS state evaluated successfully";
		case AssStateError::InvalidInput: return "Perspective ASS state input is incomplete";
		case AssStateError::InvalidPlayResolution: return "Perspective PlayRes is invalid";
		case AssStateError::MissingEventStyle: return "the dialogue event style cannot be resolved";
		case AssStateError::MissingResetStyle: return "a Perspective-relevant reset style cannot be resolved";
		case AssStateError::InvalidCaptureTime: return "the capture time is outside the dialogue event";
		case AssStateError::InvalidGeometryParameter: return "a Perspective geometry override is invalid";
		case AssStateError::InvalidAlignment: return "the effective ASS alignment is invalid";
		case AssStateError::NonFiniteStyle: return "the effective ASS style contains invalid geometry";
		case AssStateError::MixedGeometryRuns: return "the dialogue has mixed Perspective geometry runs";
	}
	return "unknown Perspective ASS state error";
}

char const* DescribeAssApplyBlocker(AssApplyBlocker blocker) {
	switch (blocker) {
		case AssApplyBlocker::None: return "Perspective Apply is supported";
		case AssApplyBlocker::RecoveredGeometry: return "Normalize noncanonical geometry parameters before applying Perspective.";
		case AssApplyBlocker::UnsupportedMove: return "Perspective Apply does not support \\move";
		case AssApplyBlocker::UnsupportedGeometryAnimation: return "Perspective Apply does not support animated geometry";
		case AssApplyBlocker::UnsupportedNamedReset: return "Perspective Apply does not support named style resets";
	}
	return "unknown Perspective Apply blocker";
}

std::optional<EvaluatedTransformState> ReadLanguageTransform(aegisub::ass::EventSnapshot const& event, int video_ms) {
	using namespace aegisub::ass;
	auto elapsed = static_cast<std::int64_t>(video_ms) - event.start;
	auto const& context = event.context;
	if (!context.duration_ms || elapsed < 0 || elapsed >= *context.duration_ms || event.event_style < 0 ||
		!context.effect.empty() || !event.tree || !event.tree->Diagnostics().empty() || HasUnmodeledMarkup(context.target, *event.tree)) return {};
	auto const line = event.At(video_ms);
	if (!line.position || !line.alignment.number || line.runs.size() != 1 || !line.issues.empty() || line.uncertain_line ||
		std::ranges::any_of(line.operations, [](auto const& op) { return op.binding != Binding::Exact; })) return {};
	auto const& run = line.runs.front();
	auto const& a = run.attributes;
	for (auto value : {&line.alignment, &run.scale_x, &run.scale_y, &a.shear_x, &a.shear_y, &a.angle_x, &a.angle_y, &a.angle_z,
					   &run.x, &run.y, &a.shadow_x, &a.shadow_y}) {
		if (value->state != ValueState::Known || !value->number || !std::isfinite(*value->number)) return {};
	}
	if (*line.alignment.number < 1 || *line.alignment.number > 9) return {};
	std::optional<Vec2> origin;
	if (line.origin) {
		auto point = line.OriginPoint();
		if (!point) return {};
		origin = Vec2{point->x, point->y};
	}
	return EvaluatedTransformState{
		.event_time_ms = elapsed, .alignment = static_cast<int>(*line.alignment.number),
		.position = {line.position->x, line.position->y}, .origin = origin,
		.scale_x = *run.scale_x.number, .scale_y = *run.scale_y.number,
		.shear_x = *a.shear_x.number, .shear_y = *a.shear_y.number,
		.rotation_x = *a.angle_x.number, .rotation_y = *a.angle_y.number, .rotation_z = *a.angle_z.number,
		.outline_x = *run.x.number, .outline_y = *run.y.number,
		.shadow_x = *a.shadow_x.number, .shadow_y = *a.shadow_y.number};
}

AssStateResult EvaluateEffectiveAssState(AssStateInput const& input) {
	AssStateResult result;
	if (!input.file || !input.line) {
		result.error = AssStateError::InvalidInput;
		return result;
	}
	if (!FinitePositive(input.play_resolution.width)
		|| !FinitePositive(input.play_resolution.height)) {
		result.error = AssStateError::InvalidPlayResolution;
		return result;
	}
	auto const start = static_cast<std::int64_t>(input.line->Start.GetMillisecond());
	auto const end = static_cast<std::int64_t>(input.line->End.GetMillisecond());
	if (input.capture_time_ms < start || input.capture_time_ms >= end) {
		result.error = AssStateError::InvalidCaptureTime;
		return result;
	}

	auto const* event_style = aegisub::ass_style_resolution::ResolveEventStyle(
		*input.file, input.line->Style.get());
	if (!event_style) {
		result.error = AssStateError::MissingEventStyle;
		return result;
	}

	WorkingState current{.font = aegisub::ass::AssFontStateEvaluator(aegisub::ass::MakeAssFontStyleBaseline(*event_style))};
	current.event_wrap_style = agi::ass::ResolveWrapMode(input.file->GetScriptInfoAsInt("WrapStyle"), 0);
	current.wrap_style = current.event_wrap_style;
	auto const event_time_ms = input.capture_time_ms - start;
	auto const event_duration_ms = end - start;
	result.error = ResetToStyle(
		current, *event_style, *input.line, input.play_resolution, event_time_ms, false);
	if (result.error != AssStateError::None)
		return result;
	result.value.event_style_transform = current.transform;

	std::optional<WorkingState> first_run;
	result.error = ApplyLineWideTags(
		current, *input.line, *event_style, input.play_resolution,
		event_time_ms, event_duration_ms, result.apply_blocker);
	if (result.error != AssStateError::None)
		return result;
	std::string_view remaining = input.line->Text.get();
	Recovery recovery{.preview_only = agi::ass::HasDisputedBraceBlock(remaining)};
	while (!remaining.empty()) {
		auto [kind, body] = aegisub::ass::TakeSourceBlock(remaining);
		if (kind == aegisub::ass::BlockKind::Override) {
			std::vector<AssOverrideTag> tags;
			CanonicalOverrideTags(body, tags, recovery);
			if (recovery.geometry) {
				MarkApplyBlocker(result.apply_blocker, AssApplyBlocker::RecoveredGeometry);
			}
			for (auto const& tag : tags) {
				result.error = ApplyTag(
					current, tag, *input.file, *input.line, *event_style,
					input.play_resolution, event_time_ms, event_duration_ms,
					1.0, result.apply_blocker);
				if (result.error != AssStateError::None)
					return result;
			}
			continue;
		}
		if (kind == aegisub::ass::BlockKind::Comment) {
			continue;
		}
		if (!current.style_valid) {
			result.error = AssStateError::MissingResetStyle;
			return result;
		}
		++result.value.geometry_run_count;
		if (!first_run)
			first_run = current;
		else if (!SameRunState(*first_run, current)) {
			result.error = AssStateError::MixedGeometryRuns;
			return result;
		}
	}

	result.recovered_layout = recovery.preview_only;
	if (recovery.preview_only && result.apply_blocker == AssApplyBlocker::None) {
		result.apply_blocker = AssApplyBlocker::RecoveredGeometry;
	}
	auto const& effective = first_run ? *first_run : current;
	result.value.transform = effective.transform;
	result.value.text_style.font_name = effective.font.Request().family;
	result.value.text_style.font_size = effective.font.Request().height;
	result.value.text_style.spacing = effective.spacing;
	result.value.text_style.font_weight = effective.font.Request().effective_weight;
	result.value.text_style.italic = effective.font.Request().italic;
	result.value.text_style.underline = effective.underline;
	result.value.text_style.strikeout = effective.strikeout;
	result.value.text_style.encoding = effective.font.Request().charset;
	result.value.text_style.wrap_style = effective.wrap_style;
	result.value.text_style.available_wrap_width = effective.available_wrap_width;
	result.value.drawing_mode = effective.drawing_scale != 0;
	result.value.drawing_scale = effective.drawing_scale;
	result.value.drawing_baseline_offset = effective.drawing_baseline_offset;
	return result;
}

char const* DescribeRewriteError(RewriteError error) {
	switch (error) {
		case RewriteError::None: return "Perspective ASS rewrite succeeded";
		case RewriteError::InvalidInput: return "Perspective ASS rewrite input is invalid";
		case RewriteError::InvalidTarget: return "Perspective ASS rewrite target is invalid";
		case RewriteError::UnsupportedMove: return "Perspective ASS rewrite does not support \\move";
		case RewriteError::UnsupportedGeometryAnimation: return "Perspective ASS rewrite does not support animated geometry";
		case RewriteError::UnsupportedNamedReset: return "Perspective ASS rewrite does not support named style resets";
		case RewriteError::InvalidGeometryParameter: return "Perspective ASS rewrite contains invalid geometry";
	}
	return "unknown Perspective ASS rewrite error";
}

struct PerspectiveTagRewriter::Data {
	std::string source_text;
	EvaluatedTransformState source_state;
	EvaluatedTransformState event_style_state;
	std::vector<ParsedOverrideSpan> parsed_spans;
	std::vector<std::vector<bool>> reset_needs;
	RewriteError error = RewriteError::None;
	std::size_t source_tag_count = 0;
};

PerspectiveTagRewriter::PerspectiveTagRewriter(
	std::string_view source_text,
	EvaluatedTransformState const& source_state,
	EvaluatedTransformState const& event_style_state) {
	auto prepared = std::make_shared<Data>();
	data = prepared;
	if (source_text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
		prepared->error = RewriteError::InvalidInput;
		return;
	}
	prepared->source_text.assign(source_text);
	prepared->source_state = source_state;
	prepared->event_style_state = event_style_state;
	Recovery recovery{.preview_only = agi::ass::HasDisputedBraceBlock(source_text)};
	for (auto const& span : FindOverrideSpans(source_text)) {
		auto const content = source_text.substr(span.begin + 1, span.end - span.begin - 2);
		prepared->parsed_spans.push_back({.span = span, .tags = ParseRawTags(content, recovery)});
	}
	if (recovery.geometry) {
		prepared->error = RewriteError::InvalidGeometryParameter;
		return;
	}
	prepared->reset_needs = BuildResetInsertionMap(source_text, prepared->parsed_spans);
	for (auto const& parsed : prepared->parsed_spans) {
		auto const validation = ValidateRawTags(parsed.tags);
		if (validation == RewriteError::UnsupportedMove)
			prepared->error = validation;
		else if (validation == RewriteError::UnsupportedGeometryAnimation && prepared->error != RewriteError::UnsupportedMove)
			prepared->error = validation;
		else if (validation == RewriteError::UnsupportedNamedReset && prepared->error == RewriteError::None)
			prepared->error = validation;
		for (auto const& tag : parsed.tags) {
			if (RemoveTag(tag.writes, PerspectiveScalePolicy::Fit, false, false, false, false)) {
				++prepared->source_tag_count;
			}
		}
	}
	if (recovery.preview_only && prepared->error == RewriteError::None) {
		prepared->error = RewriteError::InvalidGeometryParameter;
	}
}

RewriteResult PerspectiveTagRewriter::Rewrite(
	EvaluatedTransformState const& target,
	SerializedTransformState const& serialized,
	PerspectiveScalePolicy scale_policy,
	PerspectiveRepresentationPolicy representation_policy,
	bool best_fit,
	bool preserve_rotation_z) const {
	RewriteResult result;
	result.error = data->error;
	if (result.error != RewriteError::None)
		return result;
	std::string_view const source_text = data->source_text;
	auto const& parsed_spans = data->parsed_spans;
	auto const delta = MakeRewriteDelta(
		data->source_state, data->event_style_state, target, serialized, scale_policy,
		representation_policy, best_fit, preserve_rotation_z);
	if (!delta) {
		result.error = RewriteError::InvalidTarget;
		return result;
	}
	if (!HasChanges(*delta)) {
		result.text.assign(source_text);
		result.cost = {.tag_count = data->source_tag_count, .byte_count = result.text.size()};
		return result;
	}

	bool const has_bundle = !delta->line_bundle.empty() || !delta->run_bundle.empty();
	bool const prepend_bundle = has_bundle
		&& (parsed_spans.empty() || parsed_spans.front().span.begin != 0);
	bool insert_initial = !prepend_bundle;
	std::size_t cursor = 0;
	result.text.reserve(
		source_text.size() + delta->line_bundle.size() + delta->run_bundle.size() * 2
		+ 2);
	if (prepend_bundle) {
		result.text.append("{" + delta->line_bundle + delta->run_bundle + "}");
		result.cost.tag_count = static_cast<std::size_t>(std::ranges::count(result.text, '\\'));
	}

	for (std::size_t span_index = 0; span_index < parsed_spans.size(); ++span_index) {
		auto const& parsed = parsed_spans[span_index];
		auto const& span = parsed.span;
		result.text.append(source_text.substr(cursor, span.begin - cursor));
		auto const content = source_text.substr(span.begin + 1, span.end - span.begin - 2);
		result.text.push_back('{');
		result.text.append(RewriteOverrideContent(
			content, parsed.tags, data->reset_needs[span_index],
			*delta, scale_policy, insert_initial, insert_initial, result.cost.tag_count));
		result.text.push_back('}');
		insert_initial = false;
		cursor = span.end;
	}
	result.text.append(source_text.substr(cursor));
	result.changed = result.text != source_text;
	result.cost.byte_count = result.text.size();
	return result;
}

RewriteResult RewritePerspectiveTags(
	std::string_view source_text,
	EvaluatedTransformState const& source_state,
	EvaluatedTransformState const& event_style_state,
	SolverCandidate const& candidate,
	PerspectiveScalePolicy scale_policy,
	PerspectiveRepresentationPolicy representation_policy,
	bool best_fit,
	bool preserve_rotation_z) {
	return PerspectiveTagRewriter(source_text, source_state, event_style_state)
		.Rewrite(candidate.state, candidate.serialized, scale_policy, representation_policy, best_fit, preserve_rotation_z);
}
}
