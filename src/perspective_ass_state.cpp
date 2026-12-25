#include "perspective_ass_state.h"

#include "ass/geometry_edit.h"
#include "ass/semantics.h"
#include "ass/tag_definition.h"
#include "ass/workspace.h"
#include "ass_compat.h"
#include "ass_dialogue.h"
#include "ass_font_state.h"
#include "ass_style.h"
#include "ass_style_resolution.h"

#include <libaegisub/ass/text.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace perspective {
namespace {

struct WorkingState {
	EvaluatedTransformState transform;
	aegisub::ass::StyleValues defaults;
	bool style_valid = true;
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

namespace ass = aegisub::ass;
constexpr ass::Fields pose_fields = ass::field::Position | ass::field::Alignment | ass::field::Origin | ass::PoseAxes;
constexpr ass::Fields layout_fields = ass::NumericFontFields | ass::field::Spacing | ass::field::Drawing |
	ass::field::Baseline | ass::field::Wrap;

AssApplyBlocker PoseBlocker(ass::PoseSource const& source) {
	if (source.issue && (source.issue->fields & pose_fields) && source.issue->command != "move")
		return AssApplyBlocker::RecoveredGeometry;
	if (source.move) return AssApplyBlocker::UnsupportedMove;
	if (source.animated & (pose_fields | layout_fields | ass::field::Font | ass::field::Border | ass::field::Shadow))
		return AssApplyBlocker::UnsupportedGeometryAnimation;
	if (source.named_reset) return AssApplyBlocker::UnsupportedNamedReset;
	return source.issue ? AssApplyBlocker::RecoveredGeometry : AssApplyBlocker::None;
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

Vec2 DefaultPosition(ass::Margins const& line_margins, AssStyle const& style, Resolution resolution, int alignment) {
	auto const margins = aegisub::ass::ResolveMargins(line_margins, style.Margin);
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
	ass::Margins const& line_margins,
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
	state.defaults = aegisub::ass::ReadStyleValues(style);
	state.style_valid = true;
	if (preserve_line_wide) {
		state.font.SetCurrentStyle(aegisub::ass::MakeAssFontStyleBaseline(style));
	}
	state.underline = style.underline;
	state.strikeout = style.strikeout;
	auto const margins = aegisub::ass::ResolveMargins(line_margins, style.Margin);
	state.available_wrap_width = play_resolution.width
		- static_cast<double>(margins[0])
		- static_cast<double>(margins[1]);
	state.transform = {};
	state.transform.event_time_ms = capture_time_ms;
	state.transform.alignment = style.alignment;
	state.transform.position = DefaultPosition(line_margins, style, play_resolution, style.alignment);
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
	}
	return FiniteTransform(state.transform) ? AssStateError::None : AssStateError::NonFiniteStyle;
}

std::optional<double> NumberParameter(std::optional<std::string> const& argument) {
	double value = 0.0;
	if (!argument || !AssCompat::ParseFloat(*argument, value)
		|| !std::isfinite(value) || std::abs(value) > MaxAbsCoordinate)
		return std::nullopt;
	return value;
}

std::optional<int> IntegerParameter(std::string_view argument) {
	int value = 0;
	if (!AssCompat::ParseInteger(argument, value)) return std::nullopt;
	return value;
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

std::optional<double> TransformPower(
	ass::GeometryCommand const& tag,
	std::int64_t event_time_ms,
	std::int64_t event_duration_ms) {
	std::int64_t start = 0;
	std::int64_t end = event_duration_ms;
	double acceleration = 1.0;
	if (tag.times) {
		auto const first = IntegerParameter(tag.times->first);
		auto const last = IntegerParameter(tag.times->second);
		if (!first || !last) return std::nullopt;
		start = *first;
		end = *last;
	}
	if (tag.argument && !tag.argument->empty()) {
		auto const value = NumberParameter(tag.argument);
		if (!value || *value < 0.0) return std::nullopt;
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
	ass::LinePlacement const& placement,
	WorkingState& state,
	ass::Margins const& line_margins,
	AssStyle const& event_style,
	Resolution play_resolution,
	std::int64_t event_time_ms,
	std::int64_t event_duration_ms,
	AssApplyBlocker& blocker) {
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
	}
	else {
		state.transform.position = DefaultPosition(line_margins, event_style, play_resolution, state.transform.alignment);
	}
	if (placement.origin) {
		state.transform.origin = Vec2{.x = placement.origin->x, .y = placement.origin->y};
	}
	return FiniteTransform(state.transform)
		? AssStateError::None : AssStateError::InvalidGeometryParameter;
}

// The preview uses the current style for geometry resets. Font switches
// have a separate event baseline. Only the tool owns mapping to solver fields.
AssStateError ApplyGeometryChannels(WorkingState& state, ass::GeometryCommand const& tag,
	aegisub::ass::Fields writes, double progress) {
	using namespace aegisub::ass;
	auto const reset = CombinedScaleReset(writes, Target::Libass) ||
		(tag.argument && tag.argument->empty());
	auto const argument = reset ? std::optional<double>{} : NumberParameter(tag.argument);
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
	ass::GeometryCommand const& tag,
	std::map<std::string, AssStyle> const& resets,
	ass::Margins const& line_margins,
	AssStyle const& event_style,
	Resolution play_resolution,
	std::int64_t event_time_ms,
	std::int64_t event_duration_ms,
	double animation_power,
	AssApplyBlocker& blocker) {
	auto const name = tag.definition->name;
	if (name == "move") {
		MarkApplyBlocker(blocker, AssApplyBlocker::UnsupportedMove);
		return AssStateError::None;
	}
	if (name == "t") {
		if (tag.animated) MarkApplyBlocker(blocker, AssApplyBlocker::UnsupportedGeometryAnimation);
		if (tag.modifiers.empty()) return tag.animated ? AssStateError::InvalidGeometryParameter : AssStateError::None;
		auto const power = TransformPower(tag, event_time_ms, event_duration_ms);
		if (!power)
			return tag.animated
				? AssStateError::InvalidGeometryParameter : AssStateError::None;
		for (auto const& nested : tag.modifiers) {
			auto const error = ApplyTag(
				state, nested, resets, line_margins, event_style, play_resolution,
				event_time_ms, event_duration_ms, *power, blocker);
			if (error != AssStateError::None)
				return error;
		}
		return AssStateError::None;
	}
	if (!state.style_valid && name != "r") return AssStateError::None;
	if (name == "r") {
		AssStyle const* reset_style = &event_style;
		if (tag.argument && !tag.argument->empty()) {
			MarkApplyBlocker(blocker, AssApplyBlocker::UnsupportedNamedReset);
			auto const found = resets.find(*tag.argument);
			reset_style = found == resets.end() ? nullptr : &found->second;
		}
		if (!reset_style) {
			state.style_valid = false;
			return AssStateError::None;
		}
		return ResetToStyle(
			state, *reset_style, line_margins, play_resolution, event_time_ms, true);
	}

	auto const writes = tag.definition->writes;
	if (aegisub::ass::IsGeometryScalar(writes)) {
		return ApplyGeometryChannels(state, tag, writes, animation_power);
	}
	else if (name == "p") {
		auto value = tag.argument ? IntegerParameter(*tag.argument) : std::nullopt;
		if (!value && tag.argument && tag.argument->empty())
			value = 0;
		if (!value || *value < 0 || *value > 16)
			return AssStateError::InvalidGeometryParameter;
		state.drawing_scale = *value;
	}
	else if (name == "pbo") {
		auto value = tag.argument ? IntegerParameter(*tag.argument) : std::nullopt;
		if (!value && tag.argument && tag.argument->empty())
			value = 0;
		if (!value) return AssStateError::InvalidGeometryParameter;
		state.drawing_baseline_offset = *value;
	}
	else if (name == "u" || name == "s") {
		auto const value = tag.argument ? IntegerParameter(*tag.argument) : std::nullopt;
		if (name == "u") {
			state.underline = value ? *value != 0 : event_style.underline;
		}
		else {
			state.strikeout = value ? *value != 0 : event_style.strikeout;
		}
	}
	else if (name == "q") {
		auto const value = tag.argument ? IntegerParameter(*tag.argument) : std::nullopt;
		state.wrap_style = agi::ass::ResolveWrapMode(value.value_or(state.event_wrap_style), state.event_wrap_style);
	}
	else if (writes & (ass::field::Font | ass::NumericFontFields)) {
		state.font.ApplyLeaf(name, tag.argument, animation_power, MaxAbsCoordinate);
		auto const height = state.font.Request().height;
		if (!std::isfinite(height) || height <= 0.0 || height > MaxAbsCoordinate) {
			return AssStateError::InvalidGeometryParameter;
		}
	}

	return FiniteTransform(state.transform)
		? AssStateError::None : AssStateError::InvalidGeometryParameter;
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
	std::string commands;
	bool reusable = false;

	bool AppendTag(std::string& bundle, std::string_view name, std::string const& value) {
		if (value.empty()) {
			return false;
		}
		auto const start = bundle.size();
		bundle.append(name);
		bundle.append(value);
		if (reusable) {
			commands.append(name);
			if (name == "\\an") {
				commands.append(value);
			}
			else if (name == "\\pos" || name == "\\org") {
				reusable = value.find_first_not_of("0123456789-.,()") == std::string::npos
					&& !ass::ExactPlacementArguments(std::string_view(bundle).substr(start + 1)).empty();
			}
			else {
				reusable = value.find_first_not_of("0123456789-.") == std::string::npos && ass::ParseTagDecimal(value).has_value();
			}
		}
		return true;
	}
};

std::optional<RewriteDelta> MakeRewriteDelta(
	EvaluatedTransformState const& source,
	EvaluatedTransformState const& event_style,
	EvaluatedTransformState const& target,
	SerializedTransformState const& serialized,
	PerspectiveScalePolicy scale_policy,
	PerspectiveRepresentationPolicy representation_policy,
	bool best_fit,
	bool preserve_rotation_z, bool scoring) {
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
	delta.reusable = scoring;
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
	if (!inherit_alignment && !delta.AppendTag(delta.line_bundle, "\\an", FormatAssNumber(target.alignment, 0))) {
		return std::nullopt;
	}
	// A line-wide alignment override changes the renderer's default position.
	// Without the event Style margins here, keep position explicit in that case.
	bool const inherit_position = inherit_alignment
		&& SamePoint(target.position, event_style.position);
	if (!inherit_position && !delta.AppendTag(delta.line_bundle, "\\pos", serialized.position)) {
		return std::nullopt;
	}
	if (target.origin && !delta.keep_restricted_tags) {
		if (!serialized.origin || !delta.AppendTag(delta.line_bundle, "\\org", *serialized.origin)) {
			return std::nullopt;
		}
	}

	if (scale_policy == PerspectiveScalePolicy::Fit && (best_fit || !NearlyEqual(target.scale_x, event_style.scale_x))) {
		if (!delta.AppendTag(delta.run_bundle, "\\fscx", serialized.scale_x)) {
			return std::nullopt;
		}
	}
	if (scale_policy == PerspectiveScalePolicy::Fit && (best_fit || !NearlyEqual(target.scale_y, event_style.scale_y))) {
		if (!delta.AppendTag(delta.run_bundle, "\\fscy", serialized.scale_y)) {
			return std::nullopt;
		}
	}
	if (!delta.keep_shear_x_tags && (best_fit || !NearlyEqual(target.shear_x, event_style.shear_x))
		&& !delta.AppendTag(delta.run_bundle, "\\fax", serialized.shear_x)) {
		return std::nullopt;
	}
	if (!delta.keep_shear_y_tags && !delta.keep_restricted_tags && (best_fit || !NearlyEqual(target.shear_y, event_style.shear_y))
		&& !delta.AppendTag(delta.run_bundle, "\\fay", serialized.shear_y)) {
		return std::nullopt;
	}
	if (!delta.keep_restricted_tags) {
		if ((best_fit || !EquivalentRotation(target.rotation_x, event_style.rotation_x))
			&& !delta.AppendTag(delta.run_bundle, "\\frx", serialized.rotation_x)) {
			return std::nullopt;
		}
		if ((best_fit || !EquivalentRotation(target.rotation_y, event_style.rotation_y))
			&& !delta.AppendTag(delta.run_bundle, "\\fry", serialized.rotation_y)) {
			return std::nullopt;
		}
	}
	if (!delta.keep_rotation_z_tags && (best_fit || !EquivalentRotation(target.rotation_z, event_style.rotation_z))
		&& !delta.AppendTag(delta.run_bundle, "\\frz", best_fit && preserve_rotation_z ? FormatAssNumber(target.rotation_z, 9) : serialized.rotation_z)) {
		return std::nullopt;
	}

	return delta;
}


}

char const* DescribeAssStateError(AssStateError error) {
	switch (error) {
		case AssStateError::None: return "Perspective ASS state evaluated successfully";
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

std::optional<EvaluatedTransformState> ReadLanguageTransform(aegisub::ass::EventSnapshot const& event, int video_ms,
	aegisub::ass::BoundDialogue const* bound) {
	using namespace aegisub::ass;
	auto elapsed = static_cast<std::int64_t>(video_ms) - event.start;
	auto const& context = event.context;
	if (!context.duration_ms || elapsed < 0 || elapsed >= *context.duration_ms || event.event_style < 0 ||
		!context.effect.empty() || !event.tree || !event.tree->Diagnostics().empty() || HasUnmodeledMarkup(context.target, *event.tree)) return {};
	auto const line = event.At(video_ms, EvaluateMode::ValuesOnly, bound);
	if (!line.position || !line.alignment.number || !line.issues.empty() || line.uncertain_line ||
		std::ranges::any_of(line.operations, [](auto const& op) { return op.binding != Binding::Exact; })) return {};
	if (line.alignment.state != ValueState::Known || !std::isfinite(*line.alignment.number) ||
		GeometryRunConflict(line, PoseAxes | field::Border | field::Shadow)) return {};
	if (*line.alignment.number < 1 || *line.alignment.number > 9) return {};
	// GeometryRunConflict requires a nonempty set of uniform pose channels.
	// Color and other unrelated run boundaries do not change the transform.
	auto const& run = line.runs.front();
	auto const& a = run.attributes;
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

ass::PoseSource BindPerspectivePose(std::string_view text) {
	return ass::BindPose(ass::ParseDialogueText(std::string(text)), pose_fields, layout_fields);
}

PerspectiveEvent::PerspectiveEvent(AssFile const& file, AssDialogue const& line, Resolution resolution)
: start(line.Start.GetMillisecond()), end(line.End.GetMillisecond()), play_resolution(resolution), margins(line.Margin),
  wrap_style(agi::ass::ResolveWrapMode(file.GetScriptInfoAsInt("WrapStyle"), 0)),
  placement(ass::ReadSourcePlacement(line.Text.get())), disputed(agi::ass::HasDisputedBraceBlock(line.Text.get())) {
	auto source = BindPerspectivePose(line.Text.get());
	blocker = PoseBlocker(source);
	issue = std::move(source.issue);
	if (auto style = aegisub::ass_style_resolution::ResolveEventStyle(file, line.Style.get())) event_style = *style;
	std::string_view remaining = line.Text.get();
	while (!remaining.empty()) {
		auto const [kind, body] = ass::TakeSourceBlock(remaining);
		if (kind == ass::BlockKind::Comment) continue;
		if (kind == ass::BlockKind::Override) {
			auto& preview = blocks.emplace_back(ass::ReadGeometryPreview(body));
			preview->VisitResets([&](std::string const& name) {
				if (resets.contains(name)) return;
				if (auto style = aegisub::ass_style_resolution::ResolveResetStyle(file, name))
					resets.emplace(name, *style);
			});
		}
		else blocks.emplace_back(std::nullopt);
	}
}

AssStateResult PerspectiveEvent::At(std::int64_t video_ms) const {
	AssStateResult result;
	if (!FinitePositive(play_resolution.width)
		|| !FinitePositive(play_resolution.height)) {
		result.error = AssStateError::InvalidPlayResolution;
		return result;
	}
	if (video_ms < start || video_ms >= end) {
		result.error = AssStateError::InvalidCaptureTime;
		return result;
	}

	if (!event_style) {
		result.error = AssStateError::MissingEventStyle;
		return result;
	}

	WorkingState current{.font = aegisub::ass::AssFontStateEvaluator(aegisub::ass::MakeAssFontStyleBaseline(*event_style))};
	current.event_wrap_style = wrap_style;
	current.wrap_style = current.event_wrap_style;
	auto const event_time_ms = video_ms - start;
	auto const event_duration_ms = end - start;
	result.error = ResetToStyle(
		current, *event_style, margins, play_resolution, event_time_ms, false);
	if (result.error != AssStateError::None)
		return result;
	result.value.event_style_transform = current.transform;

	// A recovered reset can fail style lookup before any visible run is produced.
	result.apply_blocker = blocker;
	result.geometry_issue = issue;
	std::optional<WorkingState> first_run;
	result.error = ApplyLineWideTags(
		placement, current, margins, *event_style, play_resolution,
		event_time_ms, event_duration_ms, result.apply_blocker);
	if (result.error != AssStateError::None)
		return result;
	bool recovered_layout = disputed;
	for (auto const& preview : blocks) {
		if (preview) {
			recovered_layout |= preview->recovered_layout;
			if (preview->recovered_geometry) {
				MarkApplyBlocker(result.apply_blocker, AssApplyBlocker::RecoveredGeometry);
			}
			for (auto const& tag : preview->commands) {
				result.error = ApplyTag(
					current, tag, resets, margins, *event_style,
					play_resolution, event_time_ms, event_duration_ms,
					1.0, result.apply_blocker);
				if (result.error != AssStateError::None)
					return result;
			}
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

	result.recovered_layout = recovered_layout || (issue && (issue->fields & layout_fields));
	if (recovered_layout && result.apply_blocker == AssApplyBlocker::None) {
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
	ass::PoseSource source;
	EvaluatedTransformState source_state;
	EvaluatedTransformState event_style_state;
};

PerspectiveTagRewriter::PerspectiveTagRewriter(
	std::string_view source_text,
	EvaluatedTransformState const& source_state,
	EvaluatedTransformState const& event_style_state)
: data(std::make_shared<Data>(BindPerspectivePose(source_text), source_state, event_style_state)) {}

RewriteResult PerspectiveTagRewriter::Rewrite(
	EvaluatedTransformState const& target,
	SerializedTransformState const& serialized,
	PerspectiveScalePolicy scale_policy,
	PerspectiveRepresentationPolicy representation_policy,
	bool best_fit,
	bool preserve_rotation_z) const {
	return Evaluate(target, serialized, scale_policy, representation_policy, best_fit, preserve_rotation_z, nullptr);
}

std::optional<PerspectiveTagCost> PerspectiveTagRewriter::MeasureCost(
	EvaluatedTransformState const& target, SerializedTransformState const& serialized,
	PerspectiveScalePolicy scale_policy, PerspectiveRepresentationPolicy policy,
	bool best_fit, bool preserve_rotation_z) {
	auto const result = Evaluate(target, serialized, scale_policy, policy, best_fit, preserve_rotation_z, &previous);
	return result ? std::optional(result.cost) : std::nullopt;
}

RewriteResult PerspectiveTagRewriter::Evaluate(EvaluatedTransformState const& target,
	SerializedTransformState const& serialized, PerspectiveScalePolicy scale_policy,
	PerspectiveRepresentationPolicy representation_policy, bool best_fit, bool preserve_rotation_z, Trial* trial) const {
	RewriteResult result;
	auto const& source = data->source;
	switch (PoseBlocker(source)) {
		case AssApplyBlocker::UnsupportedMove: result.error = RewriteError::UnsupportedMove; break;
		case AssApplyBlocker::UnsupportedGeometryAnimation: result.error = RewriteError::UnsupportedGeometryAnimation; break;
		case AssApplyBlocker::UnsupportedNamedReset: result.error = RewriteError::UnsupportedNamedReset; break;
		case AssApplyBlocker::RecoveredGeometry: result.error = RewriteError::InvalidGeometryParameter; break;
		case AssApplyBlocker::None: break;
	}
	if (!result) return result;
	auto delta = MakeRewriteDelta(
		data->source_state, data->event_style_state, target, serialized, scale_policy,
		representation_policy, best_fit, preserve_rotation_z, trial != nullptr);
	if (!delta) {
		result.error = RewriteError::InvalidTarget;
		return result;
	}
	using namespace ass::field;
	if (!delta->changed) {
		result.text = source.tree->Source();
		result.cost.tag_count = static_cast<size_t>(std::ranges::count_if(source.sites, [](auto const& site) { return site.writes != Style; }));
	}
	else {
		auto replace = pose_fields;
		if (scale_policy == PerspectiveScalePolicy::Preserve) replace &= ~Scale;
		if (delta->keep_restricted_tags) replace &= ~(Origin | ShearY | RotateX | RotateY);
		if (delta->keep_shear_x_tags) replace &= ~ShearX;
		if (delta->keep_shear_y_tags) replace &= ~ShearY;
		if (delta->keep_rotation_z_tags) replace &= ~RotateZ;
		// Only fixed decimal arguments may vary. The same commands and replacement
		// mask on this immutable source keep every insertion and reset site fixed.
		auto const inserted = [&](size_t runs) { return delta->line_bundle.size() + (runs * delta->run_bundle.size()); };
		if (trial != nullptr && delta->reusable && trial->replace == replace && trial->commands == delta->commands) {
			result.cost.tag_count = trial->tag_count;
			result.cost.byte_count = trial->fixed_bytes + inserted(trial->run_insertions);
			return result;
		}
		try {
			auto output = ass::RewritePose(source, {.replace = replace, .line = delta->line_bundle, .run = delta->run_bundle});
			if (trial != nullptr && delta->reusable) {
				*trial = {.replace = replace, .commands = std::move(delta->commands),
					.fixed_bytes = output.text.size() - inserted(output.run_insertions),
					.run_insertions = output.run_insertions, .tag_count = output.tag_count};
			}
			result.text = std::move(output.text);
			result.cost.tag_count = output.tag_count;
		}
		catch (std::invalid_argument const&) {
			result.error = RewriteError::InvalidTarget;
			return result;
		}
	}
	result.changed = result.text != source.tree->Source();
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
