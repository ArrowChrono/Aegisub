#pragma once

#include "visual_guide_controller.h"
#include "visual_tool.h"

#include <memory>
#include <optional>
#include <string>

class VideoOverlayDrawContext;
class wxCommandEvent;
class wxKeyEvent;
class wxMouseCaptureLostEvent;
class wxMouseEvent;
class wxToolBar;

class VisualToolMeasure final : public VisualToolBase {
	enum class Interaction {
		None,
		CreatingMeasurement,
		DraggingFirstEndpoint,
		DraggingSecondEndpoint,
		DraggingLine,
	};
	std::shared_ptr<VisualGuideController> controller;
	wxToolBar *toolbar = nullptr;
	Interaction interaction = Interaction::None;
	std::optional<std::string> editing_id;
	std::optional<VisualGuide> original_guide;
	std::optional<VisualGuide> preview_guide;
	VisualGuidePoint drag_start_point;
	int clear_button = wxID_NONE;

	[[nodiscard]] std::optional<VisualGuidePoint> CurrentGuidePoint(bool clamp) const;
	[[nodiscard]] bool IsInsideVideoViewport(Vector2D point) const;

	void BeginInteraction(wxMouseEvent& event);
	void UpdateInteraction();
	void FinishInteraction();
	void CancelInteraction(bool render = true);
	void DrawHandles(VideoOverlayDrawContext& context, VisualGuide const& guide);
	void OnSubTool(wxCommandEvent& event);
	void OnFileChanged() override;
	void OnFrameChanged() override;
	void OnLineChanged() override;
	void OnCoordinateSystemsChanged() override;
	void OnDisplayAreaChanged() override;
	void OnMouseCaptureLost(wxMouseCaptureLostEvent& event) override;

public:
	VisualToolMeasure(VideoDisplay *parent, agi::Context *context);
	~VisualToolMeasure() override;

	void OnMouseEvent(wxMouseEvent& event) override;
	bool OnKeyDown(wxKeyEvent& event) override;
	void DrawOverlay(VideoOverlayDrawContext& context) override;
	void SetToolbar(wxToolBar *toolbar) override;
	/// Removes the selected measurement guide; false when nothing was removed.
	bool RemoveSelectedGuide();
};
