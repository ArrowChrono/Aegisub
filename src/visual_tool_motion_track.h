#pragma once

#include "visual_tool.h"
#include "draft_history_target.h"
#include "editing/draft_history.h"
#include "perspective_apply_plan.h"
#include "perf_trace.h"
#include "plane_edit/session.h"
#include "visual_tool_motion_track_shared.h"

#include <memory>

struct VideoFrame;
class VideoColorZoomPreview;
class wxMouseEvent;
class wxKeyEvent;
class VideoDisplay;
class PlaneEditingSession;
class PlaneTrackingTimeline;
class wxButton;
class VisualToolBar;
class wxStaticText;
class wxComboBox;
class wxToggleButton;

enum class PlaneAction { Settings,
						 Unbind,
						 Repair,
						 Timeline,
						 Undo,
						 Lock,
						 Previous,
						 Next,
						 Reset,
						 Analyze };

class VisualToolMotionTrack final : public VisualToolBase, public DraftHistoryTarget {
	friend class GuiTestWxBoundary;
	agi::Context *context;
	PlaneEditingSession *editor;
	VisualToolBar *bar = nullptr;
	enum class Mode { Perspective, Sample, Layout };
	Mode mode = Mode::Perspective;
	bool measure_mode;
	struct Outline {
		perspective::PerspectiveQuadEditState::TargetSnapshot target;
		perspective::PerspectiveEdgeAnchor anchor;
		std::optional<perspective::Quad> checkpoint;
	};
	aegisub::editing::DraftHistory<Outline> outlines;
	std::optional<Outline> gesture_start;
	Outline CaptureOutline() const;
	void RecordOutline(Outline before, bool nudge = false);
	DraftHistoryTarget *FocusedDraftHistory() override;
	bool CanStepHistory(bool forward) const override;
	void StepHistory(bool forward) override;
	wxString HistoryLabel(bool forward) const override;
	std::optional<perspective::Quad> initial_quad;
	bool StaticMode() const { return mode == Mode::Perspective; }
	void SelectMode(Mode next);
	wxToolBar *subtoolbar = nullptr;
	// Native Windows toolbar accessibility needs positive command IDs.
	enum { perspective_id = 1400, tracking_id };
	void OnSubTool(wxCommandEvent& event);
	wxToggleButton *sample = nullptr;
	wxToggleButton *layout_mode = nullptr;
	wxToggleButton *whole = nullptr;
	wxToggleButton *current_frame = nullptr;
	bool frame_only = false;
	bool drag_frame_only = false;
	perspective::Quad drag_to_reference{};
	wxToggleButton *template_refresh = nullptr;
	wxToggleButton *defocus = nullptr;
	wxButton *settings = nullptr;
	wxComboBox *smooth = nullptr;
	wxToggleButton *reduce_jitter = nullptr;
	wxButton *export_data = nullptr;
	wxButton *end_tracking = nullptr;
	wxButton *restore = nullptr;
	void RestoreTracking();
	wxComboBox *model = nullptr;
	wxComboBox *direction = nullptr;
	wxButton *analyze = nullptr;
	wxButton *apply = nullptr;
	wxButton *previous = nullptr;
	wxButton *next = nullptr;
	wxButton *reset = nullptr;
	wxButton *repair = nullptr;
	wxButton *undo = nullptr;
	void CreateTrackingControls();
	void CreatePerspectiveControls();
	void CreateLayoutControls();
	double agreement = 1.0;
	void ShowActions();
	std::optional<aegisub::motion_track::FrameInterval> interval;
	void SelectInterval();
	PlaneTrackingTimeline *timeline = nullptr;
	void SetRange(int first, int last, std::optional<double> threshold = {});
	wxButton *lock = nullptr;
	bool locked = false;
	aegisub::visual_motion_track::EditPose view;
	void ResetLayout();
	void UndoRepair();
	void ToggleLock();
	void UpdateSettings();
	bool ShouldRefreshOnAnyExternalCommit() const override { return true; }
	enum class PerspectiveRebindMode {
		KeepIfModified,
		PreserveTarget,
		AcceptCurrent,
	};

	using GestureContext = aegisub::plane_edit::PlaneEditSession::GestureContext;
	using SnapFrame = aegisub::plane_edit::PlaneEditSession::SnapFrame;
	[[nodiscard]] GestureContext CurrentGestureContext(int frame) const;
	[[nodiscard]] bool GestureMatches(int frame) const;
	// Keep both coordinate spaces for the click threshold and the outline preview.
	struct PerspectiveCreationGesture {
		GestureContext context;
		perspective::Vec2 anchor;
		Vector2D canvas_anchor;
		perspective::Quad preview;
	};
	std::optional<PerspectiveCreationGesture> perspective_creation;
	std::string perspective_diagnostic;
	std::string solver_diagnostic;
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
	std::shared_ptr<VideoFrame> snap_pixels;
	int snap_frame = -1;
	std::unique_ptr<VideoColorZoomPreview> magnifier;
	void UpdateMagnifier();
	wxButton *redraw = nullptr;
	wxButton *reset_outline = nullptr;
	wxComboBox *fit = nullptr;
	wxComboBox *policy = nullptr;
	std::optional<unsigned long long> previewed_plan;
	std::optional<Mode> pending_preview;
	bool PreviewPerspectiveText(std::string const& text);
	void RetryPreview();
	void RefreshTrackingPreview();
	void CommitPerspective(bool nudge = false);
	void ResetOutline(bool use_current);
	[[nodiscard]] bool IsInsideVideoViewport(Vector2D point) const;
	/// Canvas-pixel tolerances and handle radii scale with the display DPI so
	/// handles stay grabbable on high-DPI screens.
	[[nodiscard]] double UiScale() const;
	/// The user-facing message for the toolbar help, status bar and overlay.
	[[nodiscard]] std::string LocalizedDiagnostic() const;
	[[nodiscard]] std::optional<perspective::Vec2> CurrentPerspectivePoint() const;
	bool NudgeFine(perspective::Vec2 direction);
	bool NudgePerspective(perspective::Vec2 delta);
	void BeginPerspectiveInteraction(perspective::PerspectiveQuadHandle handle, int frame);
	void UpdatePerspectiveInteraction(bool release, SnapFrame const& frame);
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
	// Coalesce estimates during a gesture. Only an idle, read-back plan can be applied.
	void UpdatePerspectivePreview(bool refit = false);
	void ClearPerspectivePreview();
	void FinishPerspectivePreview(unsigned long long revision, perspective::PerspectivePreview const& solved);
	/// Why the target cannot be reached, phrased from the solver's own
	/// classification of the stage every candidate died at, so the user knows
	/// which option to relax instead of being handed a guess.
	[[nodiscard]] std::string UnreachableTargetDiagnostic() const;
	void OnFileChanged() override;
	void OnFrameChanged() override;
	void OnLineChanged() override;
	void OnCoordinateSystemsChanged() override;

	bool compare = false;
	bool hide_guides = false;
	void OnKeyUp(wxKeyEvent& event);
	void OnFocusLost(wxFocusEvent& event);
	void OnDisplayAreaChanged() override;
	void CancelGesture();
	wxButton *update = nullptr;
	wxStaticText *status = nullptr;
	void RefreshBar();
	void ShowOutputSettings();
	aegisub::visual_motion_track::RoiController roi_controller;

	[[nodiscard]] aegisub::visual_motion_track::OverlaySnapshot CaptureOverlay(int frame) const;
	struct RoiCheckpoint {
		aegisub::motion_track::SamplingRegion region;
		aegisub::motion_track::RoiRideAnchor anchor;
		bool changed;
	};
	std::optional<RoiCheckpoint> roi_before_drag;
	std::string roi_warning;
	void EndRoiDrag();
	void OnMouseCaptureLost(wxMouseCaptureLostEvent& event) override;

	public:
	VisualToolMotionTrack(VideoDisplay *parent, agi::Context *context, bool measure = false,
		std::optional<perspective::Quad> initial = {});
	bool Measuring() const { return measure_mode; }
	~VisualToolMotionTrack() override;
	struct PlaneView {
		perspective::Matrix3 transform;
		int width, height;
	};
	void ResetView();
	std::optional<PlaneView> PrepareView(int frame);
	bool CanRun(PlaneAction action) const;
	void Run(PlaneAction action);
	bool CanApply() const;
	void Apply();
	bool SupportsNudge() const override;
	bool Nudge(Vector2D direction, VisualNudgeMagnitude magnitude) override;
	std::string GetHotkeyContext() const override { return "Visual Plane"; }
	void SetToolbar(wxToolBar *) override;
	void OnMouseEvent(wxMouseEvent& event) override;
	bool OnKeyDown(wxKeyEvent&) override;
	void DrawOverlay(VideoOverlayDrawContext& context) override;
};
