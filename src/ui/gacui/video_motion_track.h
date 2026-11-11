#pragma once

#include "visual_edit_controller.h"
#include "visual_tool_motion_track_shared.h"
#include "visual_tool_render_snapshot.h"

#include <memory>

namespace aegisub::gacui {

class VideoMotionTrack final {
	visual_motion_track::RoiController controller;

	public:
	[[nodiscard]] std::shared_ptr<const VisualToolRenderSnapshot> Capture(
		std::shared_ptr<const VisualToolRenderContext> context,
		visual_motion_track::OverlaySnapshot state,
		visual_motion_track::OverlayStyle style) const;
	[[nodiscard]] visual_motion_track::InteractionResult Pointer(
		visual_edit::PointerPhase phase, Vector2D point,
		VisualToolRenderSnapshot const *displayed);
	void Finish();
	[[nodiscard]] bool IsInteracting() const { return controller.Active(); }
};

}
