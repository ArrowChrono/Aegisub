#include "plane_editing_session.h"
#include "plane_edit/registration.h"
#include "frame_main.h"

#include "ass/document_edit.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_info_service.h"
#include "ass_time_projection.h"
#include "auto4_base.h"
#include "async_video_provider.h"
#include "compat.h"
#include "dialog_progress.h"
#include "format.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "motion_track/debug_bundle.h"
#include "motion_track/raw_batch_motion_frame_reader.h"
#include "plane_edit/translation_backend.h"
#include "options.h"
#include "project.h"
#include "plane_editing_feedback.h"
#include "perf_trace.h"
#include "selection_controller.h"
#include "subs_controller.h"
#include "subtitle_command_session.h"
#include "video_controller.h"
#include "video_display.h"
#include "version.h"

#include <libaegisub/ass/time.h>
#include <libaegisub/fs.h>
#include <libaegisub/io.h>
#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/vfr.h>

#include <wx/filedlg.h>
#include <wx/msgdlg.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <sstream>
#include <utility>

using namespace aegisub::motion_track;
using aegisub::plane_edit::TranslationTrackerBackend;
using aegisub::plane_edit::TranslationTrackerConfig;

namespace {

void LogPublicationFailure(std::exception_ptr const& failure) {
	try {
		std::rethrow_exception(failure);
	}
	catch (std::exception const& cause) {
		LOG_E("plane/apply") << cause.what();
	}
	catch (...) {
		LOG_E("plane/apply") << "Non-standard publication exception";
	}
}

/// Analyze binds selected non-comment rows in grid order, falling back to the
/// active row. Apply keeps the captured group when browsing other rows.
std::vector<AssDialogue *> CollectApplyTargets(agi::Context *c) {
	auto const& core = c->GetCore();
	std::vector<AssDialogue *> out;
	for (auto *line : core.selectionController->GetSortedSelection()) {
		if (line && !line->Comment)
			out.push_back(line);
	}
	if (out.empty()) {
		if (auto *active = core.selectionController->GetActiveLine();
			active && !active->Comment)
			out.push_back(active);
	}
	return out;
}

} // namespace

PlaneEditingSession::PlaneEditingSession(agi::Context *c)
	: context(c),
	  video_open(c->GetCore().project->AddVideoProviderListener(&PlaneEditingSession::OnVideoOpen, this)),
	  timecodes_loaded(c->GetCore().project->AddTimecodesListener(&PlaneEditingSession::OnTimecodesChanged, this)),
	  // Commit details precede every view's OnCommit, even when the tool is reopened.
	  // Retire stale bindings here without touching the selection or notifying the UI.
	  static_invalidated(c->GetCore().ass->AddCommitDetailsListener([this](AssFileCommitDetails const& commit) {
		  int const type = commit.type;
		  std::erase_if(static_outlines, [&](auto const& item) {
			  return type == AssFile::COMMIT_NEW || !MatchesStatic(item.second.source);
		  });
		  if (type == AssFile::COMMIT_NEW) edits.ClearHistory();
		  if (static_source && (type == AssFile::COMMIT_NEW || !MatchesStatic(static_source->fingerprint))) {
			  edits.QuadEditor().Clear();
			  static_source.reset();
			  static_checkpoint.reset();
		  }
		  if (auto id = edits.TemporaryLine(); id && (type == AssFile::COMMIT_NEW || (type & AssFile::COMMIT_DIAG_ADDREM))) {
			  auto const& lines = apply_source_.Snapshot().lines;
			  auto const source = std::ranges::find(lines, *id, &aegisub::ass::EditLine::id);
			  if (type == AssFile::COMMIT_NEW || source == lines.end() || std::ranges::none_of(context->GetCore().ass->Events,
				  [&](AssDialogue const& line) { return source->SameIdentity(line); }))
				  edits.EndTemporary();
		  }
	  })),
	  file_changed(c->GetCore().ass->AddCommitListener([this](int type, AssDialogue const *) {
		  if (!session) return;
		  layout_timer.Stop();
		  auto core = context->GetCore();
		  if (!stale_layout && MotionTrackSourceIsCurrent(*core.ass, apply_source_.Snapshot(), core.project->Timecodes())) return;
		  diagnostic.clear();
		  InvalidatePlanPreview();
		  stale_layout = true;
		  constexpr int layout_changes = AssFile::COMMIT_DIAG_FULL | AssFile::COMMIT_STYLES;
		  if (type != AssFile::COMMIT_NEW && !(type & ~layout_changes) && !analyze_running_ && !apply_source_.Applied())
			  layout_timer.StartOnce(150);
		  changed();
	  })) {
	layout_timer.Bind(wxEVT_TIMER, [this](wxTimerEvent&) { UpdateLayout(true); });
	if (auto *provider = c->GetCore().project->VideoProvider()) last_identity = provider->GetRawVideoIdentity();
	direction = std::clamp(static_cast<int>(OPT_GET("Tool/Motion Track/Direction")->GetInt()), 0, 2);
	model = std::clamp(static_cast<int>(OPT_GET("Tool/Motion Track/Model")->GetInt()), 0, 3);
	template_refresh = OPT_GET("Tool/Motion Track/Template Refresh")->GetBool();
	options.mode = OPT_GET("Tool/Motion Track/Apply Mode")->GetInt() == 1 ? ApplyMode::Exact : ApplyMode::Compact;
	options.compact_epsilon = std::clamp(OPT_GET("Tool/Motion Track/Compact Error")->GetDouble(), 0.01, 10.0);
	options.position_decimals = std::clamp(static_cast<int>(OPT_GET("Tool/Motion Track/Position Decimals")->GetInt()), 0, 6);
	options.smooth_frames = std::clamp(static_cast<int>(OPT_GET("Tool/Motion Track/Smooth Frames")->GetInt()), 0, 15);
	options.stabilization.enable = OPT_GET("Tool/Motion Track/Stabilize")->GetBool();
	options.scale_border = OPT_GET("Tool/Motion Track/Scale Border Shadow Blur")->GetBool();
}

void PlaneEditingSession::ClearSessionState(BindingReset reason) {
	layout_timer.Stop();
	diagnostic.clear();
	roi_changed = false;
	InvalidatePlanPreview();
	session.reset();
	static_source.reset();
	if (reason == BindingReset::SourceChanged)
		static_outlines.clear();
	else
		for (auto const& line : edits.Lines()) static_outlines.erase(line.id);
	static_checkpoint.reset();
	edits = {};
	apply_source_.Clear();
	roi_anchor_ = {};
	roi_draft = SamplingRegion{.bounds = {.x = 40, .y = 30, .w = 24, .h = 16}};
	stale_layout = false;
	binding_reset(reason);
	changed();
	RefreshVideoDisplay();
}

void PlaneEditingSession::RequestClearSession() {
	++analysis_generation;
	// DialogProgress pumps UI events. Defer clearing the binding until the
	// candidate releases its provider lease and cannot be published.
	if (analyze_running_) {
		pending_session_clear_ = true;
		return;
	}
	ClearSessionState();
}

void PlaneEditingSession::FinishAnalyze(Completion completion) {
	analyze_running_ = false;
	if (pending_session_clear_) {
		pending_session_clear_ = false;
		ClearSessionState();
		return;
	}
	if (completion == Completion::Rebuild || (completion == Completion::Analyze && !plan))
		RefreshPlan(true);
	else
		changed();
}

void PlaneEditingSession::OnVideoOpen(AsyncVideoProvider *new_provider) {
	// CloseVideo announces nullptr while the old provider is still live, so
	// the argument is the source of truth — reading VideoProvider() here
	// would keep a closed-video session around.
	if (!new_provider) {
		RequestClearSession();
		return;
	}
	RawVideoIdentity const identity = new_provider->GetRawVideoIdentity();
	if (!identity.Matches(last_identity))
		RequestClearSession();
	last_identity = identity;
}

void PlaneEditingSession::OnTimecodesChanged(agi::vfr::Framerate const& fps) {
	if (!session)
		return;
	// DoLoadVideo always announces timecodes after the provider. Identical
	// mappings must not drop a still-valid trajectory.
	if (MotionTrackTimecodesMatch(apply_source_.Snapshot(), fps))
		return;
	RequestClearSession();
}

std::unique_ptr<MotionTrackSession> PlaneEditingSession::ContinueOrRebuild(
	SessionDomains const& domains, RoiRect roi, TrackDirection dir,
	TrackModel track_model, std::vector<AssDialogue *> const& targets) {
	auto *provider = context->GetCore().project->VideoProvider();
	RawVideoIdentity const identity =
		provider ? provider->GetRawVideoIdentity() : RawVideoIdentity{};

	bool const same_targets =
		apply_source_.ContinueTargetsMatch(targets);

	bool const can_continue = session && identity.Matches(last_identity) && MotionTrackSettingsMatch(*session->Capture(), dir, track_model) && same_targets;

	if (can_continue) {
		// Continue: origin seed and committed samples survive; SetBackendSeed
		// moves only the backend seed onto the new ROI/frame.
		return session->ContinueTracking();
	}
	return std::make_unique<MotionTrackSession>(domains, roi, dir,
												track_model);
}

bool PlaneEditingSession::PrepareAnalyzeRequest(AnalyzeRequest& request, TrackingDraft const& draft) {
	auto core = context->GetCore();
	auto *provider = core.project->VideoProvider();
	if (!provider) {
		wxMessageBox(_("No video is open."), _("Motion Track"),
					 wxOK | wxICON_ERROR, context->GetUI().parent);
		return false;
	}

	auto region = draft.region;
	auto const& fps = core.project->Timecodes();
	int const frame_count = provider->GetFrameCount();
	if (frame_count <= 0) {
		wxMessageBox(_("The video has no frames."), _("Motion Track"),
					 wxOK | wxICON_ERROR, context->GetUI().parent);
		return false;
	}
	if (provider->GetWidth() < aegisub::visual_motion_track::RoiMinSide || provider->GetHeight() < aegisub::visual_motion_track::RoiMinSide) {
		wxMessageBox(_("The video is too small to track."), _("Motion Track"),
					 wxOK | wxICON_ERROR, context->GetUI().parent);
		return false;
	}

	auto targets = CollectApplyTargets(context);
	if (targets.empty()) {
		wxMessageBox(_("No subtitle line selected."), _("Motion Track"),
					 wxOK | wxICON_ERROR, context->GetUI().parent);
		return false;
	}

	int first = std::numeric_limits<int>::max();
	int last = std::numeric_limits<int>::min();
	for (auto *target : targets) {
		int const line_first = std::clamp(
			fps.FrameAtTime(static_cast<int>(target->Start), agi::vfr::Time::START),
			0, frame_count - 1);
		int const line_last = std::clamp(
			fps.FrameAtTime(static_cast<int>(target->End), agi::vfr::Time::END),
			0, frame_count - 1);
		if (line_last < line_first)
			continue;
		first = std::min(first, line_first);
		last = std::max(last, line_last);
	}
	if (last < first) {
		wxMessageBox(_("Selected line has an empty time range."),
					 _("Motion Track"), wxOK | wxICON_ERROR, context->GetUI().parent);
		return false;
	}

	SessionDomains domains;
	// Decode the continuous hull of the selected lines' frame intervals.
	// The 1500/10000-frame limits therefore apply to the requested span.
	domains.decode_interval = FrameInterval{.first = first, .last = last};
	domains.direction_domain = FrameInterval{.first = first, .last = last};
	domains.video_frame_count = frame_count;
	// Storage dims travel into the published snapshot; the overlay needs them
	// to map storage coordinates onto the display, so leaving them at 0
	// silently disables all overlay drawing.
	domains.storage_width = provider->GetWidth();
	domains.storage_height = provider->GetHeight();
	// Hidden advanced knob: 0 keeps the ROI-derived default radius.
	domains.search_radius_override =
		std::max(0, static_cast<int>(OPT_GET("Tool/Motion Track/Search Radius")->GetInt()));

	TrackDirection const dir = SelectedDirection();
	TrackModel const track_model = SelectedModel();

	// The draft ROI lives in the space of the frame it was last edited at, so
	// ride it onto the new seed frame before handing it to the backend -- the
	// seed template must cover what the box displays on screen, not wherever
	// the trajectory started. Needs the pre-Analyze snapshot, so this runs
	// before ContinueOrRebuild can replace the session.
	int const seed_frame = core.videoController->GetPresentedFrameN();
	if (seed_frame < first || seed_frame > last || seed_frame != core.videoController->GetFrameN()) {
		context->ShowStatus(from_wx(_("Pause on a displayed frame inside the selected subtitles.")));
		return false;
	}
	std::shared_ptr<const MotionTrackSnapshot> snap;
	if (session)
		snap = session->Capture();
	if (snap) {
		region = MapRegionToFrame(*snap, seed_frame, region, draft.anchor);
	}
	// Posed edits can extend beyond storage. Clamp only the sampled rectangle.
	auto seed = aegisub::visual_motion_track::ClampSeedRoi(region.bounds, domains.storage_width, domains.storage_height);
	if (!seed) return false;
	request.domains = domains;
	request.region = {.bounds = *seed, .quad = region.quad};
	request.dir = dir;
	request.track_model = track_model;
	request.targets = std::move(targets);
	request.seed_frame = seed_frame;
	// The origin resolver interpolates an existing \move at seed_time_ms, so
	// this has to be the seed frame's own time — using the line start would
	// read the wrong \move position whenever the seed is not the first frame.
	// Commit keeps the first origin's time on Continue; overwriting it here
	// would combine a new \move sample with the old-origin trajectory.
	request.seed_time_ms = fps.TimeAtFrame(seed_frame, agi::vfr::Time::START);
	request.range = CheckDecodeInterval(domains.decode_interval);
	// Before the first accepted track there is no bound source for OnTimecodesChanged.
	if (!session) {
		request.initial_timecodes = core.project->AddTimecodesListener([this, fps, frame_count](auto const& current) {
			if (!MotionTrackTimecodesMatch(fps, current, frame_count)) RequestClearSession();
		});
	}
	return true;
}

void PlaneEditingSession::Analyze() {
	if (analyze_running_ || !roi_draft) return;
	if (edits.HasRejected()) {
		context->ShowStatus(from_wx(_("Correct the outline or press Escape before tracking again.")));
		return;
	}
	auto const generation = analysis_generation;
	AnalyzeRequest request;
	auto const draft = CurrentDraft();
	if (!PrepareAnalyzeRequest(request, draft))
		return;

	auto core = context->GetCore();
	core.videoController->Stop();

	// Range caps are decided from the request so a No / TooLong / lease
	// failure cannot SetBackendSeed over a completed session.
	if (request.range == RangeCheck::TooLong) {
		wxMessageBox(_("The tracking range exceeds 10000 frames and cannot be analyzed."),
					 _("Motion Track"), wxOK | wxICON_ERROR, context->GetUI().parent);
		return;
	}
	if (request.range == RangeCheck::NeedsConfirmation) {
		if (!ConfirmBindingChange(_("The tracking range exceeds 1500 frames and may take a while.\n"
								 "Continue?"), wxICON_QUESTION)) return;
	}

	if (generation != analysis_generation || request.targets != CollectApplyTargets(context)) return;
	auto candidate = ContinueOrRebuild(request.domains, request.region.bounds, request.dir, request.track_model, request.targets);
	bool const continuing = candidate->Capture()->origin_seed_frame >= 0;
	auto const anchor = candidate->SetBackendSeed(request.seed_frame, request.region);
	auto const identity = core.project->VideoProvider()->GetRawVideoIdentity();
	MotionTrackApplySource source;
	source.Capture(*core.ass, request.targets, core.project->Timecodes(), request.domains.video_frame_count);
	analyze_running_ = true;
	auto finish = agi::make_scope_exit([&] {
		request.initial_timecodes.Disconnect();
		FinishAnalyze(Completion::Analyze);
	});
	diagnostic.clear();
	changed();
	auto const settings = aegisub::plane_edit::ResolveTrackingSettings(request.track_model, draft.options, draft.template_refresh);
	bool const measure_defocus = settings.can_defocus && !request.region.quad && track_defocus
		&& request.region.bounds.w >= 64 && request.region.bounds.h >= 64;
	auto const reason = RunTracking(*candidate, settings, measure_defocus);
	if (reason == AnalyzeStopReason::None || reason == AnalyzeStopReason::UserCanceled) return;
	if (generation != analysis_generation || pending_session_clear_ || !core.project->VideoProvider()
		|| !identity.Matches(core.project->VideoProvider()->GetRawVideoIdentity()) || request.targets != CollectApplyTargets(context)
		|| !MotionTrackSourceIsCurrent(*core.ass, source.Snapshot(), core.project->Timecodes())) return;
	if (reason != AnalyzeStopReason::Completed && (session || reason != AnalyzeStopReason::ConsecutiveFailures)) {
		diagnostic = aegisub::plane_edit::DescribeTrackingStop(*candidate->Capture());
		if (!diagnostic.empty()) {
			if (session) diagnostic += " " + from_wx(_("The original track was kept."));
			context->ShowStatus(diagnostic);
		}
		return;
	}

	InvalidatePlanPreview();
	stale_layout = false;
	last_identity = identity;
	layout_timer.Stop();
	if (edits.TemporaryLine()) edits.EndTemporary();
	else SaveStaticOutline();
	roi_changed = false;
	session = std::move(candidate);
	apply_source_ = std::move(source);
	roi_anchor_ = anchor;
	SetOverlayRoi(request.region, false);
	if (!continuing) {
		edits = {};
		seed_time_ms = request.seed_time_ms;
	}
	CaptureOutlines(request.targets, false);
	auto const track = session->Capture();
	diagnostic = aegisub::plane_edit::DescribeTrackingStop(*track);
	options.apply_fad = track->fade_interval.fade_in.detected || track->fade_interval.fade_out.detected;
	options.apply_defocus = measure_defocus && std::ranges::any_of(track->samples, [](auto const& sample) { return sample.defocus > 0; });
	if (measure_defocus && diagnostic.empty() && !std::ranges::any_of(track->samples, [](auto const& sample) { return sample.defocus >= 0; })) {
		diagnostic = from_wx(_("Could not measure defocus. Start on sharp detail in a rectangle at least 64 by 64 pixels."));
		context->ShowStatus(diagnostic);
	}
	for (size_t i = 0; i < request.targets.size(); ++i) {
		auto saved = static_outlines.extract(request.targets[i]->Id);
		if (saved.empty() || !edits.At(i).reference || !MatchesStatic(saved.mapped().source)) continue;
		auto target = saved.mapped().target;
		auto const& mapping = saved.mapped().source.context.output_mapping;
		for (auto& point : target) {
			point.x *= mapping.scale_x;
			point.y *= mapping.scale_y;
		}
		auto const frames = edits.At(i).reference->frames;
		// A retry can move the backend seed while the original binding is still pending.
		int const frame = std::clamp(track->origin_seed_frame, frames.first, frames.last);
		if (auto layout = BindOutline(*track, frame, edits.At(i).reference->outline, target, options.channels))
			edits.SetLayout(i, *layout, frame);
		else if (auto *sample = FindSample(track->samples, frame); !sample || sample->status != TrackStatus::Ok)
			static_outlines.insert(std::move(saved)); // Retry after tracking fills the gap.
		else {
			edits.Reject(i, {.frame = frame, .target = target});
			diagnostic = from_wx(_("Correct the subtitle corners before applying."));
		}
	}
	edits.ClearHistory();
	edits.QuadEditor().Clear();
	static_source.reset();
	static_checkpoint.reset();
}

AnalyzeStopReason PlaneEditingSession::RunTracking(MotionTrackSession& run, aegisub::plane_edit::TrackingSettings const& settings, bool measure_defocus) {
	auto core = context->GetCore();
	TranslationTrackerConfig config;
	auto const track_model = run.Capture()->model;
	config.template_refresh = settings.template_refresh;
	config.track_defocus = measure_defocus;
	// Tracking can hold a fading target even when writing new fade tags is disabled.
	config.fade_detection = settings.translation;
	TranslationTrackerBackend translation;
	translation.SetConfig(config);
	aegisub::plane_edit::PlanarTrackerBackend planar(track_model, measure_defocus);
	TrackerBackend& backend = settings.translation ? static_cast<TrackerBackend&>(translation) : planar;

	if (pending_session_clear_) return AnalyzeStopReason::None;
	DialogProgress progress(context->GetUI().parent, _("Motion Track"), _("Tracking..."), true);
	// A UI listener can close the video and synchronously drain all leases.
	// Acquire only once the worker can take over without another UI callback.
	auto *provider = core.project->VideoProvider();
	if (pending_session_clear_ || !provider) return AnalyzeStopReason::None;
	auto const identity = provider->GetRawVideoIdentity();
	auto lease = core.project->AcquireVideoProviderLease();
	if (!lease) {
		wxMessageBox(_("Video is being replaced; try again."), _("Motion Track"),
					 wxOK | wxICON_WARNING, context->GetUI().parent);
		return AnalyzeStopReason::None;
	}
	try {
		progress.Run([&, identity, provider](agi::ProgressSink *sink) {
			AnalyzeRunHooks hooks;
			if (perf_trace::IsCategoryEnabled(perf_trace::Category::Video)) {
				hooks.observe_duration = [](char const *phase, double milliseconds) {
					perf_trace::ObserveVideoUiDuration(phase, milliseconds);
				};
			}
			hooks.user_cancelled = [this, sink] { return pending_session_clear_.load() || sink->IsCancelled(); };
			hooks.progress = [&](int done, int total) {
				if (total > 0)
					sink->SetProgress(done, total);
			};
			RawBatchMotionFrameReader reader(*provider, identity, hooks.observe_duration);
			run.RunAnalyze(reader, backend, lease, hooks);
		});
	}
	catch (agi::UserCancelException const&) {
		return AnalyzeStopReason::UserCanceled;
	}
	catch (agi::Exception const& e) {
		LOG_E("plane/track") << e.GetMessage();
		diagnostic = from_wx(_("Tracking could not start. Check the video and selected region."));
		return AnalyzeStopReason::None;
	}
	return run.LastStopReason();
}

void PlaneEditingSession::Retrack(FrameInterval range, double limit) {
	if (!session || !roi_draft || analyze_running_ || !plan_preview_ || stale_layout) return;
	for (int cut : context->GetCore().project->Keyframes().Frames()) {
		if (cut > range.first && cut <= range.last) {
			diagnostic = from_wx(_("Split the interval at the scene boundary first."));
			changed();
			return;
		}
	}
	auto core = context->GetCore();
	auto const generation = plan_generation;
	auto const original = session->Capture();
	auto const preview = plan_preview_;
	core.videoController->Stop();
	std::vector<perspective::Vec2> corners;
	wxString rows;
	auto targets = apply_source_.Targets();
	for (size_t i = 0; i < targets.size(); ++i) {
		rows += wxString::Format(wxS(" %d"), static_cast<int>(i + 1));
		bool found = false;
		for (auto const& [frame, lines] : preview->outlines) {
			if (!lines.contains(i)) continue;
			auto const *sample = FindSample(original->samples, frame);
			if (!sample || sample->status != TrackStatus::Ok) continue;
			auto pose = RelativeStorageTransform(*sample, {.valid = true, .center_x = original->origin_center_x, .center_y = original->origin_center_y}, original->model);
			if (!pose) continue;
			auto reference = perspective::Homography(perspective::Matrix3(pose->matrix)).Inverse();
			if (!reference) continue;
			for (auto point : lines.at(i)) {
				auto p = reference->Map(point);
				if (!p) return;
				corners.push_back(*p);
			}
			found = true;
			break;
		}
		if (!found) {
			diagnostic = from_wx(_("A bound line has no measurable outline."));
			changed();
			return;
		}
	}
	if (wxMessageBox(fmt_tl("Track frames %d–%d again for bound lines %s? Both endpoints stay fixed.",
									  range.first, range.last, rows),
					 _("Motion Track"), wxYES_NO, context->GetUI().parent) != wxYES ||
		generation != plan_generation || !roi_draft) return;
	auto seed = [&](int frame) -> std::optional<SamplingRegion> {
		auto region = MapRegionToFrame(*original, frame, *roi_draft, roi_anchor_);
		auto bounds = aegisub::visual_motion_track::ClampSeedRoi(region.bounds,
														  original->storage_width, original->storage_height);
		if (!bounds) {
			return {};
		}
		region.bounds = *bounds;
		return region;
	};
	auto first = seed(range.first), last = seed(range.last);
	if (!first || !last) return;
	auto left = session->IntervalArm(range, TrackDirection::Forward, *first);
	auto right = session->IntervalArm(range, TrackDirection::Backward, *last);
	if (!left || !right) return;
	analyze_running_ = true;
	auto completion = Completion::Notify;
	auto finish = agi::make_scope_exit([&] { FinishAnalyze(completion); });
	diagnostic.clear();
	changed();
	if (generation != plan_generation || pending_session_clear_) return;
	auto const settings = aegisub::plane_edit::ResolveTrackingSettings(original->model, options, template_refresh);
	for (auto *arm : {left.get(), right.get()}) {
		auto const reason = RunTracking(*arm, settings, false);
		if (reason == AnalyzeStopReason::None || reason == AnalyzeStopReason::UserCanceled ||
			pending_session_clear_ || generation != plan_generation) return;
		if (reason != AnalyzeStopReason::Completed) {
			diagnostic = aegisub::plane_edit::DescribeTrackingStop(*arm->Capture());
			if (!diagnostic.empty()) diagnostic += " " + from_wx(_("The original track was kept."));
			return;
		}
	}
	auto candidate = CompareInterval(*original, *left->Capture(), *right->Capture(), range, corners, limit);
	if (candidate.samples.empty()) {
		diagnostic = from_wx(_("The two tracks disagree or coverage is incomplete. The original track was kept."));
		if (candidate.worst_frame >= 0) core.videoController->JumpToFrame(candidate.worst_frame);
		return;
	}
	ApplyPlanInput input;
	if (!BuildApplyInput(input, targets)) return;
	for (auto const& sample : candidate.samples) {
		auto it = std::ranges::lower_bound(input.samples, sample.frame, {}, &TrackSample::frame);
		if (it == input.samples.end() || it->frame != sample.frame)
			input.samples.insert(it, sample);
		else
			*it = sample;
	}
	auto check = BuildApplyPlan(*core.ass, targets, input);
	if (!check.has_mutations()) {
		diagnostic = aegisub::plane_edit::DescribeApplyFailure(check.diagnostic, check.geometry_issue ? &*check.geometry_issue : nullptr);
		return;
	}
	if (wxMessageBox(wxString::Format(_("Maximum corner disagreement is %.2f px. Replace the interior frames?"), candidate.disagreement),
					 _("Motion Track"), wxYES_NO, context->GetUI().parent) != wxYES ||
		pending_session_clear_ || generation != plan_generation ||
		!MotionTrackSourceIsCurrent(*core.ass, apply_source_.Snapshot(), core.project->Timecodes())) return;
	if (session->AcceptInterval(candidate)) {
		edits.ClearHistory();
		completion = Completion::Rebuild;
	}
}
bool PlaneEditingSession::BuildApplyInput(ApplyPlanInput& input,
										  std::vector<AssDialogue *>& targets) {
	auto snap = session ? session->Capture() : nullptr;
	if (!snap || snap->samples.empty())
		return false;
	auto core = context->GetCore();
	auto *provider = core.project->VideoProvider();
	if (!provider || !provider->GetRawVideoIdentity().Matches(last_identity)) return false;
	auto& ass = *core.ass;
	if (!MotionTrackSourceIsCurrent(ass, apply_source_.Snapshot(), core.project->Timecodes())) {
		stale_layout = true;
		return false;
	}
	targets = apply_source_.Targets();

	FillApplyInputFromSnapshot(input, *snap);
	input.storage_width = last_identity.width;
	input.storage_height = last_identity.height;
	// \pos/\move are PlayRes coordinates. LayoutRes only scales blur,
	// \frx/\fry, and SBAS=no borders — never the position tags.
	FillApplyInputScriptResolution(input, ass);
	input.timecodes = core.project->Timecodes();
	input.video_frame_count = last_identity.frame_count;
	// \move is interpolated at the origin seed, which Continue never moves.
	// Prefer the snapshot's origin frame so a stale dialog seed_time_ms
	// cannot combine a new \move sample with the old-origin trajectory.
	if (snap->origin_seed_frame >= 0)
		input.seed_time_ms = input.timecodes.TimeAtFrame(
			snap->origin_seed_frame, agi::vfr::Time::START);
	else
		input.seed_time_ms = seed_time_ms;
	edits.FillEdits(input, apply_source_.BindingIds());
	input.options = aegisub::plane_edit::ResolveTrackingSettings(snap->model, options, template_refresh).apply;
	input.text_extents = &Automation4::CalculateTextExtents;
	return true;
}

bool PlaneEditingSession::CanApplyTrack() const {
	return session && !edits.TemporaryLine() && !analyze_running_ && !stale_layout && !edits.HasRejected()
		&& plan && plan->can_publish()
		&& apply_source_.BoundIndex(context->GetCore().selectionController->GetActiveLine()).has_value();
}

bool PlaneEditingSession::ConfirmBindingChange(wxString const& question, long icon) const {
	auto const generation = plan_generation;
	// Undo or navigating back can restore the same revision and IDs without
	// restoring the authority of a dialog opened before the change.
	auto core = context->GetCore();
	bool invalidated = false;
	auto invalidate = [&](auto const&...) { invalidated = true; };
	agi::signal::Connection document = core.ass->AddCommitDetailsListener(invalidate);
	agi::signal::Connection selection = core.selectionController->AddSelectionListener(invalidate);
	agi::signal::Connection active = core.selectionController->AddActiveLineListener(invalidate);
	auto const answer = wxMessageBox(question, _("Motion Track"), wxYES_NO | icon, context->GetUI().parent);
	return answer == wxYES && !invalidated && generation == plan_generation;
}

void PlaneEditingSession::EndTracking() {
	if (!session || analyze_running_) return;
	auto const question = _("End tracking for the entire group? The track, layout and repairs will be discarded. "
							"Subtitles, including applied changes, will stay unchanged.");
	if (!ConfirmBindingChange(question, wxICON_QUESTION | wxNO_DEFAULT) || !session || analyze_running_) return;
	++analysis_generation;
	ClearSessionState(BindingReset::Unbound);
}

void PlaneEditingSession::UnbindActiveLine() {
	if (!session || analyze_running_ || stale_layout || edits.TemporaryLine() || apply_source_.Applied()) return;
	auto core = context->GetCore();
	auto const index = apply_source_.BoundIndex(core.selectionController->GetActiveLine());
	if (!index) return;
	auto const id = edits.At(*index).id;
	auto const row = apply_source_.Snapshot().lines.at(*index).row + 1;
	auto question = wxString::Format(_("Remove line %d from the tracked group? Its layout and repairs will be discarded. The subtitle text will stay unchanged."), row);
	if (edits.Lines().size() == 1) question += wxS("\n") + _("This is the last line. Tracking will end.");
	if (!ConfirmBindingChange(question, wxICON_QUESTION | wxNO_DEFAULT) || !session || analyze_running_ || edits.TemporaryLine() || stale_layout) return;
	if (!apply_source_.Unbind(*core.ass, id, core.project->Timecodes())) return;
	++analysis_generation;
	InvalidatePlanPreview();
	static_outlines.erase(id);
	if (apply_source_.Snapshot().lines.empty()) return ClearSessionState(BindingReset::Unbound);
	edits.Bind(apply_source_.BindingIds());
	binding_reset(BindingReset::Unbound);
	RefreshPlan();
}

void PlaneEditingSession::Apply() {
	if (!CanApplyTrack()) return;
	auto const output = plan;
	// Confirmation can pump document and selection changes. Keep only IDs
	// across that boundary, independently of which rows the plan will replace.
	auto current_input = [this] {
		auto core = context->GetCore();
		auto const *active = core.selectionController->GetActiveLine();
		aegisub::ass::LineVersion version{.document = core.subsController->GetDocumentGeneration(),
			.revision = core.subsController->GetDocumentRevision(), .line = active ? active->Id : 0, .context = plan_generation};
		return std::pair{version, core.selectionController->GetSortedSelectionIds()};
	};
	auto const requested = current_input();
	auto confirm = [&](wxString const& question, long icon) {
		return ConfirmBindingChange(question, icon) && output == plan && requested == current_input();
	};
	if (!output->held.empty() &&
		!confirm(_("Some frames have no tracking result. The preview holds the previous tracked position, or the first one for a leading gap. Apply these frames too?"), wxICON_WARNING))
		return;
	if (output->needs_confirmation() &&
		!confirm(wxString::Format(_("This will create %zu events.\nContinue?"), output->event_count), wxICON_QUESTION))
		return;
	if (!output->needs_manual_review.empty() &&
		!confirm(wxString::Format(_("%zu of the applied lines carry \\org or \\clip tags. A rotation origin or clip rectangle "
									"does not follow the tracked position. Text may wobble around a stale \\org or disappear "
									"outside a stale \\clip. Check these lines after applying.\n\nApply anyway?"),
								  output->needs_manual_review.size()), wxICON_WARNING))
		return;

	std::string message;
	try {
		auto *provider = context->GetCore().project->VideoProvider();
		if (output != plan || !CanApplyTrack() || !provider || !provider->GetRawVideoIdentity().Matches(last_identity)
			|| requested != current_input()) return;
		if (!InstallApplyPlan(*output, message))
			wxMessageBox(to_wx(message), _("Motion Track"), wxOK | wxICON_ERROR, context->GetUI().parent);
	}
	catch (MotionTrackApplyPublicationError const& error) {
		LogPublicationFailure(error.Cause());
		wxMessageBox(_("Motion tracking was applied, but a notification or display update failed. "
					   "The subtitle changes and undo history were committed. Do not retry Apply to recover from this error; "
					   "review the subtitles or use Undo."),
					 _("Motion Track"), wxOK | wxICON_ERROR, context->GetUI().parent);
	}
}

bool PlaneEditingSession::InstallApplyPlan(MotionTrackApplyPlan const& output, std::string& message) {
	auto core = context->GetCore();
	auto& ass = *core.ass;
	ApplyDiagnostic failure;
	auto prepared = apply_source_.Prepare(ass, output, core.project->Timecodes(), message, &failure);
	if (!prepared) {
		message = aegisub::plane_edit::DescribeApplyFailure(failure);
		return false;
	}
	auto& candidate = prepared->Candidate();
	int const type = candidate.PrepareCommit(AssFile::COMMIT_DIAG_TEXT |
											 AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_TIME);
	auto const& lines = prepared->Outputs();
	Selection selected;
	for (auto *line : lines)
		selected.insert(prepared->LiveLine(line));
	auto selection = core.selectionController->PrepareSelectionAndActive(
		std::move(selected), prepared->LiveLine(lines.front()));
	std::string const description = from_wx(_("Apply motion track"));
	int commit_id = -1;
	AssFileCommit const commit{.message = description, .commit_id = &commit_id, .single_line = nullptr, .type = type, .changed_lines = {}};
	candidate.Properties.active_row = lines.front()->Row;
	auto history = core.subsController->PrepareMotionTrackHistory(candidate, commit, lines, lines.front());
	prepared->Finalize(core.project->Timecodes());
	auto *frame = context->GetUI().frame;
	if (!frame)
		throw std::logic_error("Motion Apply requires its wx row-borrow owner");
	frame->RetireSubtitleRowBorrows();
	prepared->Install();
	edits.ClearHistory();
	core.selectionController->InstallSelection(selection);
	auto const save_generation = core.subsController->InstallMotionTrackHistory(std::move(history));
	try {
		ass.PublishCommit(commit, false);
		core.selectionController->PublishSelection(selection);
		core.subsController->PublishMotionTrackAutosave(save_generation);
		changed();
		RefreshVideoDisplay();
	}
	catch (...) {
		throw MotionTrackApplyPublicationError(std::current_exception());
	}
	return true;
}

void PlaneEditingSession::ExportDebug() {
	ApplyPlanInput input;
	std::vector<AssDialogue *> targets;
	if (!plan || !BuildApplyInput(input, targets))
		return;
	try {
		// Materialize before a modal can pump video/source change events and
		// invalidate the Analyze-time targets. Export never commits subtitles.
		auto const& ass = *context->GetCore().ass;
		auto snapshot = session->Capture();
		std::ostringstream buffer;
		WriteMotionTrackDebugBundle(buffer, ass, targets, input, *plan,
									snapshot.get(), GetAegisubShortVersionString());
		auto answer = wxMessageBox(
			_("The debug file contains the original selected subtitle text, font names, tracking samples and current apply settings.\n"
			  "It does not include video, audio, unrelated subtitles or project file paths.\n\n"
			  "Review subtitle content before sharing this file. Continue?"),
			_("Export Motion Track debug data"), wxYES_NO | wxICON_INFORMATION, context->GetUI().parent);
		if (answer != wxYES)
			return;
		wxFileDialog dialog(context->GetUI().parent, _("Export Motion Track debug data"), wxEmptyString,
							to_wx("motion-track-debug.json"), _("JSON files (*.json)|*.json"), wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
		if (dialog.ShowModal() != wxID_OK)
			return;
		agi::io::Save file(agi::fs::PathFromString(from_wx(dialog.GetPath())));
		file.Get() << buffer.str();
		file.Close();
	}
	catch (agi::Exception const& error) {
		LOG_E("plane/export") << error.GetMessage();
		wxMessageBox(_("Could not save tracking data. Check the destination and try again."), _("Motion Track"), wxOK | wxICON_ERROR, context->GetUI().parent);
	}
	catch (std::exception const& error) {
		LOG_E("plane/export") << error.what();
		wxMessageBox(_("Could not save tracking data. Check the destination and try again."), _("Motion Track"), wxOK | wxICON_ERROR, context->GetUI().parent);
	}
}

namespace {
std::optional<perspective::Quad> MeasureOutline(agi::Context *context, AssDialogue const& line, int frame, int time) {
	auto core = context->GetCore();
	auto *provider = core.project->VideoProvider();
	if (!provider || frame < 0 || time < static_cast<int>(line.Start) || time >= static_cast<int>(line.End)) return {};
	int width = 0, height = 0;
	core.ass->GetResolution(ScriptResolutionType::PlayRes, width, height);
	if (width <= 0 || height <= 0) return {};
	perspective::PerspectiveApplyContext capture;
	capture.frame_number = frame;
	capture.capture_time_ms = time;
	capture.play_resolution = {.width = static_cast<double>(width), .height = static_cast<double>(height)};
	capture.output_mapping = {.scale_x = static_cast<double>(provider->GetWidth()) / width, .scale_y = static_cast<double>(provider->GetHeight()) / height};
	capture.video_storage_resolution = perspective::Resolution{.width = static_cast<double>(provider->GetWidth()), .height = static_cast<double>(provider->GetHeight())};
	core.ass->GetLayoutResolution(width, height);
	if (width > 0 && height > 0) capture.layout_resolution = perspective::Resolution{.width = static_cast<double>(width), .height = static_cast<double>(height)};
	auto result = perspective::CapturePerspectiveSource(*core.ass, line, capture, &Automation4::CalculateTextExtents);
	if (!result || !result.source->current_quad) return {};
	auto quad = *result.source->current_quad;
	for (auto& p : quad) {
		p.x *= capture.output_mapping.scale_x;
		p.y *= capture.output_mapping.scale_y;
	}
	return quad;
}
}

bool PlaneEditingSession::IndependentLine(AssDialogue const& line) const {
	// Original IDs cover binding changes and current outputs include split events.
	return edits.CanWriteStatic(line.Id) && !apply_source_.BoundIndex(&line);
}

bool PlaneEditingSession::MatchesStatic(perspective::PerspectiveSourceFingerprint const& source) const {
	return perspective::MatchesPerspectiveSource(*context->GetCore().ass, source.context, source);
}

void PlaneEditingSession::SaveStaticOutline() {
	if (!static_source || !edits.CanWriteStatic(static_source->fingerprint.line.id)) return;
	auto const& source = static_source->fingerprint;
	if (edits.QuadEditor().IsModified() && MatchesStatic(source))
		static_outlines.insert_or_assign(source.line.id, SavedOutline{.source = source, .target = *edits.QuadEditor().Target()});
	else
		static_outlines.erase(source.line.id);
}

perspective::PerspectiveCaptureResult PlaneEditingSession::CaptureStatic(AssDialogue const& line,
	perspective::PerspectiveApplyContext const& capture) const {
	return perspective::CapturePerspectiveSource(*context->GetCore().ass, line, capture, &Automation4::CalculateTextExtents);
}

perspective::PerspectivePlanResult PlaneEditingSession::PlanStatic(
	perspective::PerspectiveApplyContext const& capture, perspective::PerspectiveOptions const& policy) const {
	using namespace perspective;
	return BuildPerspectiveMutationPlan(*context->GetCore().ass, capture, static_source.value(), edits.QuadEditor().Target().value(),
		perspective::PerspectiveMaxError, &Automation4::CalculateTextExtents,
		policy.scale_policy,
		policy.representation_policy,
		policy.decimal_places, policy.edge_anchor, policy.shape_tolerance, policy.best_fit);
}

std::string PlaneEditingSession::ApplyStatic(
	perspective::PerspectiveApplyContext const& capture, perspective::PerspectiveMutationPlan const& output,
	aegisub::SubtitleCommandSession& commands) {
	auto& file = *context->GetCore().ass;
	auto const resolved = perspective::ResolvePerspectiveMutationPlan(file, capture, output);
	if (!resolved) return aegisub::plane_edit::DescribePerspectiveFailure(resolved);
	if (analyze_running_ || !IndependentLine(*resolved.line))
		return from_wx(_("Remove the line from the tracked group before applying a static outline."));

	int revision = -1;
	std::exception_ptr failure;
	try {
		auto local = commands.BeginLocalCommit(aegisub::LocalCommitFeedback::ObserveSelf);
		aegisub::ass::PublishDialogueText(file, *resolved.line, output.ReplacementText(), from_wx(_("apply Perspective quad")), revision, commands.GetCommitId());
		commands.RememberCommitId(revision);
	}
	catch (...) {
		if (revision == -1) throw;
		failure = std::current_exception();
	}

	if (!failure) return {};
	// Publication may stop before the document listener runs or after it
	// schedules a refresh. Require an explicit layout update in either case.
	InvalidatePlanPreview();
	edits.QuadEditor().Clear();
	static_source.reset();
	static_checkpoint.reset();
	static_outlines.erase(output.LineId());
	LogPublicationFailure(failure);
	if (session) {
		layout_timer.Stop();
		stale_layout = true;
		try {
			changed();
		}
		catch (...) {
			// A failing UI listener must not hide the committed result.
			LogPublicationFailure(std::current_exception());
		}
	}
	return from_wx(_("Perspective was applied, but a notification or save failed. The subtitle changes are committed. Use Undo to revert them."));
}

void PlaneEditingSession::CaptureOutlines(std::vector<AssDialogue *> const& targets, bool fit, std::vector<bool> const& dirty) {
	using namespace perspective;
	if (!std::ranges::equal(targets, apply_source_.BindingIds(), {}, &AssDialogue::Id))
		throw std::logic_error("Outline targets do not match the captured binding");
	if (dirty.empty()) edits.Bind(apply_source_.BindingIds());
	auto const& fps = context->GetCore().project->Timecodes();
	for (size_t i = 0; i < targets.size(); ++i) {
		if (!dirty.empty() && !dirty[i]) continue;
		if (!dirty.empty()) edits.ForgetLineHistory(targets[i]->Id);
		auto const& line = *targets[i];
		auto const [start, end] = GetAssDialogueTimesForOutput(line.Start, line.End, AssTimeOutputMode::LegacyRounding);
		FrameInterval const frames{.first = fps.FrameAtTime(start, agi::vfr::Time::START), .last = fps.FrameAtTime(end, agi::vfr::Time::END)};
		if (static_cast<int>(line.End) > static_cast<int>(line.Start) && frames.last >= frames.first) {
			int const time = std::clamp(seed_time_ms, static_cast<int>(line.Start), static_cast<int>(line.End) - 1);
			if (auto outline = MeasureOutline(context, line, fps.FrameAtTime(time), time)) {
				edits.Measure(i, *outline, frames, fit);
				continue;
			}
		}
		edits.InvalidateMeasurement(i);
	}
}

void PlaneEditingSession::BindCurrentFrame() {
	auto core = context->GetCore();
	core.videoController->Stop();
	int const frame = core.videoController->GetPresentedFrameN();
	auto index = apply_source_.BoundIndex(core.selectionController->GetActiveLine());
	auto snap = CaptureForOverlay();
	if (!snap || !index || frame != core.videoController->GetFrameN() || !TargetAt(*index, frame)) return;
	if (!edits.BindFrame(*index, *snap, frame, options.channels)) return;
	static_outlines.erase(core.selectionController->GetActiveLine()->Id);
	RefreshPlan();
}

void PlaneEditingSession::UpdateLayout(bool automatic) {
	auto core = context->GetCore();
	if (!session || analyze_running_ || !stale_layout) return;
	layout_timer.Stop();
	auto const targets = automatic ? apply_source_.OriginalLines() : CollectApplyTargets(context);
	auto const previous = apply_source_.Snapshot();
	if (!apply_source_.RefreshLayout(*core.ass, targets, core.project->Timecodes(), session->Capture()->direction_domain)) {
		diagnostic = from_wx(_("Select the original clean lines before updating the layout."));
		changed();
		return;
	}
	auto const& current = apply_source_.Snapshot();
	std::vector<bool> dirty(targets.size());
	bool const styles_changed = current.script.styles != previous.script.styles;
	for (size_t i = 0; i < targets.size(); ++i) {
		auto const& a = previous.lines[i];
		auto const& b = current.lines[i];
		dirty[i] = !edits.At(i).reference || a.text != b.text || a.style != b.style || a.margins != b.margins
			|| a.start_ms != b.start_ms || a.end_ms != b.end_ms;
		if (!dirty[i] && styles_changed) {
			for (auto const& ref : aegisub::ass::GeometryStyleKeys(std::span(targets).subspan(i, 1))) {
				if (previous.script.styles.at(ref) != current.script.styles.at(ref)) {
					dirty[i] = true;
					break;
				}
			}
		}
	}
	CaptureOutlines(targets, fit_layout, dirty);
	stale_layout = false;
	RefreshPlan();
}

TrackDirection PlaneEditingSession::SelectedDirection() const {
	switch (direction) {
		case 0: return TrackDirection::Forward;
		case 1: return TrackDirection::Backward;
		default: return TrackDirection::Bidirectional;
	}
}

TrackModel PlaneEditingSession::SelectedModel() const {
	constexpr TrackModel models[]{TrackModel::Translation, TrackModel::Similarity,
								  TrackModel::Affine, TrackModel::Homography};
	return models[std::clamp(model, 0, 3)];
}

void PlaneEditingSession::InvalidatePlanPreview() {
	++plan_generation;
	plan.reset();
	plan_preview_.reset();
	issues.clear();
	issue.reset();
	plan_diagnostic.clear();
}

void PlaneEditingSession::JumpIssue(bool previous) {
	if (issues.empty()) return;
	diagnostic.clear();
	size_t const count = issues.size();
	issue = issue ? (*issue + (previous ? count - 1 : 1)) % count : previous ? count - 1
																			 : 0;
	auto *video = context->GetCore().videoController.get();
	video->Stop();
	video->JumpToFrame(issues[*issue].range.first);
	changed();
}

std::optional<perspective::Quad> PlaneEditingSession::TargetAt(size_t index, int frame, bool include_repair) const {
	auto snap = CaptureForOverlay();
	if (!snap || stale_layout) return {};
	return edits.TargetAt(index, *snap, frame, context->GetCore().project->Timecodes(), include_repair, options.channels);
}

void PlaneEditingSession::EditLayout(size_t index, int frame, perspective::Quad const& target, std::optional<FrameInterval> interval) {
	using aegisub::plane_edit::EditResult;
	auto snap = CaptureForOverlay();
	if (!snap || stale_layout || analyze_running_) return;
	if (auto const& draft = edits.At(index).rejected; draft && draft->frame != frame) {
		diagnostic = from_wx(wxString::Format(_("Correct frame %d or press Escape first."), draft->frame));
		changed();
		return;
	}
	ApplyPlanInput input;
	std::vector<AssDialogue *> targets;
	if (!BuildApplyInput(input, targets)) return;
	auto const result = edits.StageEdit(input, index, *snap, frame, target, interval, context->GetCore().project->Keyframes().Frames());
	switch (result) {
		case EditResult::Unavailable: return;
		case EditResult::InvalidOutline:
			InvalidatePlanPreview();
			edits.Reject(index, {.frame = frame, .target = target});
			diagnostic = from_wx(_("Keep the outline convex and its corners in order within the visible plane."));
			break;
		case EditResult::SceneBoundary: diagnostic = from_wx(_("Split the interval at the scene boundary first.")); break;
		case EditResult::OutsideAnchors: diagnostic = from_wx(_("Edit between the two fixed frames.")); break;
		case EditResult::Gap: diagnostic = from_wx(_("Choose a continuous visible interval without tracking loss.")); break;
		case EditResult::Ready: break;
	}
	if (result != EditResult::Ready) {
		changed();
		return;
	}
	diagnostic.clear();
	RebuildPlan(input, targets);
	edits.DiscardDraft(index);
	if (!plan->has_mutations() && plan->status != ApplyPlanStatus::IncompleteCoverage) {
		edits.Reject(index, {.frame = frame, .target = target});
	}
	else if (interval) {
		edits.SetRepair(index, std::move(input.repairs.at(index)));
	}
	else {
		static_outlines.erase(edits.At(index).id);
		edits.SetLayout(index, input.layouts.at(index), edits.At(index).binding_frame);
	}
	if (edits.HasRejected() && plan && plan->has_mutations())
		InvalidatePlanPreview();
	changed();
	RefreshVideoDisplay();
}

void PlaneEditingSession::RefreshPlan(bool preserve_feedback) {
	if (!preserve_feedback) diagnostic.clear();
	ApplyPlanInput input;
	std::vector<AssDialogue *> targets;
	if (!analyze_running_ && !edits.HasRejected() && BuildApplyInput(input, targets))
		RebuildPlan(input, targets);
	else if (!edits.HasRejected())
		InvalidatePlanPreview();
	changed();
	RefreshVideoDisplay();
}

void PlaneEditingSession::RebuildPlan(ApplyPlanInput& input, std::vector<AssDialogue *> const& targets) {
	{
		perf_trace::VideoUiDurationScope trace("motion.plan_and_projection");
		auto candidate = std::make_shared<MotionTrackApplyPlan>(BuildApplyPlan(*context->GetCore().ass, targets, input));
		InvalidatePlanPreview();
		plan = std::move(candidate);
		auto collect = [&](auto const& groups, bool held) {
			for (auto const& group : groups) {
				auto const index = std::ranges::find(targets, group.source) - targets.begin();
				for (auto range : group.ranges) issues.push_back({.line = static_cast<size_t>(index), .range = range, .held = held});
			}
		};
		collect(plan->held, true);
		collect(plan->uncovered, false);
		std::ranges::stable_sort(issues, {}, [](Issue const& item) { return item.range.first; });
		if (plan->has_mutations()) {
			if (!plan->can_publish()) {
				plan_diagnostic = aegisub::plane_edit::DescribeApplyFailure(plan->diagnostic);
			}
			auto preview = aegisub::visual_motion_track::BuildPlanPreview(*plan,
																		  last_identity.width, last_identity.height, input.script_width, input.script_height);
			// The planner omits rows outside the direction domain. Preserve the
			// original binding ordinal across those gaps and after Apply splits.
			std::vector<size_t> indices;
			for (auto const& line : plan->lines)
				indices.push_back(std::ranges::find(targets, line.source) - targets.begin());
			for (auto const& outline : ProjectPlan(*context->GetCore().ass, *plan, input))
				preview->outlines[outline.frame][indices[outline.line]] = outline.quad;
			plan_preview_ = std::move(preview);
		}
		else if (plan->status != ApplyPlanStatus::IncompleteCoverage)
			plan_diagnostic = aegisub::plane_edit::DescribeApplyFailure(plan->diagnostic, plan->geometry_issue ? &*plan->geometry_issue : nullptr);
	}
}

void PlaneEditingSession::RefreshVideoDisplay() {
	if (auto *display = context->GetUI().videoDisplay)
		display->Render();
}

std::shared_ptr<const MotionTrackSnapshot>
PlaneEditingSession::CaptureForOverlay() const {
	return session ? session->Capture() : nullptr;
}

void PlaneEditingSession::SetOverlayRoi(SamplingRegion const& region, bool reanchor) {
	roi_draft = region;
	if (reanchor) {
		ReanchorRoiToPresentedFrame();
		roi_changed = session != nullptr;
	}
}

void PlaneEditingSession::ReanchorRoiToPresentedFrame() {
	auto snap = session ? session->Capture() : nullptr;
	roi_anchor_ =
		snap ? RideAnchorAtFrame(
				   *snap, context->GetCore().videoController->GetPresentedFrameN())
			 : RoiRideAnchor{};
}
