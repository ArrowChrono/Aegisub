#include "visual_geometry_link.h"

#include "ass/binder.h"
#include "ass/geometry_edit.h"
#include "ass/geometry_source.h"
#include "ass/semantics.h"
#include "ass_dialogue.h"
#include "ass_style.h"
#include "geometry/path_transform.h"
#include "translation_service.h"
#include "visual_ass_edit.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace aegisub::visual_geometry {
namespace {
struct State {
	Vector2D position, origin, scale;
	float rx = 0, ry = 0, rz = 0, fax = 0, fay = 0;
};

// Source errors apply even to a whole-trajectory translation. Check the
// highest-priority reason first so that a later test cannot mask it.
std::string SourceError(ass::GeometrySource const& facts, AssDialogue const& line, AssStyle const *style,
						Vector2D script_size, Vector2D position) {
	// Protect authored scrolling commands even when a file reader clears them
	// or their arguments fail. The case-insensitive names cover both standard targets.
	if (ass::BindEffect(ass::Target::VSFilter, ass::FileInput(!line.ExtradataIds.get().empty()), line.Effect.get(), line.Text.get()).Recognized()) {
		return _("Scrolling dialogue effects do not have a supported geometry transform.");
	}
	if (facts.noncanonical) {
		return _("Noncanonical geometry tags are parsed differently by visual tools and renderers. Normalize their spelling before linking.");
	}
	if (facts.malformed_position) {
		return _("Malformed position or move parameters cannot be linked safely. Use complete canonical pos or move parameters, or disable geometry linking.");
	}
	if (!facts.has_position && !facts.has_move) {
		if (facts.has_reset || facts.repeated_alignment) {
			return _("Implicit positioning with style resets or ambiguous alignment cannot be linked safely. Set an explicit pos or disable geometry linking.");
		}
		auto const margins = style != nullptr ? ass::ResolveMargins(line.Margin, style->Margin) : line.Margin;
		int const fallback = style != nullptr ? style->alignment : 2;
		int const alignment = facts.alignment.value_or(0) != 0 ? *facts.alignment : fallback;
		auto const [x, y] = ass::DefaultAnchor(script_size.X(), script_size.Y(), alignment, margins);
		if (style == nullptr || x != std::trunc(x) || y != std::trunc(y) || x != position.X() || y != position.Y()) {
			return _("The implicit default position cannot be linked consistently with the renderer. Set an explicit pos or disable geometry linking.");
		}
	}
	if (facts.has_position && facts.has_move) {
		return _("Conflicting position and move tags cannot be linked safely.");
	}
	if (facts.animated) {
		return _("Animated geometry cannot be linked. Disable geometry linking to edit this line.");
	}
	return {};
}

std::string StaticPoseError(ass::GeometrySource::PoseChange change) {
	using enum ass::GeometrySource::PoseChange;
	switch (change) {
		case Reset: return _("Style resets cannot be linked safely.");
		case CombinedScale: return _("Combined scale tags cannot be linked safely; use fscx and fscy.");
		case BetweenRuns: return _("Visible runs do not have one static geometry transform.");
		case LeadingReset:
		case RepeatedAxis: return _("Duplicate pose tags or style resets cannot be linked safely.");
		case None: return {};
	}
	throw std::logic_error("Unknown geometry pose change");
}

std::string ClipOrientationError(AssDialogue const& line, AssStyle const *style) {
	auto const tree = ass::ParseDialogueText(line.Text.get(), ass::LeafMode::Omit);
	// A recovered preview cannot establish safe clip orientation for a rewrite.
	if (std::ranges::any_of(tree->Diagnostics(), [](auto const& issue) { return issue.code == "invalid_transform"; })) {
		return _("The text orientation could not be determined for the linked clip.");
	}
	ass::Context context;
	if (style != nullptr) {
		context.event.family = style->font;
	}
	for (auto target : {ass::Target::Libass, ass::Target::VSFilter}) {
		context.target = target;
		auto const vertical = ass::HasVerticalText(tree, context);
		if (!vertical) {
			return _("The text orientation could not be determined for the linked clip.");
		}
		if (*vertical) {
			return _("Vertical fonts do not have a supported static clip transform in this phase.");
		}
	}
	return {};
}
}

struct Snapshot::Impl {
	AssDialogue source;
	State state;
	Vector2D script_size;
	ass::PreparedAffineGeometry geometry;
	std::string validation_error;
	bool translation_allowed = false;
	bool moving = false;
	Impl(AssDialogue const& line, AssStyle const *style, Vector2D script_size);
};
Snapshot::Impl::Impl(AssDialogue const& line, AssStyle const *style, Vector2D script_size)
	: source(line), script_size(script_size), geometry(line.Text.get()) {
	source.Id = line.Id;
	source.Row = line.Row;
	ass::GeometrySource facts;
	auto const parsed = visual_edit::ReadTransform(line, style, script_size, &facts);
	moving = parsed.placement.move.has_value();
	state = {.position = parsed.placement.position, .origin = parsed.placement.origin.value_or(parsed.placement.position), .scale = parsed.scale, .rx = parsed.rotation_x, .ry = parsed.rotation_y, .rz = parsed.rotation_z, .fax = parsed.fax, .fay = parsed.fay};
	validation_error = SourceError(facts, line, style, script_size, state.position);
	translation_allowed = validation_error.empty();
	if (translation_allowed) {
		validation_error = StaticPoseError(facts.last_change);
		if (validation_error.empty() && geometry.HasClip()) {
			validation_error = ClipOrientationError(line, style);
		}
	}
}

Snapshot::Snapshot(AssDialogue const& source, AssStyle const *style, Vector2D script_size)
	: impl(std::make_unique<Impl>(source, style, script_size)) {}
Snapshot::~Snapshot() = default;
Snapshot::Snapshot(Snapshot&&) noexcept = default;
Snapshot& Snapshot::operator=(Snapshot&&) noexcept = default;
AssDialogue const& Snapshot::Source() const { return impl->source; }
bool Snapshot::HasClip() const { return impl->geometry.HasClip(); }
bool Snapshot::HasOrigin() const { return impl->geometry.HasOrigin(); }

PlanResult Plan(std::span<Request const> requests, Vector2D layout_size, bool restore_source) {
	PlanResult result;
	result.edits.reserve(requests.size());
	auto reject = [](std::string message) { return PlanResult{.edits = {}, .error = std::move(message)}; };
	for (auto const& request : requests) {
		if (!request.source)
			throw std::logic_error("Geometry linking requires a captured source");
		auto const& snapshot = *request.source->impl;
		auto const& source = snapshot.source;
		if (restore_source || request.restore_source || request.edits.empty()) {
			result.edits.push_back({.id = source.Id, .row = source.Row, .original_text = source.Text.get(), .text = source.Text.get()});
			continue;
		}
		auto const edits = request.edits;
		auto kind = edits.front().kind;
		auto translation = edits.front().translation;
		bool mixed = false;
		for (auto const& edit : edits) {
			if (edit.kind == EditKind::Translation) {
				kind = EditKind::Translation;
				translation = edit.translation;
			}
		}
		if (std::ranges::any_of(edits, [](auto const& edit) { return edit.kind == EditKind::Endpoint; }))
			kind = EditKind::Endpoint;
		for (auto const& edit : edits) {
			if (edit.kind == kind) {
				if (kind == EditKind::Translation && (edit.translation - translation).SquareLen() > 0.000001f)
					mixed = true;
				continue;
			}
			if (kind == EditKind::Translation && edit.tag == "\\org") {
				AssOverrideTag parsed(edit.tag + edit.value);
				Vector2D const target(parsed.Params[0].Get<float>(), parsed.Params[1].Get<float>());
				if ((target - snapshot.state.origin - translation).SquareLen() > 0.000001f)
					mixed = true;
			}
			else
				mixed = true;
		}
		bool const linked_object = kind == EditKind::Translation || kind == EditKind::Endpoint
									   ? snapshot.geometry.HasClip() || snapshot.geometry.HasOrigin()
									   : snapshot.geometry.HasClip();
		AssDialogue candidate(snapshot.source);
		if (linked_object) {
			if (mixed)
				return reject(_("Selected features request incompatible geometry edits on the same line. Select a position or one origin, or disable geometry linking."));
			if (!snapshot.validation_error.empty() && !(kind == EditKind::Translation && snapshot.translation_allowed)) {
				return reject(snapshot.validation_error);
			}
			if (kind == EditKind::Endpoint)
				return reject(_("Editing a single move endpoint or its time cannot preserve attached geometry over the complete trajectory. Use Drag double-click to translate the complete trajectory, or disable geometry linking."));
			perspective::Matrix3 transform;
			if (kind == EditKind::Translation)
				transform = perspective::Matrix3({1, 0, translation.X(), 0, 1, translation.Y(), 0, 0, 1});
			else {
				State next = snapshot.state;
				for (auto const& edit : edits) {
					AssOverrideTag parsed(edit.tag + edit.value);
					if (edit.tag == "\\fscx")
						next.scale = Vector2D(parsed.Params[0].Get<float>(), next.scale.Y());
					if (edit.tag == "\\fscy")
						next.scale = Vector2D(next.scale.X(), parsed.Params[0].Get<float>());
					if (edit.tag == "\\frz")
						next.rz = parsed.Params[0].Get<float>();
					if (edit.tag == "\\org")
						next.origin = Vector2D(parsed.Params[0].Get<float>(), parsed.Params[1].Get<float>());
					if (edit.tag == "\\frx")
						next.rx = parsed.Params[0].Get<float>();
					if (edit.tag == "\\fry")
						next.ry = parsed.Params[0].Get<float>();
				}
				if (kind == EditKind::Perspective || snapshot.state.rx != 0 || snapshot.state.ry != 0 || next.rx != 0 || next.ry != 0)
					return reject(_("Perspective clip linking is not supported in this phase. Disable geometry linking to edit this pose."));
				if (snapshot.moving)
					return reject(_("A moving line has no single static clip transform. Translate its complete trajectory, or disable geometry linking."));
				if (snapshot.state.scale.X() <= 0 || snapshot.state.scale.Y() <= 0 || next.scale.X() <= 0 || next.scale.Y() <= 0)
					return reject(_("Non-positive scales cannot be linked. Use positive X and Y scales."));
				double const aspect = (layout_size.X() / snapshot.script_size.X()) / (layout_size.Y() / snapshot.script_size.Y());
				auto matrix = [&](State const& state) {
					double const theta = -state.rz * std::numbers::pi / 180;
					double const cosine = std::cos(theta), sine = std::sin(theta);
					double const sx = state.scale.X() / 100.0, sy = state.scale.Y() / 100.0;
					double const a = cosine * sx - sine * sy * state.fay;
					double const b = (cosine * sx * state.fax - sine * sy) / aspect;
					double const d = (sine * sx + cosine * sy * state.fay) * aspect;
					double const e = sine * sx * state.fax + cosine * sy;
					auto const offset = state.position - state.origin;
					double const tx = state.origin.X() + cosine * offset.X() - sine * offset.Y() / aspect;
					double const ty = state.origin.Y() + sine * offset.X() * aspect + cosine * offset.Y();
					return perspective::Matrix3({a, b, tx, d, e, ty, 0, 0, 1});
				};
				auto const before = matrix(snapshot.state), after = matrix(next);
				auto inverse = before.Inverse();
				if (!inverse || !after.Inverse())
					return reject(_("Zero scale or singular shear cannot be linked. Use nonzero scales and a nonsingular pose."));
				transform = after * *inverse;
			}
			auto const affine = perspective::ToAffine(transform);
			if (!affine)
				return reject(_("Geometry linking requires a finite affine transform."));
			auto linked = snapshot.geometry.Transform(*affine, kind == EditKind::Translation);
			if (!linked.success)
				return reject(_(linked.error));
			candidate.Text = linked.text;
		}
		for (auto const& edit : edits)
			aegisub::visual_edit::SetOverride(candidate, edit.tag, edit.value);
		result.edits.push_back({.id = source.Id, .row = source.Row, .original_text = source.Text.get(), .text = candidate.Text.get()});
	}
	return result;
}
}
