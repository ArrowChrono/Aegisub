#pragma once

// All mutable working state is touched only
// on the calling (progress-task) thread; consumers read an atomically
// published immutable snapshot.

#include "apply_plan.h"
#include "frame_reader.h"
#include "types.h"
#include "../video/provider_lease.h"

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace aegisub::motion_track {
using aegisub::VideoProviderLeaseState;

enum class AnalyzeStage : std::uint8_t { None,
										 Read,
										 Initialize,
										 Step };

struct AnalyzeStopDetail {
	AnalyzeStage stage = AnalyzeStage::None;
	int frame = -1;
	std::optional<TrackDirection> direction;
	TrackFailureReason failure = TrackFailureReason::None;
};

/// Immutable snapshot published after every committed batch / reset /
/// invalidation. Deep-copies everything; safe to hold across publishes.
struct MotionTrackSnapshot {
	std::uint64_t revision = 0;
	RoiRect roi;
	int origin_seed_frame = -1;
	double origin_center_x = 0.0, origin_center_y = 0.0;
	int backend_seed_frame = -1;
	FrameInterval decode_interval;
	FrameInterval direction_domain;
	TrackDirection direction = TrackDirection::Bidirectional;
	TrackModel model = TrackModel::Translation;
	std::vector<TrackSample> samples; // ascending by frame; use FindSample
	/// Fade intervals derived from the samples' visibility curve (both arms;
	/// reuses the shared visibility fit -- see session.cpp).
	/// Default-constructed (all-undetected) until a run completes and after
	/// Invalidate / re-seeding.
	FadeInterval fade_interval;
	int success_count = 0;
	int failure_count = 0;
	bool analyze_running = false;
	AnalyzeStopReason stop_reason = AnalyzeStopReason::None;
	AnalyzeStopDetail stop_detail;
	std::uint64_t provider_generation = 0;
	std::string backend_name;
	std::string diagnostic_message;
	int storage_width = 0;
	int storage_height = 0;

	// Retracking may bridge lost samples. Manual line edits also require continuous coverage.
	[[nodiscard]] bool CanRepair(FrameInterval range) const;
};

/// Apply and Continue must use the same model and direction as the analyzed
/// samples. Changing a control does not reinterpret an existing trajectory.
inline bool MotionTrackSettingsMatch(MotionTrackSnapshot const& snapshot,
									 TrackDirection direction, TrackModel model) {
	return snapshot.direction == direction && snapshot.model == model;
}

struct SessionDomains {
	FrameInterval decode_interval;  // inclusive
	FrameInterval direction_domain; // inclusive
	int video_frame_count = 0;
	int storage_width = 0;
	int storage_height = 0;
	/// 0 = backend/doc default; tests may pin a smaller capture radius.
	int search_radius_override = 0;
};

/// The ride transform at one frame. The sampling ROI is expressed in the
/// coordinate space of the frame it was last edited at; the anchor is that
/// frame's tracked center (absolute storage) and centered warp, and makes the
/// ROI's space concrete. Invalid when the frame has no Ok sample -- the ROI
/// is then plain storage coordinates and no riding mapping is defined.
struct RoiRideAnchor {
	bool valid = false;
	int frame = -1;
	double center_x = 0.0;
	double center_y = 0.0;
	/// Linear part of the sample's transform; identity for Translation.
	double m00 = 1.0, m01 = 0.0, m10 = 0.0, m11 = 1.0;
	/// Projective denominator of the center-relative warp.
	double p = 0.0, q = 0.0;
};

/// From the anchor frame to absolute storage pixels, before ROI or ASS rounding.
[[nodiscard]] std::optional<TrackTransform> RelativeStorageTransform(
	TrackSample const& sample, RoiRideAnchor const& anchor, TrackModel model);

/// Map the source outline into reference storage coordinates so its projection
/// on the line's binding frame matches the user's unrounded target.
[[nodiscard]] std::optional<TrackTransform> BindOutline(MotionTrackSnapshot const& track, int frame,
	perspective::Quad const& source, perspective::Quad const& target);

RoiRideAnchor RideAnchorAtFrame(MotionTrackSnapshot const& snap, int frame);

/// Anchor for a Continue/reseed: the new seed center in storage, with the
/// centered warp of the Ok sample nearest `frame` (identity when there is
/// none, or for Translation). The manual seed sample carries that warp
/// part, so the overlay/spin ROI — already in storage at the seed frame —
/// must be pinned to it rather than to identity.
RoiRideAnchor ReseedRoiAnchor(MotionTrackSnapshot const& snap, int frame,
							  double center_x, double center_y);

struct SamplingRegion {
	RoiRect bounds;
	std::optional<perspective::Quad> quad;
};

[[nodiscard]] std::optional<SamplingRegion> QuadRegion(perspective::Quad const& corners, perspective::GeometryError *error = nullptr);
/// Map the region from its anchor, keeping the original if either pose is unavailable.
[[nodiscard]] SamplingRegion MapRegionToFrame(MotionTrackSnapshot const& snap, int frame,
	SamplingRegion const& region, RoiRideAnchor const& anchor);

struct AnalyzeRunHooks {
	// Also polled on the provider worker during synchronous window reads.
	std::function<bool()> user_cancelled;
	std::function<void(int done, int total)> progress; // optional
	std::function<void(char const *phase, double milliseconds)> observe_duration;
};

/// Result of the pre-flight range checks.
enum class RangeCheck {
	Ok,
	NeedsConfirmation, // decode span > 1500 frames
	TooLong,           // decode span > 10000 frames -> refuse
};

/// Range cap used by the session and the dialog so Analyze can refuse a
/// TooLong span (or ask before a long run) without constructing a session
/// or touching an existing one.
RangeCheck CheckDecodeInterval(FrameInterval interval);

struct IntervalCandidate {
	std::uint64_t revision = 0;
	FrameInterval interval;
	int worst_frame = -1;
	double disagreement = 0;
	std::vector<TrackSample> samples;
};

IntervalCandidate CompareInterval(MotionTrackSnapshot const& accepted, MotionTrackSnapshot const& forward,
	MotionTrackSnapshot const& backward, FrameInterval interval, std::vector<perspective::Vec2> const& corners, double limit);

class MotionTrackSession {
	public:
	/// Fork accepted samples before reseeding. Only a successful run replaces the original.
	std::unique_ptr<MotionTrackSession> ContinueTracking() const;
	std::unique_ptr<MotionTrackSession> IntervalArm(FrameInterval interval, TrackDirection direction, SamplingRegion const& region) const;
	bool AcceptInterval(IntervalCandidate const& candidate);
	MotionTrackSession(SessionDomains domains, RoiRect roi,
					   TrackDirection direction, TrackModel model);

	RangeCheck CheckRange() const;

	/// Origin seed: first successful Analyze fixes it; Continue never moves
	/// it. Backend seed: where Reset happens; Continue moves this.
	/// Continue flow: the caller moves/redraws the ROI onto the object at
	///  (mirroring the user dragging the box), then seeds there.
	/// Returns the anchor matching this session's new seed. A fresh session
	/// returns identity; Continue retains the accumulated tracked shape.
	RoiRideAnchor SetBackendSeed(int frame, SamplingRegion const& region);
	RoiRideAnchor SetBackendSeed(int frame, RoiRect roi, double center_x, double center_y);
	int BackendSeedFrame() const { return backend_seed_frame_; }

	/// Runs the analyze protocol on the current thread (the progress-task
	/// thread). Commits per-batch deltas transactionally and republishes the
	/// snapshot after each commit. Returns the terminal stop reason.
	///
	/// Stop-reason aggregation across arms (Bidirectional runs two):
	///  - hard stops (user cancel, provider changed, decode error, backend
	///    error) abort the remaining arm;
	///  - soft stops (Completed, ConsecutiveFailures) only end their own arm;
	///  - a hard stop wins over ConsecutiveFailures, which wins over plain
	///    Completed.
	/// Fetch failures keep the committed prefix (matching cancellation);
	/// only a provider change invalidates the whole trajectory.
	///
	/// Consumes `lease_handle`: it is released before returning, on every
	/// path, so a provider retirement waiting in WaitForLeaseDrain is not
	/// held up by a finished run. Continue re-acquires a fresh handle.
	AnalyzeStopReason RunAnalyze(MotionFrameReader& reader,
								 TrackerBackend& backend,
								 VideoProviderLeaseState::Handle& lease_handle,
								 AnalyzeRunHooks hooks);

	/// Clears all samples and re-derives origin from the next successful run.
	void Invalidate(AnalyzeStopReason reason, std::string message, AnalyzeStopDetail detail = {});

	AnalyzeStopReason LastStopReason() const { return last_stop_; }

	std::shared_ptr<const MotionTrackSnapshot> Capture() const {
		return published_.load();
	}

	private:
	struct DirectionState {
		bool has_center = false;
		double last_x = 0.0, last_y = 0.0;
		double v_pred_x = 0.0, v_pred_y = 0.0; // EMA of accepted velocities
		double prev_x = 0.0, prev_y = 0.0;
		bool has_prev = false;
		/// Seed-relative shape of the last accepted step, reset on re-seed.
		TrackTransform last_transform;
		int consecutive_failures = 0;
	};

	SessionDomains domains_;
	RoiRect roi_;
	std::optional<perspective::Quad> seed_region_;
	TrackDirection direction_;
	TrackModel model_;

	// Working state (analyze-thread confined).
	int origin_seed_frame_ = -1;
	double origin_center_x_ = 0.0, origin_center_y_ = 0.0;
	bool has_origin_ = false;
	int backend_seed_frame_ = -1;
	double backend_seed_x_ = 0.0, backend_seed_y_ = 0.0;
	/// Center-relative warp at the nearest accepted reseed frame. Compose
	/// template-relative step * base to preserve the origin reference.
	TrackTransform reseed_base_;
	DirectionState fwd_, back_;
	std::vector<TrackSample> samples_;
	/// Fade intervals extracted from samples_ at the end of the last
	/// completed run (ExtractFadeInterval); cleared on Invalidate and
	/// re-seeding because the curve around a new seed is not measured yet.
	FadeInterval fade_interval_;

	std::uint64_t revision_ = 0;
	std::atomic<std::shared_ptr<const MotionTrackSnapshot>> published_;
	AnalyzeStopReason last_stop_ = AnalyzeStopReason::None;
	AnalyzeStopDetail stop_detail_;
	std::string diagnostic_;
	std::string backend_name_; ///< from TrackerBackend::Name(), set per run
	/// Lease generation of the run that produced the current samples, taken
	/// from the handle RunAnalyze was given. 0 until the first run.
	std::uint64_t provider_generation_ = 0;

	void WriteSeedSample();
	void CommitSamples(std::vector<TrackSample> batch);
	void Publish(bool running);
	/// Derives the fade-in/-out intervals from the committed visibility
	/// curve around the backend seed (the fully-visible anchor). Reuses
	/// the shared visibility fit with the parameter
	/// conventions dialog_align's key-point scan uses (plateau and
	/// confirmation sample counts, low-signal early stop, capped fit
	/// window); see the constants in session.cpp.
	static FadeInterval ExtractFadeInterval(
		std::vector<TrackSample> const& samples, int seed_frame);
	static double EffectiveRadius(int roi_max_side);
	int SearchRadiusForRoi() const;
};

/// Copies the published trajectory fields a planner run needs. Does not
/// touch script resolution, timecodes, seed time, or apply options — those
/// come from the file/video/UI. Always copies `fade_interval` so the
/// dialog's "Write \\fad from fade" checkbox has data to apply.
void FillApplyInputFromSnapshot(ApplyPlanInput& input,
								MotionTrackSnapshot const& snap);

} // namespace aegisub::motion_track
