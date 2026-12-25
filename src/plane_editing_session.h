#pragma once

#include "async_video_provider.h"
#include "perspective_apply_plan.h"
#include "motion_track/apply_plan.h"
#include "motion_track/apply_source.h"
#include "plane_edit/session.h"
#include "motion_track/types.h"
#include "visual_tool_motion_track_shared.h"

#include <libaegisub/signal.h>
#include <wx/timer.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace aegisub { class SubtitleCommandSession; }
class AssDialogue;
namespace agi {
struct Context;
}

class PlaneEditingSession final {
	friend class GuiTestWxBoundary;
	friend class VisualToolMotionTrack;
	agi::Context *context;
	agi::signal::Connection video_open;
	agi::signal::Connection timecodes_loaded;
	agi::signal::Connection static_invalidated;
	agi::signal::Connection file_changed;
	agi::signal::Signal<> changed;
	enum class BindingReset { SourceChanged, Unbound };
	agi::signal::Signal<BindingReset> binding_reset;
	std::unique_ptr<aegisub::motion_track::MotionTrackSession> session;
	aegisub::motion_track::MotionTrackApplySource apply_source_;
	RawVideoIdentity last_identity{};
	int seed_time_ms = 0;
	aegisub::motion_track::SamplingRegion roi_draft{.bounds = {.x = 40, .y = 30, .w = 24, .h = 16}};
	aegisub::motion_track::RoiRideAnchor roi_anchor_;
	int direction = 2;
	int model = 0;
	bool template_refresh = false;
	aegisub::motion_track::ApplyPlanOptions options;
	using PlanPreviewData = aegisub::visual_motion_track::PlanPreviewData;
	std::shared_ptr<const PlanPreviewData> plan_preview_;
	std::shared_ptr<const aegisub::motion_track::MotionTrackApplyPlan> plan;
	std::string diagnostic;
	std::string plan_diagnostic;
	aegisub::plane_edit::PlaneEditSession edits;
	struct Issue {
		size_t line;
		aegisub::motion_track::UncoveredRange range;
		bool held;
	};
	std::vector<Issue> issues;
	std::optional<size_t> issue;
	void JumpIssue(bool previous);
	std::optional<perspective::PerspectiveSourceSnapshot> static_source;
	std::optional<perspective::Quad> static_checkpoint;
	struct SavedOutline {
		perspective::PerspectiveSourceFingerprint source;
		perspective::Quad target;
	};
	std::map<int, SavedOutline> static_outlines;
	bool IndependentLine(AssDialogue const& line) const;
	void SaveStaticOutline();
	bool MatchesStatic(perspective::PerspectiveSourceFingerprint const& source) const;
	perspective::PerspectiveCaptureResult CaptureStatic(AssDialogue const& line,
		perspective::PerspectiveApplyContext const& capture) const;
	perspective::PerspectivePlanResult PlanStatic(perspective::PerspectiveApplyContext const& capture,
		perspective::PerspectiveOptions const& options) const;
	[[nodiscard]] std::string ApplyStatic(perspective::PerspectiveApplyContext const& capture,
		perspective::PerspectiveMutationPlan const& output, aegisub::SubtitleCommandSession& commands);
	std::optional<perspective::Quad> TargetAt(size_t index, int frame, bool include_repair = true) const;
	void EditLayout(size_t index, int frame, perspective::Quad const& target, std::optional<aegisub::motion_track::FrameInterval> interval);
	wxTimer layout_timer;
	bool roi_changed = false;
	bool stale_layout = false;
	bool analyze_running_ = false;
	// The progress worker only reads this flag. The UI resets it after Run returns.
	std::atomic<bool> pending_session_clear_{false};
	unsigned long long analysis_generation = 0;
	unsigned long long plan_generation = 0;
	std::optional<unsigned long long> applied_generation;

	struct AnalyzeRequest {
		agi::signal::Connection initial_timecodes;
		aegisub::motion_track::SessionDomains domains;
		aegisub::motion_track::SamplingRegion region;
		aegisub::motion_track::TrackDirection dir =
			aegisub::motion_track::TrackDirection::Bidirectional;
		aegisub::motion_track::TrackModel track_model =
			aegisub::motion_track::TrackModel::Translation;
		std::vector<AssDialogue *> targets;
		int seed_frame = 0;
		int seed_time_ms = 0;
		aegisub::motion_track::RangeCheck range =
			aegisub::motion_track::RangeCheck::Ok;
	};
	struct TrackingDraft {
		aegisub::motion_track::SamplingRegion region;
		aegisub::motion_track::RoiRideAnchor anchor;
		aegisub::motion_track::ApplyPlanOptions options;
		bool template_refresh;
	};
	TrackingDraft CurrentDraft() const { return {.region = roi_draft, .anchor = roi_anchor_, .options = options, .template_refresh = template_refresh}; }
	bool PrepareAnalyzeRequest(AnalyzeRequest& request, TrackingDraft const& draft);
	std::unique_ptr<aegisub::motion_track::MotionTrackSession>
	ContinueOrRebuild(aegisub::motion_track::SessionDomains const& domains,
					  aegisub::motion_track::RoiRect roi,
					  aegisub::motion_track::TrackDirection dir,
					  aegisub::motion_track::TrackModel model,
					  std::vector<AssDialogue *> const& targets);

	void ClearSessionState(BindingReset reason = BindingReset::SourceChanged);
	/// Drops the session immediately, or after the in-flight Analyze returns
	/// if `RunAnalyze` is on the progress-task thread. CloseVideo can fire
	/// from a paint path while DialogProgress::Run is pumping events.
	void RequestClearSession();
	enum class Completion : std::uint8_t { Notify,
										   Analyze,
										   Rebuild };
	void FinishAnalyze(Completion completion);
	void OnVideoOpen(AsyncVideoProvider *new_provider);
	void OnTimecodesChanged(agi::vfr::Framerate const& fps);
	void InvalidatePlanPreview();
	void RebuildPlan(aegisub::motion_track::ApplyPlanInput& input, std::vector<AssDialogue *> const& targets);
	void RefreshPlan(bool preserve_feedback = false);
	void RefreshVideoDisplay();
	void ReanchorRoiToPresentedFrame();
	bool BuildApplyInput(aegisub::motion_track::ApplyPlanInput& input, std::vector<AssDialogue *>& targets);
	bool InstallApplyPlan(aegisub::motion_track::MotionTrackApplyPlan const& output, std::string& message);
	void Analyze();
	void Retrack(aegisub::motion_track::FrameInterval range, double limit);
	aegisub::motion_track::AnalyzeStopReason RunTracking(aegisub::motion_track::MotionTrackSession& run,
														 aegisub::plane_edit::TrackingSettings const& settings);
	bool CanApplyTrack() const;
	bool ConfirmBindingChange(wxString const& question, long icon) const;
	void UnbindActiveLine();
	void Apply();
	void ExportDebug();
	void UpdateLayout(bool automatic = false);
	void BindCurrentFrame();
	std::optional<aegisub::motion_track::RoiRect> SuggestedRegion() const;
	bool fit_layout = false;
	void CaptureOutlines(std::vector<AssDialogue *> const& targets, bool fit, std::vector<bool> const& dirty = {});
	void SetOverlayRoi(aegisub::motion_track::SamplingRegion const& region, bool reanchor);
	[[nodiscard]] aegisub::motion_track::TrackDirection SelectedDirection() const;
	[[nodiscard]] aegisub::motion_track::TrackModel SelectedModel() const;
	[[nodiscard]] std::shared_ptr<const aegisub::motion_track::MotionTrackSnapshot> CaptureForOverlay() const;

	public:
	explicit PlaneEditingSession(agi::Context *context);
};
