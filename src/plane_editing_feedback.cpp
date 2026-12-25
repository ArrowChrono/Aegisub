#include "plane_editing_feedback.h"

#include "translation_service.h"

#include <libaegisub/format.h>

#include <algorithm>
#include <cmath>

namespace aegisub::plane_edit {

std::string LocalizedGeometryError(perspective::GeometryError error) {
	using perspective::GeometryError;
	switch (error) {
		case GeometryError::None: return {};
		case GeometryError::NonFinite:
			return _("coordinate is not finite");
		case GeometryError::CoordinateOutOfRange:
			return _("coordinate exceeds the supported range");
		case GeometryError::DuplicatePoint:
			return _("quad contains duplicate points");
		case GeometryError::EdgeTooShort:
			return _("quad edge is too short");
		case GeometryError::AreaTooSmall:
			return _("quad area is too small");
		case GeometryError::SelfIntersecting:
			return _("quad is self-intersecting");
		case GeometryError::WrongWinding:
			return _("quad winding must be TL, TR, BR, BL");
		case GeometryError::NonConvex:
			return _("quad must be strictly convex");
		case GeometryError::InvalidDomain:
			return _("geometry domain is invalid");
		case GeometryError::SingularHomography:
			return _("homography is singular");
		case GeometryError::ProjectionDomain:
			return _("projection denominator crosses or approaches zero");
	}
	return _("unknown geometry error");
}

std::string LocalizedAssStateError(perspective::AssStateError error) {
	using perspective::AssStateError;
	switch (error) {
		case AssStateError::None: return {};
		case AssStateError::InvalidPlayResolution:
			return _("Perspective PlayRes is invalid");
		case AssStateError::MissingEventStyle:
			return _("the dialogue event style cannot be resolved");
		case AssStateError::MissingResetStyle:
			return _("a Perspective-relevant reset style cannot be resolved");
		case AssStateError::InvalidCaptureTime:
			return _("the capture time is outside the dialogue event");
		case AssStateError::InvalidGeometryParameter:
			return _("a Perspective geometry override is invalid");
		case AssStateError::InvalidAlignment:
			return _("the effective ASS alignment is invalid");
		case AssStateError::NonFiniteStyle:
			return _("the effective ASS style contains invalid geometry");
		case AssStateError::MixedGeometryRuns:
			return _("the dialogue has mixed Perspective geometry runs");
	}
	return _("unknown Perspective ASS state error");
}

std::string LocalizedAssApplyBlocker(perspective::AssApplyBlocker blocker) {
	using perspective::AssApplyBlocker;
	switch (blocker) {
		case AssApplyBlocker::None: return {};
		case AssApplyBlocker::UnsupportedMove:
			return _("Perspective Apply does not support \\move");
		case AssApplyBlocker::UnsupportedGeometryAnimation:
			return _("Perspective Apply does not support animated geometry");
		case AssApplyBlocker::RecoveredGeometry:
			return _("Normalize noncanonical geometry parameters before applying Perspective.");
		case AssApplyBlocker::UnsupportedNamedReset:
			return _("Perspective Apply does not support named style resets");
	}
	return _("unknown Perspective Apply blocker");
}

std::string LocalizedAssBoundsError(
	perspective::AssBoundsError error,
	std::string const& font = {}) {
	using perspective::AssBoundsError;
	switch (error) {
		case AssBoundsError::None: return {};
		case AssBoundsError::InvalidInput:
			return _("Perspective ASS bounds input is incomplete");
		case AssBoundsError::EmptyGeometry:
			return _("the dialogue has no visible geometry");
		case AssBoundsError::FontUnavailable:
			return font.empty()
					   ? _("renderer-compatible text font bounds are unavailable")
					   : agi::format(_("renderer-compatible bounds are unavailable for the font %s").c_str(), font);
		case AssBoundsError::UnsupportedAutomaticWrap:
			return _("automatic text wrapping does not have stable Perspective base bounds; use explicit line breaks or \\q2");
		case AssBoundsError::MixedGeometryRuns:
			return _("mixed text and drawing runs do not have stable base bounds");
		case AssBoundsError::UnsupportedDrawingLayout:
			return _("multiple ASS drawing runs require unsupported glyph layout");
		case AssBoundsError::UnsupportedDrawingCommand:
			return _("ASS B-spline drawing metrics are not supported");
		case AssBoundsError::DrawingStateMismatch:
			return _("the parsed drawing runs do not match the evaluated ASS state");
		case AssBoundsError::InvalidDrawingSyntax:
			return _("the ASS drawing contains invalid syntax");
		case AssBoundsError::InvalidDrawingGeometry:
			return _("the ASS drawing does not produce measurable geometry");
		case AssBoundsError::InvalidDrawingBounds:
			return _("the ASS drawing bounds are degenerate or outside the supported range");
	}
	return _("unknown Perspective ASS bounds error");
}

std::string LocalizedForwardError(perspective::ForwardError error) {
	using perspective::ForwardError;
	switch (error) {
		case ForwardError::None: return {};
		case ForwardError::UnsupportedMixedBounds:
			return _("mixed text and drawing runs do not have a stable base bounds");
		case ForwardError::UnsupportedDynamicBounds:
			return _("dynamic geometry has no single base bounds");
		case ForwardError::UnsupportedFontBounds:
			return _("font metrics are unavailable for base bounds");
		case ForwardError::InvalidBounds:
			return _("base bounds are invalid");
		case ForwardError::InvalidResolution:
			return _("PlayRes/LayoutRes/video resolution is invalid");
		case ForwardError::InvalidEventTime:
			return _("event-relative evaluation time is invalid");
		case ForwardError::InvalidAlignment:
			return _("alignment must be in the range 1..9");
		case ForwardError::NonFiniteState:
			return _("evaluated ASS state is not finite");
		case ForwardError::TransformParameterOutOfRange:
			return _("transform parameter exceeds the supported range");
		case ForwardError::DegenerateScale:
			return _("scale must not be zero");
		case ForwardError::MirroredTransform:
			return _("mirrored transforms are not supported for ordered quads");
		case ForwardError::SingularTransform:
			return _("shear transform is singular");
		case ForwardError::ProjectionDomain:
			return _("perspective denominator crosses or approaches zero");
		case ForwardError::InvalidQuad:
			return _("forward transform produced an invalid quad");
		case ForwardError::SingularHomography:
			return _("forward homography is singular");
	}
	return _("unknown forward error");
}

std::string LocalizedSolverError(perspective::SolverError error) {
	using perspective::SolverError;
	switch (error) {
		case SolverError::None: return {};
		case SolverError::InvalidSource:
			return _("source Perspective state is invalid");
		case SolverError::InvalidTarget:
			return _("target Perspective quad is invalid");
		case SolverError::InvalidOutputMapping:
			return _("output coordinate mapping is invalid");
		case SolverError::InvalidErrorBudget:
			return _("Perspective error budget is invalid");
		case SolverError::NoFeasibleCandidate:
			return _("no quantized Perspective tag candidate meets the error budget");
	}
	return _("unknown Perspective solver error");
}

std::string LocalizedRewriteError(perspective::RewriteError error) {
	using perspective::RewriteError;
	switch (error) {
		case RewriteError::None: return {};
		case RewriteError::InvalidInput:
			return _("Perspective ASS rewrite input is invalid");
		case RewriteError::InvalidTarget:
			return _("Perspective ASS rewrite target is invalid");
		case RewriteError::UnsupportedMove:
			return _("Perspective ASS rewrite does not support \\move");
		case RewriteError::UnsupportedGeometryAnimation:
			return _("Perspective ASS rewrite does not support animated geometry");
		case RewriteError::UnsupportedNamedReset:
			return _("Perspective ASS rewrite does not support named style resets");
		case RewriteError::InvalidGeometryParameter:
			return _("Perspective ASS rewrite contains invalid geometry");
	}
	return _("unknown Perspective ASS rewrite error");
}

std::string LocalizedResidualError(perspective::ResidualError error) {
	using perspective::ResidualError;
	switch (error) {
		case ResidualError::None: return {};
		case ResidualError::InvalidCandidate:
			return _("candidate Perspective state is invalid");
		case ResidualError::InvalidTarget:
			return _("target Perspective quad is invalid");
		case ResidualError::InvalidOutputMapping:
			return _("output coordinate mapping is invalid");
		case ResidualError::ProjectionDomain:
			return _("Perspective residual sample is outside the projection domain");
	}
	return _("unknown Perspective residual error");
}

std::string LocalizedQuadEditError(perspective::PerspectiveQuadEditError error) {
	using perspective::PerspectiveQuadEditError;
	switch (error) {
		case PerspectiveQuadEditError::None: return {};
		case PerspectiveQuadEditError::NotBound:
			return _("The Perspective quad is not bound to a line.");
		case PerspectiveQuadEditError::NoTarget:
			return _("There is no Perspective target to edit.");
		case PerspectiveQuadEditError::NoCurrentQuad:
			return _("The line's current Perspective quad is unavailable.");
		case PerspectiveQuadEditError::ReadOnly:
			return _("The Perspective target is read-only.");
		case PerspectiveQuadEditError::InvalidSource:
			return _("The Perspective source geometry is invalid.");
		case PerspectiveQuadEditError::InvalidHandle:
			return _("That Perspective handle cannot be dragged.");
		case PerspectiveQuadEditError::GestureAlreadyActive:
			return _("Another Perspective drag is already in progress.");
		case PerspectiveQuadEditError::NoGesture:
			return _("No Perspective drag is in progress.");
		case PerspectiveQuadEditError::InvalidTolerance:
			return _("The Perspective hit tolerance is invalid.");
		case PerspectiveQuadEditError::NonFinitePointer:
			return _("The pointer position is outside the coordinate range.");
		case PerspectiveQuadEditError::CoordinateOutOfRange:
			return _("The Perspective quad would leave the coordinate range.");
	}
	return _("unknown Perspective quad edit error");
}

perspective::PerspectiveEdgeAnchor EdgeAnchorForHandle(
	perspective::PerspectiveQuadHandle handle) {
	using perspective::PerspectiveEdgeAnchor;
	using perspective::PerspectiveQuadHandle;
	switch (handle) {
		case PerspectiveQuadHandle::EdgeTop: return PerspectiveEdgeAnchor::Top;
		case PerspectiveQuadHandle::EdgeRight: return PerspectiveEdgeAnchor::Right;
		case PerspectiveQuadHandle::EdgeBottom: return PerspectiveEdgeAnchor::Bottom;
		case PerspectiveQuadHandle::EdgeLeft: return PerspectiveEdgeAnchor::Left;
		default: return PerspectiveEdgeAnchor::None;
	}
}

std::string DescribeEdgeAnchor(perspective::PerspectiveEdgeAnchor anchor) {
	using perspective::PerspectiveEdgeAnchor;
	switch (anchor) {
		case PerspectiveEdgeAnchor::None:
			return _(
				"No Perspective edge is held; opposite edges are averaged. "
				"Alt+click an edge to hold it.");
		case PerspectiveEdgeAnchor::Top:
			return _("Holding the top edge; the bottom edge absorbs the difference.");
		case PerspectiveEdgeAnchor::Right:
			return _("Holding the right edge; the left edge absorbs the difference.");
		case PerspectiveEdgeAnchor::Bottom:
			return _("Holding the bottom edge; the top edge absorbs the difference.");
		case PerspectiveEdgeAnchor::Left:
			return _("Holding the left edge; the right edge absorbs the difference.");
	}
	return {};
}

std::string LocalizedPlanError(perspective::PerspectivePlanError error) {
	using perspective::PerspectivePlanError;
	switch (error) {
		case PerspectivePlanError::None: return {};
		case PerspectivePlanError::InvalidInput:
			return _("Perspective plan input is incomplete");
		case PerspectivePlanError::InvalidContext:
			return _("Perspective capture context is invalid");
		case PerspectivePlanError::SourceNotInFile:
			return _("Perspective source is not a live event in this file");
		case PerspectivePlanError::SourceNotFound:
			return _("Perspective source event no longer exists");
		case PerspectivePlanError::DuplicateSourceId:
			return _("Perspective source event Id is not unique");
		case PerspectivePlanError::StaleSource:
			return _("Perspective source or capture context changed");
		case PerspectivePlanError::InvalidTarget:
			return _("Perspective target quad is invalid");
		case PerspectivePlanError::InvalidErrorBudget:
			return _("Perspective output error budget is invalid");
		case PerspectivePlanError::StateEvaluationFailed:
			return _("Perspective source state could not be evaluated");
		case PerspectivePlanError::ApplyBlocked:
			return _("Perspective Apply is blocked for this source");
		case PerspectivePlanError::BoundsEvaluationFailed:
			return _("Perspective source bounds could not be evaluated");
		case PerspectivePlanError::ForwardEvaluationFailed:
			return _("Perspective source transform could not be evaluated");
		case PerspectivePlanError::SolverFailed:
			return _("Perspective tags could not represent the target");
		case PerspectivePlanError::RewriteFailed:
			return _("Perspective tags could not be rewritten");
		case PerspectivePlanError::NoChange:
			return _("Perspective target requires no ASS change");
		case PerspectivePlanError::StagedStateEvaluationFailed:
			return _("rewritten Perspective state could not be evaluated");
		case PerspectivePlanError::StagedApplyBlocked:
			return _("rewritten Perspective state is not applyable");
		case PerspectivePlanError::StagedScaleMismatch:
			return _("rewritten Perspective state changed the preserved text scale");
		case PerspectivePlanError::StagedRepresentationMismatch:
			return _("rewritten Perspective state violates the selected representation policy");
		case PerspectivePlanError::StagedBoundsEvaluationFailed:
			return _("rewritten Perspective bounds could not be evaluated");
		case PerspectivePlanError::StagedBoundsMismatch:
			return _("rewritten Perspective source bounds changed");
		case PerspectivePlanError::StagedForwardEvaluationFailed:
			return _("rewritten Perspective transform could not be evaluated");
		case PerspectivePlanError::ResidualFailed:
			return _("rewritten Perspective residual could not be measured");
		case PerspectivePlanError::ResidualExceeded:
			return _("rewritten Perspective output exceeds the error budget");
	}
	return _("unknown Perspective mutation plan error");
}

std::string DescribePerspectiveFailure(
	perspective::PerspectivePlanDiagnostic const& diagnostic) {
	using perspective::PerspectivePlanError;
	switch (diagnostic.error) {
		case PerspectivePlanError::InvalidTarget:
			return LocalizedGeometryError(diagnostic.geometry_error);
		case PerspectivePlanError::StateEvaluationFailed:
		case PerspectivePlanError::StagedStateEvaluationFailed:
			return LocalizedAssStateError(diagnostic.state_error);
		case PerspectivePlanError::ApplyBlocked:
		case PerspectivePlanError::StagedApplyBlocked:
			return LocalizedAssApplyBlocker(diagnostic.apply_blocker);
		case PerspectivePlanError::BoundsEvaluationFailed:
		case PerspectivePlanError::StagedBoundsEvaluationFailed:
			return LocalizedAssBoundsError(
				diagnostic.bounds_error, diagnostic.bounds_font);
		case PerspectivePlanError::ForwardEvaluationFailed:
		case PerspectivePlanError::StagedForwardEvaluationFailed:
			return LocalizedForwardError(diagnostic.forward_error);
		case PerspectivePlanError::SolverFailed:
			return LocalizedSolverError(diagnostic.solver_error);
		case PerspectivePlanError::RewriteFailed:
			return LocalizedRewriteError(diagnostic.rewrite_error);
		case PerspectivePlanError::ResidualFailed:
			return LocalizedResidualError(diagnostic.residual_error);
		default:
			return LocalizedPlanError(diagnostic.error);
	}
}
double DrawnDeviation(perspective::PerspectiveMutationPlan const& plan,
					  perspective::Quad const& drawn_target, perspective::PerspectiveApplyContext const& context) {
	double drawn_deviation = 0.0;
	auto const& result = plan.ResultQuad();
	for (std::size_t index = 0; index < result.size(); ++index)
		drawn_deviation = std::max(drawn_deviation, std::hypot(
														(result[index].x - drawn_target[index].x) * context.output_mapping.scale_x,
														(result[index].y - drawn_target[index].y) * context.output_mapping.scale_y));
	return drawn_deviation;
}

std::string DescribePerspectiveApplySuccess(
	perspective::PerspectiveMutationPlan const& plan, perspective::Quad const& drawn_target,
	perspective::PerspectiveApplyContext const& context) {
	if (plan.Snapped())
		return agi::format(_("Perspective target applied, snapped %.2f px to the nearest shape "
							 "the tags can represent.")
							   .c_str(),
						   plan.MaxError());
	auto const drawn_deviation = DrawnDeviation(plan, drawn_target, context);
	auto const& result = plan.ResultQuad();
	if (drawn_deviation > perspective::PerspectiveMaxError) {
		auto const drawn_area = std::abs(perspective::SignedArea(drawn_target));
		auto const result_area = std::abs(perspective::SignedArea(result));
		if (drawn_area > 0.0 && result_area > 0.0) {
			auto const scale_percent = std::sqrt(result_area / drawn_area) * 100.0;
			if (std::abs(scale_percent - 100.0) > 1.0)
				return agi::format(_("Perspective target applied; the active policies rescale "
									 "it to %s%% of the drawn size, landing up to %s px away.")
									   .c_str(),
								   agi::format("%.2f", scale_percent), agi::format("%.2f", drawn_deviation));
		}
		return agi::format(_("Perspective target applied; the written shape sits up to %s px "
							 "from the drawn target.")
							   .c_str(),
						   agi::format("%.2f", drawn_deviation));
	}
	return _("Perspective target applied. Adjust or redraw the target to apply again.");
}

std::string UnreachableTargetDiagnostic(
	perspective::NoFeasibleReason reason,
	std::optional<perspective::NoFeasibleMetrics> const& metrics, int decimal_places) {
	bool const quotable = metrics && metrics->best_error > metrics->budget;
	switch (reason) {
		case perspective::NoFeasibleReason::RepresentationPolicy:
			return _("Shear and rotation alone cannot reach this target. Choose Automatic reduction under Tag policy.");
		case perspective::NoFeasibleReason::EdgeAnchor:
			return _("No candidate can hold the anchored edge where it was drawn "
					 "while reaching this target. Alt+click the anchored edge again "
					 "to release it, or adjust the target.");
		case perspective::NoFeasibleReason::ModelResidual:
			return _("No representable Perspective shape could be projected for "
					 "this target.");
		case perspective::NoFeasibleReason::Quantization:
			if (quotable)
				return agi::format(_("The tags can reach this shape, but not with only %d "
									 "decimal places: the written digits land %s px from the "
									 "shape they must reproduce, over a %s px budget. Raise "
									 "the Decimal Places option.")
									   .c_str(),
								   decimal_places, agi::format("%.2f", metrics->best_error),
								   agi::format("%.2f", metrics->budget));
			return _("The tags can reach this shape, but not enough decimal places "
					 "are allowed to write them down accurately. Raise the Decimal "
					 "Places option.");
		case perspective::NoFeasibleReason::None: break;
	}
	return _("No representable Perspective shape could be projected for this target.");
}

}
