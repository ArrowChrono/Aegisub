#include "video_measure.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "automation/automation_text_extents.h"
#include "translation_service.h"
#include "options.h"
#include "video_overlay_draw_context.h"
#include "visual_tool_measure_shared.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <libaegisub/format.h>

namespace aegisub::gacui {

static bool MeasureAssText(AssStyle *style, std::string const& text, double& width,
						   double& height, double& descent, double& leading) {
	return Automation4::CalculateAutomationTextExtents(*style, text, width, height, descent, leading);
}

static VisualGuideOverlayStyle GuideStyle() {
	VisualGuideOverlayStyle style;
	style.line_colour = OPT_GET("Colour/Visual Tools/Lines Primary")->GetColor();
	style.highlight_colour = OPT_GET("Colour/Visual Tools/Highlight Primary")->GetColor();
	style.label_font_size = static_cast<int>(OPT_GET("Tool/Visual/Coordinate Font Size")->GetInt());
	return style;
}

static bool InsideVideo(Vector2D position, VisualGuideViewport const& viewport) {
	return IsVisualGuideViewportMappable(viewport) &&
		   position.X() >= viewport.canvas_x && position.Y() >= viewport.canvas_y &&
		   position.X() <= viewport.canvas_x + viewport.canvas_width &&
		   position.Y() <= viewport.canvas_y + viewport.canvas_height;
}

class MeasureRenderSnapshot final : public VisualToolRenderSnapshot {
	public:
	std::shared_ptr<const VisualToolRenderSnapshot> tool;
	VideoMeasureSnapshot state;
	VisualGuideViewport viewport;
	Vector2D canvas_size;
	VisualGuideOverlayStyle style;
	visual_measure::PerspectiveOverlayStyle perspective_style;
	std::vector<VisualGuideLabelGeometry> labels;
	bool active = false;
	bool active_overlay_visible = true;
	bool modified = false;
	bool creating = false;
	bool bound_editable = false;
	bool off_frame = false;
	perspective::PerspectiveQuadHandle active_handle = perspective::PerspectiveQuadHandle::None;

	explicit MeasureRenderSnapshot(std::shared_ptr<const VisualToolRenderContext> context)
		: VisualToolRenderSnapshot(std::move(context)) {}
	void Draw(VideoOverlayDrawContext& target) const override;
	[[nodiscard]] std::optional<VisualToolFeatureKey> HitTest(Vector2D const& point) const override {
		return active_overlay_visible && tool ? tool->HitTest(point) : std::nullopt;
	}
	void DrawLiveFeedback(Vector2D const& point) const override {
		if (active_overlay_visible && tool)
			tool->DrawLiveFeedback(point);
	}
	[[nodiscard]] bool HasMouseDrivenFeedback() const override {
		return active_overlay_visible && tool && tool->HasMouseDrivenFeedback();
	}
};

void MeasureRenderSnapshot::Draw(VideoOverlayDrawContext& target) const {
	VisualGuideOverlay overlay;
	auto const& guides = state.guides;
	overlay.Draw(target, viewport, {.generation = guides.generation, .guides = guides.guides, .selected_id = guides.selected_id}, style);
	if (!active_overlay_visible)
		return;
	if (tool)
		tool->Draw(target);
	if (!active)
		return;
	if (state.mode == MeasureMode::PerspectiveQuad) {
		bool const valid = state.target_quad && static_cast<bool>(perspective::ValidateQuad(*state.target_quad));
		visual_measure::DrawPerspective(target, viewport, canvas_size,
										{.current = state.current_quad, .target = state.target_quad, .reachable = state.reachable_quad, .creating = creating, .editable = bound_editable, .off_frame = off_frame, .modified = modified, .valid = valid, .best_fit = state.best_fit, .active_handle = active_handle, .edge_anchor = state.edge_anchor, .diagnostic = state.diagnostic}, perspective_style);
		if (state.diagnostic.empty() && !state.feedback.empty())
			target.DrawText(state.feedback, static_cast<int>(viewport.canvas_x) + 8,
							static_cast<int>(viewport.canvas_y) + 8,
							{.size = style.label_font_size, .colour = perspective_style.line_primary});
		return;
	}
	if (state.guide_preview) {
		overlay.DrawGuide(target, viewport, *state.guide_preview, true, style);
		visual_measure::DrawGuideHandles(target, viewport, *state.guide_preview, style);
	}
	else if (guides.selected_id) {
		auto const found = std::ranges::find(guides.guides, *guides.selected_id, &VisualGuide::id);
		if (found != guides.guides.end())
			visual_measure::DrawGuideHandles(target, viewport, *found, style);
	}
	if (!state.diagnostic.empty())
		target.DrawText(state.diagnostic, static_cast<int>(viewport.canvas_x) + 8,
						static_cast<int>(viewport.canvas_y) + 8,
						{.size = style.label_font_size, .colour = perspective_style.invalid_line});
}

std::shared_ptr<const VisualToolRenderSnapshot> VideoMeasure::Compose(
	std::shared_ptr<const VisualToolRenderSnapshot> tool,
	std::shared_ptr<const VisualToolRenderContext> context,
	VisualGuideViewport const& viewport, Vector2D canvas_size,
	std::function<VideoOverlayTextExtent(std::string const&, VideoOverlayTextStyle const&)> const& measure_text,
	bool active_overlay_visible) const {
	auto state = Snapshot();
	if (!active && state.guides.guides.empty() && (active_overlay_visible || !tool))
		return tool;
	auto snapshot = std::make_shared<MeasureRenderSnapshot>(std::move(context));
	snapshot->tool = std::move(tool);
	snapshot->state = std::move(state);
	snapshot->viewport = viewport;
	snapshot->canvas_size = canvas_size;
	snapshot->style = GuideStyle();
	snapshot->perspective_style = {
		.line_primary = OPT_GET("Colour/Visual Tools/Lines Primary")->GetColor(),
		.line_secondary = OPT_GET("Colour/Visual Tools/Lines Secondary")->GetColor(),
		.highlight_primary = OPT_GET("Colour/Visual Tools/Highlight Primary")->GetColor(),
		.highlight_secondary = OPT_GET("Colour/Visual Tools/Highlight Secondary")->GetColor(),
		.invalid_line = OPT_GET("Colour/Visual Tools/Perspective Invalid Line")->GetColor(),
		.invalid_handle = OPT_GET("Colour/Visual Tools/Perspective Invalid Handle")->GetColor(),
		.label_font_size = snapshot->style.label_font_size,
		.ui_scale = 1.0f};
	snapshot->active = active;
	snapshot->active_overlay_visible = active_overlay_visible;
	snapshot->modified = quad.IsModified();
	snapshot->creating = creation.has_value();
	snapshot->bound_editable = quad.IsEditable();
	snapshot->off_frame = off_frame;
	snapshot->active_handle = quad.ActiveHandle();
	snapshot->labels.reserve(snapshot->state.guides.guides.size());
	for (auto const& guide : snapshot->state.guides.guides)
		snapshot->labels.push_back(ComputeMeasurementLabelGeometry(measure_text, guide, viewport,
																   VisualGuideToCanvas(guide.first, viewport), VisualGuideToCanvas(guide.second, viewport), snapshot->style));
	return snapshot;
}

bool VideoMeasure::ActiveOverlayVisible(VisualToolRenderSnapshot const *snapshot) {
	auto const *measure = dynamic_cast<MeasureRenderSnapshot const *>(snapshot);
	return !measure || measure->active_overlay_visible;
}

VisualToolRenderSnapshot const *VideoMeasure::Unwrap(VisualToolRenderSnapshot const *snapshot) {
	if (auto const *measure = dynamic_cast<MeasureRenderSnapshot const *>(snapshot))
		return measure->active_overlay_visible ? measure->tool.get() : nullptr;
	return snapshot;
}

visual_edit::CaptureAction VideoMeasure::Pointer(
	visual_edit::PointerInput const& input, VisualGuideViewport const& viewport,
	VisualToolRenderSnapshot const *drawn) {
	if (!active)
		return visual_edit::CaptureAction::None;
	if (input.phase == visual_edit::PointerPhase::Press) {
		auto const *snapshot = dynamic_cast<MeasureRenderSnapshot const *>(drawn);
		if (IsInteracting() || !snapshot || !snapshot->active_overlay_visible || snapshot->state.mode != mode || !InsideVideo(input.position, viewport))
			return visual_edit::CaptureAction::None;
		auto const point = CanvasToVisualGuide(input.position, viewport);
		if (!point)
			return visual_edit::CaptureAction::None;
		diagnostic.clear();
		feedback.clear();
		diagnostic_from_solver = false;
		if (mode == MeasureMode::Segment) {
			auto const& guide_state = snapshot->state.guides;
			auto const hit = HitTestVisualGuides(input.position,
												 {.generation = guide_state.generation, .guides = guide_state.guides, .selected_id = guide_state.selected_id},
												 viewport, snapshot->labels, 5.0);
			if (hit) {
				auto const found = std::ranges::find(guide_state.guides, hit.id, &VisualGuide::id);
				if (found == guide_state.guides.end())
					throw std::logic_error("Guide hit has no source geometry");
				original_guide = *found;
				guides.Select(hit.id);
				guide_start = ClampVisualGuidePointToScript(*point, viewport);
				guide_gesture = hit.part == VisualGuideHitPart::FirstEndpoint ? GuideGesture::FirstEndpoint : hit.part == VisualGuideHitPart::SecondEndpoint ? GuideGesture::SecondEndpoint
																																							 : GuideGesture::Line;
			}
			else {
				guides.Select(std::nullopt);
				auto const first = ClampVisualGuidePointToScript(*point, viewport);
				guide_preview = VisualGuide{.id = "preview", .first = first, .second = first};
				guide_gesture = GuideGesture::Create;
			}
			return visual_edit::CaptureAction::Capture;
		}
		if (!quad.IsEditable() || off_frame || !source)
			return visual_edit::CaptureAction::None;
		perspective::Vec2 const script_point{.x = point->x, .y = point->y};
		if (snapshot->state.target_quad) {
			auto canvas_quad = *snapshot->state.target_quad;
			for (auto& corner : canvas_quad) {
				auto const canvas = VisualGuideToCanvas({.x = corner.x, .y = corner.y}, viewport);
				corner = {.x = canvas.X(), .y = canvas.Y()};
			}
			auto const handle = perspective::HitTestPerspectiveQuad(canvas_quad, {.x = input.position.X(), .y = input.position.Y()}, 5.0);
			if (input.alt) {
				auto const anchor = visual_measure::EdgeAnchorForHandle(handle);
				if (anchor != perspective::PerspectiveEdgeAnchor::None) {
					if (best_fit)
						diagnostic = _("Best Fit (No Reduction) ignores held edges; the previous edge selection is kept.");
					else {
						edge_anchor = edge_anchor == anchor ? perspective::PerspectiveEdgeAnchor::None : anchor;
						Solve();
					}
					return visual_edit::CaptureAction::None;
				}
			}
			if (handle != perspective::PerspectiveQuadHandle::None) {
				auto const error = quad.BeginGesture(handle, script_point);
				if (error != perspective::PerspectiveQuadEditError::None) {
					diagnostic = visual_measure::LocalizedQuadEditError(error);
					return visual_edit::CaptureAction::None;
				}
				return visual_edit::CaptureAction::Capture;
			}
		}
		creation = Creation{.anchor = script_point, .canvas_anchor = input.position, .preview = perspective::PerspectiveQuadFromOppositeCorners(script_point, script_point, perspective::PerspectiveFirstEdgeDirection(*source))};
		return visual_edit::CaptureAction::Capture;
	}
	if (!IsInteracting())
		return visual_edit::CaptureAction::None;
	if (input.phase == visual_edit::PointerPhase::Move || input.phase == visual_edit::PointerPhase::Release) {
		UpdatePointer(input, viewport);
		if (input.phase == visual_edit::PointerPhase::Release || !input.left_down) {
			EndPointer(input.position, viewport);
			return visual_edit::CaptureAction::Release;
		}
	}
	return visual_edit::CaptureAction::None;
}

void VideoMeasure::SetActive(bool value) {
	if (active == value)
		return;
	Cancel();
	active = value;
	mode = MeasureMode::Segment;
	quad.Clear();
	source.reset();
	apply_context.reset();
	creation.reset();
	edge_anchor = perspective::PerspectiveEdgeAnchor::None;
	reachable.reset();
	feasible = false;
	diagnostic.clear();
	feedback.clear();
}

void VideoMeasure::SetMode(MeasureMode value) {
	if (mode == value)
		return;
	Cancel();
	mode = value;
	quad.Clear();
	source.reset();
	creation.reset();
	edge_anchor = perspective::PerspectiveEdgeAnchor::None;
	reachable.reset();
	feasible = false;
	diagnostic.clear();
	feedback.clear();
}

void VideoMeasure::RefreshOptions() {
	fit_text = OPT_GET("Tool/Visual/Perspective/Fit Text")->GetBool();
	best_fit = OPT_GET("Tool/Visual/Perspective/Best Fit")->GetBool();
	fax_frz_only = OPT_GET("Tool/Visual/Perspective/Fax Frz Only")->GetBool();
	decimal_places = static_cast<int>(std::clamp<std::int64_t>(
		OPT_GET("Tool/Visual/Perspective/Decimal Places")->GetInt(), 0, perspective::kMaxPerspectiveDecimalPlaces));
	shape_tolerance = OPT_GET("Tool/Visual/Perspective/Shape Tolerance")->GetDouble();
	Solve();
}

void VideoMeasure::Solve() {
	reachable.reset();
	feasible = false;
	if (diagnostic_from_solver)
		diagnostic.clear();
	diagnostic_from_solver = false;
	if (!active || mode != MeasureMode::PerspectiveQuad || off_frame || !source || !apply_context ||
		!quad.IsEditable() || !quad.IsModified() || !quad.Target() || !quad.Validation() || !*quad.Validation())
		return;
	auto const solved = visual_measure::SolvePerspectivePreview(*source, *quad.Target(), apply_context->output_mapping,
																{.fit_text = fit_text, .best_fit = best_fit, .fax_frz_only = fax_frz_only, .decimal_places = decimal_places, .shape_tolerance = shape_tolerance, .edge_anchor = edge_anchor});
	feasible = solved.feasible;
	reachable = solved.reachable;
	if (solved.error == perspective::SolverError::NoFeasibleCandidate) {
		diagnostic = visual_measure::UnreachableTargetDiagnostic(solved.no_feasible_reason, solved.no_feasible_metrics, decimal_places);
		diagnostic_from_solver = true;
	}
}

void VideoMeasure::Rebind(AssFile const *file, AssDialogue const *line,
						  std::optional<perspective::PerspectiveApplyContext> context,
						  bool preserve_target, bool accept_current) {
	Cancel();
	apply_context = context;
	feedback.clear();
	diagnostic_from_solver = false;
	if (!active || mode != MeasureMode::PerspectiveQuad)
		return;
	auto clear = [this](std::string message) {
		quad.Clear();
		source.reset();
		reachable.reset();
		feasible = false;
		off_frame = false;
		edge_anchor = perspective::PerspectiveEdgeAnchor::None;
		diagnostic = std::move(message);
	};
	if (!file || !context) {
		clear(_("Perspective Quad requires a valid video coordinate system."));
		return;
	}
	if (!line) {
		clear(_("Perspective Quad requires an active subtitle line on this frame."));
		return;
	}
	bool const same_source = source &&
							 source->fingerprint.file_identity == reinterpret_cast<std::uintptr_t>(file) &&
							 source->fingerprint.line_identity == reinterpret_cast<std::uintptr_t>(line) &&
							 source->fingerprint.line.id == line->Id;
	if (line->Comment) {
		if (same_source) {
			off_frame = true;
			feasible = false;
			reachable.reset();
			diagnostic = _("The active subtitle line is not displayed on this frame; the Perspective target is kept.");
		}
		else
			clear(_("Perspective Quad requires an active subtitle line on this frame."));
		return;
	}
	auto const captured = perspective::CapturePerspectiveSource(*file, *line, *context, &MeasureAssText);
	if (!captured) {
		if (same_source && captured.error == perspective::PerspectivePlanError::StateEvaluationFailed &&
			captured.state_error == perspective::AssStateError::InvalidCaptureTime) {
			off_frame = true;
			feasible = false;
			reachable.reset();
			diagnostic = _("The active subtitle line is not displayed on this frame; the Perspective target is kept.");
			return;
		}
		clear(visual_measure::DescribePerspectiveFailure(captured));
		return;
	}
	bool const editable = captured.source->apply_blocker == perspective::AssApplyBlocker::None;
	auto const error = preserve_target && same_source && !accept_current
						   ? quad.RefreshCurrent(captured.source->current_quad, editable)
						   : quad.Bind(captured.source->current_quad, editable, (accept_current || !editable) && captured.source->current_quad.has_value());
	if (error != perspective::PerspectiveQuadEditError::None)
		throw std::logic_error("Could not bind captured Perspective geometry");
	if (!same_source || !preserve_target)
		edge_anchor = perspective::PerspectiveEdgeAnchor::None;
	source = *captured.source;
	off_frame = false;
	diagnostic = editable ? std::string{} : visual_measure::LocalizedAssApplyBlocker(source->apply_blocker);
	Solve();
}

void VideoMeasure::ResetVideo() {
	Cancel();
	guides.ResetForVideoChange();
	quad.Clear();
	source.reset();
	apply_context.reset();
	reachable.reset();
	creation.reset();
	edge_anchor = perspective::PerspectiveEdgeAnchor::None;
	diagnostic.clear();
	feedback.clear();
	feasible = false;
	off_frame = false;
}

bool VideoMeasure::IsInteracting() const {
	return guide_gesture != GuideGesture::None || creation.has_value() || quad.IsGestureActive();
}

bool VideoMeasure::Cancel() {
	bool const interacting = IsInteracting();
	if (original_guide)
		guides.Update(original_guide->id, *original_guide);
	original_guide.reset();
	guide_preview.reset();
	guide_gesture = GuideGesture::None;
	if (quad.IsGestureActive() && quad.CancelGesture() != perspective::PerspectiveQuadEditError::None)
		throw std::logic_error("Could not restore Perspective gesture");
	creation.reset();
	if (interacting)
		Solve();
	return interacting;
}

bool VideoMeasure::CanAction(MeasureAction action) const {
	if (!active)
		return false;
	if (mode == MeasureMode::Segment) {
		if (action == MeasureAction::ClearGuides)
			return true;
		return action == MeasureAction::DeleteGuide && guides.CaptureView().selected_id.has_value();
	}
	switch (action) {
		case MeasureAction::UseCurrent: return !off_frame && !IsInteracting() && quad.CanInitializeFromCurrent();
		case MeasureAction::FitText:
		case MeasureAction::BestFit: return true;
		case MeasureAction::FaxFrzOnly: return !best_fit;
		case MeasureAction::Apply: return !off_frame && !IsInteracting() && source && quad.IsEditable() &&
										  quad.HasTarget() && quad.IsModified() && quad.Validation() && *quad.Validation() && feasible;
		case MeasureAction::ClearTarget: return !off_frame && !IsInteracting() && quad.IsEditable() && quad.HasTarget();
		default: return false;
	}
}

bool VideoMeasure::ActionChecked(MeasureAction action) const {
	switch (action) {
		case MeasureAction::FitText: return fit_text;
		case MeasureAction::BestFit: return best_fit;
		case MeasureAction::FaxFrzOnly: return fax_frz_only;
		default: return false;
	}
}

void VideoMeasure::Action(MeasureAction action) {
	if (!CanAction(action))
		return;
	if (action == MeasureAction::Apply)
		throw std::logic_error("Perspective Apply requires a document transaction");
	feedback.clear();
	if (action == MeasureAction::ClearGuides) {
		Cancel();
		guides.Clear();
		return;
	}
	if (action == MeasureAction::DeleteGuide) {
		auto const id = *guides.CaptureView().selected_id;
		Cancel();
		guides.Remove(id);
		return;
	}
	if (action == MeasureAction::FitText || action == MeasureAction::BestFit || action == MeasureAction::FaxFrzOnly) {
		auto const key = action == MeasureAction::FitText ? "Tool/Visual/Perspective/Fit Text" : action == MeasureAction::BestFit ? "Tool/Visual/Perspective/Best Fit"
																																  : "Tool/Visual/Perspective/Fax Frz Only";
		OPT_SET(key)->SetBool(!ActionChecked(action));
		RefreshOptions();
		return;
	}
	auto const error = action == MeasureAction::UseCurrent ? quad.UseCurrent() : quad.DropTarget();
	if (error != perspective::PerspectiveQuadEditError::None)
		throw std::logic_error("An enabled Perspective action was rejected");
	diagnostic.clear();
	Solve();
}

bool VideoMeasure::CanNudge() const {
	return active && mode == MeasureMode::PerspectiveQuad && !off_frame && !IsInteracting() &&
		   quad.IsEditable() && quad.HasTarget();
}

void VideoMeasure::Nudge(Vector2D direction, double step) {
	if (!CanNudge())
		return;
	feedback.clear();
	auto moved = *quad.Target();
	for (auto& point : moved) {
		point.x += direction.X() * step;
		point.y += direction.Y() * step;
	}
	auto const error = quad.ReplaceTarget(moved);
	diagnostic_from_solver = false;
	diagnostic = error == perspective::PerspectiveQuadEditError::None ? std::string{} : visual_measure::LocalizedQuadEditError(error);
	Solve();
}

perspective::PerspectivePlanResult VideoMeasure::Plan(AssFile const& file) const {
	if (!CanAction(MeasureAction::Apply) || !apply_context)
		throw std::logic_error("Perspective Apply requires a ready target");
	return perspective::BuildPerspectiveMutationPlan(file, *apply_context, *source, *quad.Target(), visual_measure::PerspectiveMaxError, &MeasureAssText,
													 fit_text ? perspective::PerspectiveScalePolicy::Fit : perspective::PerspectiveScalePolicy::Preserve,
													 fax_frz_only ? perspective::PerspectiveRepresentationPolicy::FaxFrzOnly : perspective::PerspectiveRepresentationPolicy::Automatic,
													 decimal_places, edge_anchor, shape_tolerance, best_fit);
}

void VideoMeasure::ReportPlan(perspective::PerspectivePlanResult const& result) {
	if (result.error == perspective::PerspectivePlanError::NoChange) {
		feedback = visual_measure::DescribePerspectiveFailure(result);
		diagnostic.clear();
		diagnostic_from_solver = false;
		return;
	}
	diagnostic = result ? std::string{} : visual_measure::DescribePerspectiveFailure(result);
	diagnostic_from_solver = result.error == perspective::PerspectivePlanError::SolverFailed ||
							 result.error == perspective::PerspectivePlanError::ResidualExceeded;
}

void VideoMeasure::UpdatePointer(visual_edit::PointerInput const& input, VisualGuideViewport const& viewport) {
	auto const point = CanvasToVisualGuide(input.position, viewport);
	if (!point)
		return;
	if (mode == MeasureMode::Segment) {
		auto const clamped = ClampVisualGuidePointToScript(*point, viewport);
		if (guide_gesture == GuideGesture::Create) {
			guide_preview->second = SnapVisualGuideMeasurementPoint(guide_preview->first, clamped, input.shift);
			return;
		}
		if (!original_guide)
			return;
		auto const action = guide_gesture == GuideGesture::FirstEndpoint ? VisualGuideDragAction::MoveFirstEndpoint : guide_gesture == GuideGesture::SecondEndpoint ? VisualGuideDragAction::MoveSecondEndpoint
																																									: VisualGuideDragAction::MoveGuide;
		guides.Update(original_guide->id, ApplyVisualGuideDrag(*original_guide, action, guide_start, clamped, input.shift, viewport));
		return;
	}
	perspective::Vec2 const script_point{.x = point->x, .y = point->y};
	if (quad.IsGestureActive()) {
		auto const error = quad.UpdateGesture(script_point, {.axis_locked = input.shift, .symmetric = input.control});
		diagnostic_from_solver = false;
		diagnostic = error == perspective::PerspectiveQuadEditError::None ? std::string{} : visual_measure::LocalizedQuadEditError(error);
		Solve();
	}
	else if (creation)
		creation->preview = perspective::PerspectiveQuadFromOppositeCorners(creation->anchor, script_point,
																			source ? perspective::PerspectiveFirstEdgeDirection(*source) : std::optional<perspective::Vec2>{});
}

void VideoMeasure::EndPointer(Vector2D position, VisualGuideViewport const& viewport) {
	if (mode == MeasureMode::Segment) {
		if (guide_gesture == GuideGesture::Create && guide_preview &&
			(VisualGuideToCanvas(guide_preview->first, viewport) - VisualGuideToCanvas(guide_preview->second, viewport)).SquareLen() > 25.0f) {
			auto guide = *guide_preview;
			guide.id.clear();
			if (auto id = guides.Add(std::move(guide)))
				guides.Select(*id);
			else
				diagnostic = agi::format(_("A maximum of %d visual guides is allowed.").c_str(), VisualGuideController::MaximumGuideCount);
		}
		guide_gesture = GuideGesture::None;
		guide_preview.reset();
		original_guide.reset();
		return;
	}
	if (quad.IsGestureActive()) {
		if (quad.FinishGesture() != perspective::PerspectiveQuadEditError::None)
			throw std::logic_error("Could not finish Perspective gesture");
	}
	else if (creation && perspective::IsPerspectiveQuadCreationDrag(
							 {.x = creation->canvas_anchor.X(), .y = creation->canvas_anchor.Y()}, {.x = position.X(), .y = position.Y()}, 5.0)) {
		auto const validation = perspective::ValidateQuad(creation->preview);
		diagnostic_from_solver = false;
		if (!validation)
			diagnostic = visual_measure::LocalizedGeometryError(validation.error);
		else {
			auto const error = quad.ReplaceTarget(creation->preview);
			if (error != perspective::PerspectiveQuadEditError::None)
				diagnostic = visual_measure::LocalizedQuadEditError(error);
		}
	}
	creation.reset();
	Solve();
}

VideoMeasureSnapshot VideoMeasure::Snapshot() const {
	return {.mode = mode, .guides = guides.CaptureSnapshot(), .guide_preview = guide_preview, .current_quad = quad.Current(), .target_quad = creation ? std::optional<perspective::Quad>(creation->preview) : quad.Target(), .reachable_quad = reachable, .edge_anchor = edge_anchor, .interacting = IsInteracting(), .editable = quad.IsEditable() && !off_frame, .apply_enabled = CanAction(MeasureAction::Apply), .fit_text = fit_text, .best_fit = best_fit, .fax_frz_only = fax_frz_only, .diagnostic = quad.Validation() && !*quad.Validation() ? visual_measure::LocalizedGeometryError(quad.Validation()->error) : diagnostic, .feedback = feedback};
}

}
