#pragma once

#include "visual_tool.h"
#include "visual_tool_motion_track_shared.h"

#include <memory>

class wxMouseEvent;
class wxKeyEvent;
class VideoDisplay;

class VisualToolMotionTrack final : public VisualToolBase {
	agi::Context *context;
	aegisub::visual_motion_track::RoiController roi_controller;

	[[nodiscard]] aegisub::visual_motion_track::OverlaySnapshot CaptureOverlay() const;
	void PushRoi(aegisub::visual_motion_track::RoiEdit const& edit);
	void EndRoiDrag();
	void OnMouseCaptureLost(wxMouseCaptureLostEvent& event) override;

	public:
	VisualToolMotionTrack(VideoDisplay *parent, agi::Context *context);
	void OnMouseEvent(wxMouseEvent& event) override;
	bool OnKeyDown(wxKeyEvent&) override { return false; }
	void DrawOverlay(VideoOverlayDrawContext& context) override;
};
