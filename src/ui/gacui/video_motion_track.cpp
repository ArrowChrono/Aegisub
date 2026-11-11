#include "video_motion_track.h"

#include <utility>

namespace aegisub::gacui {

class MotionRenderSnapshot final : public VisualToolRenderSnapshot {
	public:
	visual_motion_track::OverlaySnapshot const state;
	visual_motion_track::OverlayStyle const style;

	MotionRenderSnapshot(std::shared_ptr<const VisualToolRenderContext> context,
						 visual_motion_track::OverlaySnapshot state,
						 visual_motion_track::OverlayStyle style)
		: VisualToolRenderSnapshot(std::move(context)), state(std::move(state)), style(style) {}

	void Draw(VideoOverlayDrawContext& target) const override {
		visual_motion_track::DrawOverlay(target, state, style);
	}
};

std::shared_ptr<const VisualToolRenderSnapshot> VideoMotionTrack::Capture(
	std::shared_ptr<const VisualToolRenderContext> context,
	visual_motion_track::OverlaySnapshot state,
	visual_motion_track::OverlayStyle style) const {
	state.editing_pose = controller.CapturedPose();
	return std::make_shared<MotionRenderSnapshot>(std::move(context), std::move(state), style);
}

visual_motion_track::InteractionResult VideoMotionTrack::Pointer(
	visual_edit::PointerPhase phase, Vector2D point,
	VisualToolRenderSnapshot const *displayed) {
	auto const *snapshot = dynamic_cast<MotionRenderSnapshot const *>(displayed);
	if (!snapshot)
		return {};
	switch (phase) {
		case visual_edit::PointerPhase::Press: return controller.Press(snapshot->state, point);
		case visual_edit::PointerPhase::Move: return controller.Move(snapshot->state, point);
		case visual_edit::PointerPhase::Release: return controller.Release(snapshot->state, point);
		default: return {};
	}
}

void VideoMotionTrack::Finish() {
	controller.CaptureLost();
}

}
