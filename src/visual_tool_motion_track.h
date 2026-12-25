#pragma once

#include "visual_tool.h"
#include "perspective_apply_plan.h"
#include "perf_trace.h"
#include "geometry/perspective_quad_edit_state.h"
#include "visual_tool_motion_track_shared.h"

#include <memory>

class VideoColorZoomPreview;
class wxMouseEvent;
class wxKeyEvent;
class VideoDisplay;
class PlaneEditingSession;
class wxButton;
class wxPanel;
class wxStaticText;
class wxComboBox;

class VisualToolMotionTrack final : public VisualToolBase {
	agi::Context *context;
	PlaneEditingSession *editor;
	wxPanel *bar = nullptr;
	wxComboBox *binding = nullptr;
	wxButton *restore = nullptr;
	bool StaticMode() const;
	void ChangeBinding();
	void RestoreTracking();
	wxComboBox *model = nullptr;
	wxComboBox *direction = nullptr;
	wxButton *analyze = nullptr;
	wxButton *apply = nullptr;
	wxButton *mode = nullptr;
	wxButton *previous = nullptr;
	wxButton *next = nullptr;
	wxButton *reset = nullptr;
	wxButton *repair = nullptr;
	wxButton *undo = nullptr;
	wxButton *more = nullptr;
	double agreement = 1.0;
	void ShowActions();
	std::optional<aegisub::motion_track::FrameInterval> interval;
	void SelectInterval();
	wxButton *lock = nullptr;
	bool locked = false;
	aegisub::visual_motion_track::EditPose view;
	bool editing_text = true;
	void SelectText(bool text);
	void ResetLayout();
	void UndoRepair();
	void ToggleLock();
	void UpdateSettings();
	void StaticMouse(wxMouseEvent& event);
	bool StaticKey(wxKeyEvent& event);
	bool ShouldRefreshOnAnyExternalCommit() const override { return true; }
	enum class PerspectiveRebindMode {
		PreserveTarget,
		AcceptCurrent,
	};

	// The anchor, its canvas-space twin (for click-vs-drag) and the preview
	// quad are one gesture: they always appear and disappear together.
	struct PerspectiveCreationGesture {
		perspective::Vec2 anchor;
		Vector2D canvas_anchor;
		perspective::Quad preview;
	};
	std::optional<PerspectiveCreationGesture> perspective_creation;
	std::string perspective_diagnostic;
	bool perspective_diagnostic_depends_on_solver_options = false;
	bool fit_text_to_target;
	bool best_fit;
	bool fax_frz_only;
	int perspective_decimal_places;
	double perspective_shape_tolerance;
	// Which drawn edge the user has marked as trustworthy, if any. Alt+click on
	// an edge midpoint toggles it. Per-binding rather than persistent: it
	// describes this particular quad against this particular frame.
	perspective::PerspectiveEdgeAnchor perspective_edge_anchor =
		perspective::PerspectiveEdgeAnchor::None;
	std::shared_ptr<void> preview_lifetime = std::make_shared<char>();
	unsigned long long preview_revision = 0;
	bool preview_running = false;
	std::optional<perf_trace::VideoUiDurationScope> handle_latency;
	std::optional<perf_trace::VideoUiDurationScope> release_latency;
	int coalesced_inputs = 0;
	std::optional<perspective::PerspectiveMutationPlan> perspective_plan;
	// Stage the last infeasible solve died at, as classified by the solver
	// itself rather than guessed from the option flags. Recorded regardless of
	// which slot owns the diagnostic, so both the live preview and a failed
	// Apply can phrase the message against the option that would help.
	perspective::NoFeasibleReason perspective_no_feasible_reason =
		perspective::NoFeasibleReason::None;
	// The closest rejected candidate's deviation and the budget it was judged
	// against, when the last infeasible solve could measure them. Feeds real
	// numbers into UnreachableTargetDiagnostic so the user can dial the named
	// option to a value that accepts the shape instead of guessing upward.
	std::optional<perspective::NoFeasibleMetrics> perspective_no_feasible_metrics;
	// The shape the tags can actually reach for the current target. Hand-dragged
	// quads are almost never exactly representable, so the reachable shape is
	// drawn alongside the target instead of only being reported on failure.
	std::optional<perspective::Quad> perspective_preview;
	std::unique_ptr<VideoColorZoomPreview> magnifier;
	void UpdateMagnifier();
	wxButton *redraw = nullptr;
	wxButton *reset_outline = nullptr;
	wxButton *fit = nullptr;
	wxButton *advanced = nullptr;
	void ShowAdvanced();
	void ResetOutline(bool use_current);
	const agi::OptionValue *invalid_line_color_opt;
	const agi::OptionValue *invalid_handle_color_opt;
	[[nodiscard]] bool IsInsideVideoViewport(Vector2D point) const;
	/// Canvas-pixel tolerances and handle radii scale with the display DPI so
	/// handles stay grabbable on high-DPI screens.
	[[nodiscard]] double UiScale() const;
	/// The user-facing message for the toolbar help, status bar and overlay.
	[[nodiscard]] std::string LocalizedDiagnostic() const;
	[[nodiscard]] std::optional<perspective::Vec2> CurrentPerspectivePoint() const;
	bool NudgeFine(perspective::Vec2 direction);
	bool NudgePerspective(perspective::Vec2 delta);
	void BeginPerspectiveInteraction();
	void UpdatePerspectiveInteraction();
	void FinishPerspectiveInteraction();
	void CancelPerspectiveInteraction(bool render = true);
	[[nodiscard]] bool IsPerspectiveInteractionActive() const noexcept;
	[[nodiscard]] std::optional<perspective::PerspectiveApplyContext>
		CurrentPerspectiveApplyContext() const;
	/// Whether the grid's selected line is still the captured source line;
	/// distinguishes "same line, off its frame range" from a real line switch.
	[[nodiscard]] bool SelectedLineMatchesSource() const;
	void ClearPerspectiveBinding();
	void RebindPerspective(
		PerspectiveRebindMode mode = PerspectiveRebindMode::AcceptCurrent,
		bool announce_diagnostic = false);
	void RefreshAfterSolverOptionChange();
	void DrawPerspective(VideoOverlayDrawContext& context);
	// Coalesce estimates during a gesture. Only an idle, read-back plan can be applied.
	void UpdatePerspectivePreview();
	void ClearPerspectivePreview();
	/// Why the target cannot be reached, phrased from the solver's own
	/// classification of the stage every candidate died at, so the user knows
	/// which option to relax instead of being handed a guess.
	[[nodiscard]] std::string UnreachableTargetDiagnostic() const;
	void OnFileChanged() override;
	void OnFrameChanged() override;
	void OnLineChanged() override;
	void OnCoordinateSystemsChanged() override;
	[[nodiscard]] bool CanApplyPerspective() const;
	void ApplyPerspective();

	bool compare = false;
	bool hide_guides = false;
	void OnKeyUp(wxKeyEvent& event);
	void OnFocusLost(wxFocusEvent& event);
	void OnDisplayAreaChanged() override;
	perspective::PerspectiveQuadEditState gesture;
	unsigned long long gesture_generation = 0;
	perspective::Quad gesture_start{};
	int gesture_frame = -1;
	size_t gesture_line = 0;
	void CancelGesture();
	wxButton *update = nullptr;
	wxStaticText *status = nullptr;
	agi::signal::Connection changed;
	void RefreshBar();
	void ShowSettings();
	aegisub::visual_motion_track::RoiController roi_controller;

	[[nodiscard]] aegisub::visual_motion_track::OverlaySnapshot CaptureOverlay(int frame) const;
	bool roi_changed_before_drag = false;
	std::optional<aegisub::motion_track::RoiRect> roi_before_drag;
	aegisub::motion_track::RoiRideAnchor anchor_before_drag;
	void EndRoiDrag();
	void OnMouseCaptureLost(wxMouseCaptureLostEvent& event) override;

	public:
	VisualToolMotionTrack(VideoDisplay *parent, agi::Context *context);
	~VisualToolMotionTrack() override;
	struct PlaneView {
		perspective::Matrix3 transform;
		int width, height;
	};
	void ResetView();
	std::optional<PlaneView> PrepareView(int frame);
	bool CanApply() const;
	void Apply();
	bool SupportsNudge() const override;
	bool Nudge(Vector2D direction, VisualNudgeMagnitude magnitude) override;
	std::string GetHotkeyContext() const override { return "Visual Measure"; }
	void SetToolbar(wxToolBar *) override;
	void OnMouseEvent(wxMouseEvent& event) override;
	bool OnKeyDown(wxKeyEvent&) override;
	void DrawOverlay(VideoOverlayDrawContext& context) override;
};
