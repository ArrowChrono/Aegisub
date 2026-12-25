#pragma once

#include "perspective_apply_plan.h"
#include "geometry/perspective_quad_edit_state.h"

namespace aegisub::plane_edit {

[[nodiscard]] std::string LocalizedGeometryError(perspective::GeometryError error);
[[nodiscard]] std::string LocalizedAssApplyBlocker(perspective::AssApplyBlocker blocker);
[[nodiscard]] std::string LocalizedQuadEditError(perspective::PerspectiveQuadEditError error);
[[nodiscard]] std::string LocalizedPlanError(perspective::PerspectivePlanError error);
[[nodiscard]] std::string DescribePerspectiveFailure(perspective::PerspectivePlanDiagnostic const& diagnostic);
[[nodiscard]] double DrawnDeviation(perspective::PerspectiveMutationPlan const& plan,
									perspective::Quad const& drawn_target, perspective::PerspectiveApplyContext const& context);
[[nodiscard]] std::string DescribePerspectiveApplySuccess(
	perspective::PerspectiveMutationPlan const& plan, perspective::Quad const& drawn_target,
	perspective::PerspectiveApplyContext const& context);
[[nodiscard]] std::string UnreachableTargetDiagnostic(
	perspective::NoFeasibleReason reason,
	std::optional<perspective::NoFeasibleMetrics> const& metrics, int decimal_places);
[[nodiscard]] perspective::PerspectiveEdgeAnchor EdgeAnchorForHandle(perspective::PerspectiveQuadHandle handle);
[[nodiscard]] std::string DescribeEdgeAnchor(perspective::PerspectiveEdgeAnchor anchor);

}
