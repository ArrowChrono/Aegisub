#pragma once

#include "perspective_apply_plan.h"
#include "geometry/perspective_quad_edit_state.h"

namespace aegisub::motion_track {
struct MotionTrackSnapshot;
struct ApplyDiagnostic;
}

namespace aegisub::plane_edit {

[[nodiscard]] std::string DescribeApplyFailure(motion_track::ApplyDiagnostic const& diagnostic, ass::GeometryIssue const *issue = nullptr);
[[nodiscard]] std::string DescribeTrackingStop(motion_track::MotionTrackSnapshot const& run);

[[nodiscard]] std::string LocalizedGeometryError(perspective::GeometryError error);
[[nodiscard]] std::string LocalizedAssApplyBlocker(perspective::AssApplyBlocker blocker);
[[nodiscard]] std::string LocalizedQuadEditError(perspective::PerspectiveQuadEditError error);
[[nodiscard]] std::string LocalizedPlanError(perspective::PerspectivePlanError error);
[[nodiscard]] std::string DescribePerspectiveFailure(perspective::PerspectivePlanDiagnostic const& diagnostic);
[[nodiscard]] std::string DescribePerspectiveFit(perspective::PerspectiveMutationPlan const& plan,
	perspective::Quad const& drawn_target);
[[nodiscard]] std::string UnreachableTargetDiagnostic(
	perspective::NoFeasibleReason reason,
	std::optional<perspective::NoFeasibleMetrics> const& metrics, int decimal_places);
[[nodiscard]] perspective::PerspectiveEdgeAnchor EdgeAnchorForHandle(perspective::PerspectiveQuadHandle handle);
[[nodiscard]] std::string DescribeEdgeAnchor(perspective::PerspectiveEdgeAnchor anchor);

}
