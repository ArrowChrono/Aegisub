// Copyright (c) 2022, arch1t3cht <arch1t3cht@gmail.com>
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
// ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

// Renderer-compatible forward math adapted from arch1t3cht/Aegisub commits
// f44883844f3179fb2f52b937854b1e6f2e014bee,
// 438aa6882b41f5488e31f3f4af31b324507e900b, and
// 947af58ad98e36dee47c6fbb88d89ae271cfa517.

#include "perspective_forward.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace perspective {
namespace {

constexpr double CameraDistanceBase = 312.5;
constexpr double DegreesToRadians = 3.1415926535897932384626433832795 / 180.0;

struct Vec3 {
	double x = 0.0;
	double y = 0.0;
	double z = 0.0;
};

bool IsFinite(Resolution resolution) {
	return std::isfinite(resolution.width) && std::isfinite(resolution.height);
}

bool IsUsable(Resolution resolution) {
	return IsFinite(resolution)
		&& resolution.width > 0.0 && resolution.height > 0.0
		&& resolution.width <= MaxAbsCoordinate && resolution.height <= MaxAbsCoordinate;
}

bool IsFiniteAndSafe(Vec2 point) {
	return std::isfinite(point.x) && std::isfinite(point.y)
		&& std::abs(point.x) <= MaxAbsCoordinate
		&& std::abs(point.y) <= MaxAbsCoordinate;
}

ForwardError BoundsError(BoundsKind kind) {
	switch (kind) {
		case BoundsKind::Text:
		case BoundsKind::Drawing:
			return ForwardError::None;
		case BoundsKind::MixedRuns:
			return ForwardError::UnsupportedMixedBounds;
		case BoundsKind::Dynamic:
			return ForwardError::UnsupportedDynamicBounds;
		case BoundsKind::FontUnavailable:
			return ForwardError::UnsupportedFontBounds;
	}
	return ForwardError::InvalidBounds;
}

ForwardError ValidateResolutionInput(Resolution resolution, bool require_positive) {
	if (!IsFinite(resolution)
		|| std::abs(resolution.width) > MaxAbsCoordinate
		|| std::abs(resolution.height) > MaxAbsCoordinate)
		return ForwardError::InvalidResolution;
	if (require_positive && !IsUsable(resolution))
		return ForwardError::InvalidResolution;
	return ForwardError::None;
}

struct ResolvedLayout {
	ForwardError error = ForwardError::None;
	Resolution value;
	double camera_distance = 0.0;
	double aspect = 1.0;
};

ResolvedLayout ResolveLayoutResolution(ForwardInput const& input) {
	if (auto const error = ValidateResolutionInput(input.play_resolution, true);
		error != ForwardError::None)
		return {error};

	Resolution layout = input.play_resolution;
	if (input.layout_resolution) {
		if (auto const error = ValidateResolutionInput(*input.layout_resolution, false);
			error != ForwardError::None)
			return {error};
		if (IsUsable(*input.layout_resolution))
			layout = *input.layout_resolution;
		else if (input.video_storage_resolution) {
			if (auto const error = ValidateResolutionInput(*input.video_storage_resolution, false);
				error != ForwardError::None)
				return {error};
			if (IsUsable(*input.video_storage_resolution))
				layout = *input.video_storage_resolution;
		}
	} else if (input.video_storage_resolution) {
		if (auto const error = ValidateResolutionInput(*input.video_storage_resolution, false);
			error != ForwardError::None)
			return {error};
		if (IsUsable(*input.video_storage_resolution))
			layout = *input.video_storage_resolution;
	}

	double const camera_distance =
		CameraDistanceBase * input.play_resolution.height / layout.height;
	double const aspect = (layout.width / input.play_resolution.width) / (layout.height / input.play_resolution.height);
	if (!std::isfinite(camera_distance) || camera_distance <= 0.0 || !std::isfinite(aspect) || aspect <= 0.0)
		return {ForwardError::InvalidResolution};
	return {.error = ForwardError::None, .value = layout, .camera_distance = camera_distance, .aspect = aspect};
}

ForwardError ValidateState(EvaluatedTransformState const& state) {
	if (state.event_time_ms < 0)
		return ForwardError::InvalidEventTime;
	if (state.alignment < 1 || state.alignment > 9)
		return ForwardError::InvalidAlignment;
	if (!IsFiniteAndSafe(state.position)
		|| (state.origin && !IsFiniteAndSafe(*state.origin)))
		return ForwardError::NonFiniteState;

	for (double const value : {
		state.scale_x, state.scale_y, state.shear_x, state.shear_y,
		state.rotation_x, state.rotation_y, state.rotation_z,
		state.outline_x, state.outline_y, state.shadow_x, state.shadow_y,
	}) {
		if (!std::isfinite(value))
			return ForwardError::NonFiniteState;
		if (std::abs(value) > MaxTransformParameter)
			return ForwardError::TransformParameterOutOfRange;
	}
	if (state.scale_x == 0.0 || state.scale_y == 0.0)
		return ForwardError::DegenerateScale;
	if (state.scale_x < 0.0 || state.scale_y < 0.0)
		return ForwardError::MirroredTransform;

	double const shear_determinant = 1.0 - state.shear_x * state.shear_y;
	double const shear_scale = 1.0 + std::abs(state.shear_x * state.shear_y);
	double const shear_epsilon =
		64.0 * std::numeric_limits<double>::epsilon() * shear_scale;
	if (!std::isfinite(shear_determinant) || std::abs(shear_determinant) <= shear_epsilon)
		return ForwardError::SingularTransform;
	if (shear_determinant < 0.0)
		return ForwardError::MirroredTransform;
	return ForwardError::None;
}

}

std::optional<double> ResolvePerspectiveLayoutAspect(ForwardInput const& input) {
	auto const resolved = ResolveLayoutResolution(input);
	if (resolved.error != ForwardError::None)
		return std::nullopt;
	return resolved.aspect;
}

Vec2 ResolveBoundsAlignmentShift(BaseBounds const& bounds, int alignment) {
	double const width = bounds.alignment_extent
		? bounds.alignment_extent->width : bounds.rectangle.Width();
	double const height = bounds.alignment_extent
		? bounds.alignment_extent->height : bounds.rectangle.Height();
	double horizontal = 0.0;
	double vertical = 0.0;
	switch ((alignment - 1) % 3) {
		case 1: horizontal = -width / 2.0; break;
		case 2: horizontal = -width; break;
		default: break;
	}
	switch ((alignment - 1) / 3) {
		case 0: vertical = -height; break;
		case 1: vertical = -height / 2.0; break;
		default: break;
	}
	return {horizontal + bounds.alignment_offset.x,
		vertical + bounds.alignment_offset.y};
}

namespace {

struct Rotation {
	double cosine, sine;

	explicit Rotation(double degrees)
	: cosine(std::cos(degrees * DegreesToRadians)), sine(std::sin(degrees * DegreesToRadians)) {}

	[[nodiscard]] Vec3 AroundZ(Vec3 v) const {
		return {.x = cosine * v.x - sine * v.y, .y = sine * v.x + cosine * v.y, .z = v.z};
	}
	[[nodiscard]] Vec3 AroundX(Vec3 v) const {
		return {.x = v.x, .y = cosine * v.y - sine * v.z, .z = sine * v.y + cosine * v.z};
	}
	[[nodiscard]] Vec3 AroundY(Vec3 v) const {
		return {.x = cosine * v.x - sine * v.z, .y = v.y, .z = sine * v.x + cosine * v.z};
	}
};

struct Orientation {
	Rotation z, x, y;
};

std::optional<Vec2> TransformPoint(
	Vec2 point,
	BaseBounds const& bounds,
	EvaluatedTransformState const& state,
	Vec2 origin,
	double camera_distance,
	double layout_aspect,
	double& denominator,
	Orientation const& rotation,
	ForwardJacobian* jacobian,
	std::size_t i) {
	Vec2 const shift = ResolveBoundsAlignmentShift(bounds, state.alignment);
	Vec3 value{
		.x = point.x * layout_aspect + point.y * state.shear_x + shift.x * layout_aspect,
		.y = point.x * layout_aspect * state.shear_y + point.y + shift.y,
		.z = 0.0,
	};
	Vec2 const scaled{.x = value.x * state.scale_x / 100.0, .y = value.y * state.scale_y / 100.0};
	value.x = scaled.x + (state.position.x - origin.x) * layout_aspect;
	value.y = scaled.y + state.position.y - origin.y;
	auto const after_z = rotation.z.AroundZ(value);
	auto const after_x = rotation.x.AroundX(after_z);
	value = rotation.y.AroundY(after_x);

	denominator = value.z + camera_distance;
	if (!std::isfinite(denominator) || !std::isfinite(value.x)
		|| !std::isfinite(value.y))
		return std::nullopt;
	double const projection = camera_distance / denominator;
	Vec2 result{
		.x = origin.x + value.x * projection / layout_aspect,
		.y = origin.y + value.y * projection,
	};
	if (!IsFiniteAndSafe(result))
		return std::nullopt;
	if (jacobian) {
		// Differentiate the perspective divide before restoring script units.
		auto project = [&](Vec3 d) -> Vec2 {
			return {.x = (d.x - value.x * d.z / denominator) * projection / layout_aspect,
				.y = (d.y - value.y * d.z / denominator) * projection};
		};
		auto local = [&](Vec3 d) {
			return project(rotation.y.AroundY(rotation.x.AroundX(rotation.z.AroundZ(d))));
		};
		Vec2 const dx = local({.x = 1, .y = 0, .z = 0});
		Vec2 const dy = local({.x = 0, .y = 1, .z = 0});
		Vec2 const unit_x{.x = 1, .y = 0}, unit_y{.x = 0, .y = 1};
		auto& j = *jacobian;
		j.position_x[i] = state.origin ? dx * layout_aspect : unit_x;
		j.position_y[i] = state.origin ? dy : unit_y;
		j.origin_x[i] = unit_x - j.position_x[i];
		j.origin_y[i] = unit_y - j.position_y[i];
		j.log_scale_x[i] = dx * scaled.x;
		j.log_scale_y[i] = dy * scaled.y;
		j.shear_x[i] = dx * (point.y * state.scale_x / 100.0);
		j.shear_y[i] = dy * (point.x * layout_aspect * state.scale_y / 100.0);
		// Z and X use negative ASS angles. Propagate each tangent through
		// only the rotations following its own axis.
		j.rotation_z[i] = project(rotation.y.AroundY(rotation.x.AroundX({.x = after_z.y, .y = -after_z.x, .z = 0})));
		j.rotation_x[i] = project(rotation.y.AroundY({.x = 0, .y = after_x.z, .z = -after_x.y}));
		j.rotation_y[i] = project({.x = -value.z, .y = 0, .z = value.x});
	}
	return result;
}
}

char const* DescribeForwardError(ForwardError error) {
	switch (error) {
		case ForwardError::None: return "valid forward transform";
		case ForwardError::UnsupportedMixedBounds: return "mixed text and drawing runs do not have a stable base bounds";
		case ForwardError::UnsupportedDynamicBounds: return "dynamic geometry has no single base bounds";
		case ForwardError::UnsupportedFontBounds: return "font metrics are unavailable for base bounds";
		case ForwardError::InvalidBounds: return "base bounds are invalid";
		case ForwardError::InvalidResolution: return "PlayRes/LayoutRes/video resolution is invalid";
		case ForwardError::InvalidEventTime: return "event-relative evaluation time is invalid";
		case ForwardError::InvalidAlignment: return "alignment must be in the range 1..9";
		case ForwardError::NonFiniteState: return "evaluated ASS state is not finite";
		case ForwardError::TransformParameterOutOfRange: return "transform parameter exceeds the supported range";
		case ForwardError::DegenerateScale: return "scale must not be zero";
		case ForwardError::MirroredTransform: return "mirrored transforms are not supported for ordered quads";
		case ForwardError::SingularTransform: return "shear transform is singular";
		case ForwardError::ProjectionDomain: return "perspective denominator crosses or approaches zero";
		case ForwardError::InvalidQuad: return "forward transform produced an invalid quad";
		case ForwardError::SingularHomography: return "forward homography is singular";
	}
	return "unknown forward error";
}

ForwardResult ForwardQuad(ForwardInput const& input) {
	return ForwardQuad(input, input.state);
}

namespace {
struct ProjectedCorners {
	ForwardError error;
	Quad quad{};
	Resolution layout{};
	double camera_distance = 0;
};

ProjectedCorners ProjectCorners(ForwardInput const& input, EvaluatedTransformState const& state,
	ForwardJacobian* jacobian) {
	if (auto const bounds_error = BoundsError(input.bounds.kind);
		bounds_error != ForwardError::None)
		return {bounds_error};
	if (ValidateRect(input.bounds.rectangle) != GeometryError::None)
		return {ForwardError::InvalidBounds};
	if (input.bounds.alignment_extent && !IsUsable(*input.bounds.alignment_extent))
		return {ForwardError::InvalidBounds};
	if (!IsFiniteAndSafe(input.bounds.alignment_offset))
		return {ForwardError::InvalidBounds};
	if (auto const state_error = ValidateState(state);
		state_error != ForwardError::None)
		return {state_error};
	auto const resolution = ResolveLayoutResolution(input);
	if (resolution.error != ForwardError::None)
		return {resolution.error};
	// xy-VSFilter and libass transform geometry in the layout's metric before
	// shear/rotation. Text bounds already account for glyph width and spacing
	// having different script scaling. Normalize the metric by its Y scale so
	// camera_distance retains its existing script-Y units, then undo the X
	// aspect after projection to return script coordinates to the caller.

	Vec2 const origin = state.origin.value_or(state.position);
	Orientation const rotation{
		.z = Rotation(-state.rotation_z),
		.x = Rotation(-state.rotation_x),
		.y = Rotation(state.rotation_y),
	};
	Quad const source_quad = MakeQuad(input.bounds.rectangle);
	std::array<Vec2, 4> projected;
	std::array<double, 4> denominators {};
	for (std::size_t index = 0; index < source_quad.size(); ++index) {
		auto const transformed = TransformPoint(
			source_quad[index], input.bounds, state, origin,
			resolution.camera_distance, resolution.aspect, denominators[index], rotation, jacobian, index);
		if (!transformed)
			return {ForwardError::ProjectionDomain};
		projected[index] = *transformed;
	}

	double min_denominator = denominators[0];
	double denominator_scale = std::abs(denominators[0]);
	for (double const denominator : denominators) {
		min_denominator = std::min(min_denominator, denominator);
		denominator_scale = std::max(denominator_scale, std::abs(denominator));
	}
	double const denominator_epsilon =
		128.0 * std::numeric_limits<double>::epsilon() * denominator_scale;
	// Projection domain: every corner must sit strictly in front of the
	// camera, by a margin real against the configuration's own scale. One
	// condition covers all the degenerate shapes: a straddle (corners on
	// both sides of the camera), an all-behind set (which would project to
	// a mirror image of the quad), and the all-zero degenerate (eps is 0
	// and min is 0). libass itself never renders such geometry: its
	// normalized frame (ass_render.c restore_transform) pins the nearest
	// bbox corner at unit depth, so in-bbox corners cannot reach the
	// camera, and ass_outline_transform_3d's 0.1 floor is a distant safety
	// net for points beyond the bbox rather than a rendering rule for
	// them. Following that floor here would flatten legitimate perspective
	// gradients whose denominators merely sit close to the camera
	// distance, so the honest answer is to reject instead.
	if (min_denominator <= denominator_epsilon)
		return {ForwardError::ProjectionDomain};

	return {.error = ForwardError::None, .quad = projected,
		.layout = resolution.value, .camera_distance = resolution.camera_distance};
}

ForwardResult Reconstruct(Rect bounds, ProjectedCorners const& corners) {
	auto const& quad = corners.quad;
	auto const homography = MakeHomography(bounds, quad);
	if (!homography) {
		// MakeHomography validates the quad. Only failures need to distinguish
		// a malformed outline from a singular transform of a valid outline.
		auto const validation = ValidateQuad(quad);
		auto const error = homography.error == GeometryError::ProjectionDomain
			? ForwardError::ProjectionDomain : ForwardError::SingularHomography;
		return {.error = validation ? error : ForwardError::InvalidQuad,
			.geometry_error = homography.error, .quad = quad, .transform = {},
			.resolved_layout = corners.layout, .camera_distance = corners.camera_distance};
	}
	return {ForwardError::None, GeometryError::None, quad, homography.value,
			corners.layout, corners.camera_distance};
}
}

ForwardResult ForwardQuad(ForwardInput const& input, EvaluatedTransformState const& state,
	ForwardJacobian* jacobian) {
	auto const corners = ProjectCorners(input, state, jacobian);
	if (corners.error != ForwardError::None) {
		return {.error = corners.error};
	}
	return Reconstruct(input.bounds.rectangle, corners);
}

std::optional<ForwardResult> TryForwardQuad(ForwardInput const& input, EvaluatedTransformState const& state,
	std::span<Vec2 const, 4> reference, Vec2 limits) {
	auto const corners = ProjectCorners(input, state, nullptr);
	if (corners.error != ForwardError::None) {
		return std::nullopt;
	}
	// Residuals use the reconstructed matrix. Allow its entire corner error
	// plus rounding of the axis limits before discarding a trial.
	double const slack = 2 * HomographyCornerTolerance(corners.quad);
	for (size_t i = 0; i < reference.size(); ++i) {
		auto const delta = corners.quad[i] - reference[i];
		if (std::abs(delta.x) > limits.x + slack || std::abs(delta.y) > limits.y + slack) {
			return std::nullopt;
		}
	}
	auto const result = Reconstruct(input.bounds.rectangle, corners);
	return result ? std::optional(result) : std::nullopt;
}
}
