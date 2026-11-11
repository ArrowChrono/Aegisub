#pragma once

#include "perspective_apply_plan.h"
#include "perspective_quad_edit_state.h"
#include "visual_edit_controller.h"
#include "visual_guide_controller.h"
#include "visual_guide_interaction.h"
#include "video_overlay_draw_context.h"

#include <memory>
#include <optional>
#include <string>
#include <functional>

class AssDialogue;
class AssFile;

namespace aegisub::gacui {

enum class MeasureMode { Segment,
						 PerspectiveQuad };
enum class MeasureAction { ClearGuides,
						   UseCurrent,
						   FitText,
						   BestFit,
						   FaxFrzOnly,
						   Apply,
						   ClearTarget,
						   DeleteGuide };

struct VideoMeasureSnapshot {
	MeasureMode mode = MeasureMode::Segment;
	VisualGuideSnapshot guides;
	std::optional<VisualGuide> guide_preview;
	std::optional<perspective::Quad> current_quad;
	std::optional<perspective::Quad> target_quad;
	std::optional<perspective::Quad> reachable_quad;
	perspective::PerspectiveEdgeAnchor edge_anchor = perspective::PerspectiveEdgeAnchor::None;
	bool interacting = false;
	bool editable = false;
	bool apply_enabled = false;
	bool fit_text = true;
	bool best_fit = false;
	bool fax_frz_only = false;
	std::string diagnostic;
	std::string feedback;
};

class VideoMeasure final {
	enum class GuideGesture { None,
							  Create,
							  FirstEndpoint,
							  SecondEndpoint,
							  Line };
	VisualGuideController guides;
	MeasureMode mode = MeasureMode::Segment;
	bool active = false;
	GuideGesture guide_gesture = GuideGesture::None;
	std::optional<VisualGuide> original_guide;
	std::optional<VisualGuide> guide_preview;
	VisualGuidePoint guide_start;
	perspective::PerspectiveQuadEditState quad;
	std::optional<perspective::PerspectiveSourceSnapshot> source;
	std::optional<perspective::PerspectiveApplyContext> apply_context;
	struct Creation {
		perspective::Vec2 anchor;
		Vector2D canvas_anchor;
		perspective::Quad preview;
	};
	std::optional<Creation> creation;
	perspective::PerspectiveEdgeAnchor edge_anchor = perspective::PerspectiveEdgeAnchor::None;
	std::optional<perspective::Quad> reachable;
	bool feasible = false;
	bool off_frame = false;
	bool fit_text = true;
	bool best_fit = false;
	bool fax_frz_only = false;
	int decimal_places = 4;
	double shape_tolerance = 0.1;
	std::string diagnostic;
	std::string feedback;
	bool diagnostic_from_solver = false;

	void Solve();
	void UpdatePointer(visual_edit::PointerInput const& input, VisualGuideViewport const& viewport);
	void EndPointer(Vector2D position, VisualGuideViewport const& viewport);

	public:
	void SetActive(bool value);
	void SetMode(MeasureMode value);
	[[nodiscard]] MeasureMode Mode() const { return mode; }
	void RefreshOptions();
	void Rebind(AssFile const *file, AssDialogue const *line,
				std::optional<perspective::PerspectiveApplyContext> context,
				bool preserve_target, bool accept_current = false);
	void ResetVideo();
	[[nodiscard]] bool IsInteracting() const;
	bool Cancel();
	[[nodiscard]] bool CanAction(MeasureAction action) const;
	[[nodiscard]] bool ActionChecked(MeasureAction action) const;
	void Action(MeasureAction action);
	[[nodiscard]] bool CanNudge() const;
	void Nudge(Vector2D direction, double step);
	[[nodiscard]] perspective::PerspectivePlanResult Plan(AssFile const& file) const;
	[[nodiscard]] std::optional<perspective::PerspectiveSourceSnapshot> const& Source() const { return source; }
	[[nodiscard]] std::optional<perspective::PerspectiveApplyContext> const& ApplyContext() const { return apply_context; }
	void ReportPlan(perspective::PerspectivePlanResult const& result);
	void SetFeedback(std::string message) { feedback = std::move(message); }
	[[nodiscard]] visual_edit::CaptureAction Pointer(
		visual_edit::PointerInput const& input, VisualGuideViewport const& viewport,
		VisualToolRenderSnapshot const *drawn);
	[[nodiscard]] std::shared_ptr<const VisualToolRenderSnapshot> Compose(
		std::shared_ptr<const VisualToolRenderSnapshot> tool,
		std::shared_ptr<const VisualToolRenderContext> context,
		VisualGuideViewport const& viewport, Vector2D canvas_size,
		std::function<VideoOverlayTextExtent(std::string const&, VideoOverlayTextStyle const&)> const& measure_text,
		bool active_overlay_visible) const;
	[[nodiscard]] static bool ActiveOverlayVisible(VisualToolRenderSnapshot const *snapshot);
	[[nodiscard]] static VisualToolRenderSnapshot const *Unwrap(VisualToolRenderSnapshot const *snapshot);
	[[nodiscard]] VideoMeasureSnapshot Snapshot() const;
	[[nodiscard]] VisualGuideSnapshot GuideSnapshot() const { return guides.CaptureSnapshot(); }
};

}
