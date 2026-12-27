#include "session.h"

#include "../video_analysis/gray_convert.h"
#include "../video_analysis/visibility.h"
#include "../geometry/perspective_quad_geometry.h"

#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>

namespace aegisub::motion_track {

TrackSample const* FindSample(
	std::vector<TrackSample> const& samples, int frame) {
	auto it = std::ranges::lower_bound(samples, frame, {}, &TrackSample::frame);
	if (it != samples.end() && it->frame == frame) {
		return &*it;
	}
	return nullptr;
}

namespace {
constexpr int kConfirmFrames = 1500;
constexpr int kRejectFrames = 10000;
constexpr int kMaxConsecutiveFailures = 3;
constexpr int kMaxSearchRadius = 256;

// The next crop depends on estimates we have not computed yet. Reserve the
// largest supported crop and template, including two possible reductions.
std::uint64_t GrayWorkspace(TrackModel model, RoiRect roi, int width, int height) {
	auto const pyramid = [](std::uint64_t w, std::uint64_t h) {
		return (w * h) + ((w / 2) * (h / 2)) + ((w / 4) * (h / 4));
	};
	auto const extent = [&](int side, int storage) {
		std::int64_t const span = model == TrackModel::Translation ? side : (2LL * std::max(side, storage)) + 1;
		return std::min<std::int64_t>(span + (2 * kMaxSearchRadius), std::numeric_limits<int>::max());
	};
	auto const previous = model == TrackModel::Translation ? static_cast<std::uint64_t>(roi.w) * roi.h : 0;
	// Cropping overlaps the full window. Its consumed frame is released
	// before building lower-resolution levels of the search image.
	std::uint64_t const w = extent(roi.w, width);
	std::uint64_t const h = extent(roi.h, height);
	auto const reduced = pyramid(w, h) - (w * h);
	auto const released = static_cast<std::uint64_t>(width) * height;
	return previous + pyramid(roi.w, roi.h) + (w * h) + (reduced - std::min(reduced, released));
}

TrackTransform Multiply(TrackTransform const& a, TrackTransform const& b) {
	TrackTransform result;
	result.matrix.fill(0);
	for (int row = 0; row < 3; ++row)
		for (int col = 0; col < 3; ++col)
			for (int k = 0; k < 3; ++k)
				result.matrix[static_cast<size_t>(row) * 3 + col] += a.matrix[static_cast<size_t>(row) * 3 + k] * b.matrix[static_cast<size_t>(k) * 3 + col];
	return result;
}

TrackTransform Position(TrackTransform shape, double dx, double dy) {
	for (int col = 0; col < 3; ++col) {
		shape.matrix[col] += dx * shape.matrix[6 + col];
		shape.matrix[3 + col] += dy * shape.matrix[6 + col];
	}
	return shape;
}

TrackTransform Centered(TrackSample const& sample, double origin_x, double origin_y) {
	auto shape = Position(sample.transform, origin_x - sample.center_x, origin_y - sample.center_y);
	shape.matrix[2] = shape.matrix[5] = 0;
	return shape;
}

// --- Fade interval extraction, phase B ------------------------------------
// Parameter conventions mirror dialog_align's key-point fade scan
// (FindKeyPointRange in async_video_provider.cpp), so the same fitting
// machinery sees the same shapes it was tuned on:
//   - plateau / confirmation sample count 4 (plateau_samples /
//     plateau_confirmation there);
//   - low-signal early stop after 4 consecutive samples at or below 8% of
//     the plateau level (low_signal_confirmation and the 0.08 factor);
//   - the outward fit window is capped at 240 samples (dialog_align's
//     max_fade_frames absolute clamp; its 2000 ms derivation needs
//     timecodes, which the frame-domain session does not have).
constexpr int kFadePlateauSamples = 4;
constexpr int kFadeLowSignalConfirmation = 4;
constexpr double kFadeLowSignalFraction = 0.08;
constexpr int kFadeMaxFitFrames = 240;
constexpr int kFadeMinOutsideSamples = 3;

AnalyzeStopReason StopReasonFromFrameRead(FrameReadStatus status) {
	switch (status) {
		case FrameReadStatus::Ok:
			return AnalyzeStopReason::None;
		case FrameReadStatus::ProviderChanged:
			return AnalyzeStopReason::ProviderChanged;
		case FrameReadStatus::FrameUnavailable:
			return AnalyzeStopReason::FrameUnavailable;
		case FrameReadStatus::DecodeError:
			return AnalyzeStopReason::DecodeError;
		default:
			return AnalyzeStopReason::Error;
	}
}

TrackSample const *NearestOkSample(std::vector<TrackSample> const& samples,
								   int frame) {
	TrackSample const *base = nullptr;
	for (auto const& s : samples) {
		if (s.status != TrackStatus::Ok)
			continue;
		if (!base || std::abs(s.frame - frame) < std::abs(base->frame - frame))
			base = &s;
	}
	return base;
}
} // namespace

RangeCheck CheckDecodeInterval(FrameInterval interval) {
	int const span = interval.last - interval.first + 1;
	if (span > kRejectFrames)
		return RangeCheck::TooLong;
	if (span > kConfirmFrames)
		return RangeCheck::NeedsConfirmation;
	return RangeCheck::Ok;
}

MotionTrackSession::MotionTrackSession(SessionDomains domains, RoiRect roi,
									   TrackDirection direction,
									   TrackModel model)
	: domains_(domains), roi_(roi), direction_(direction), model_(model) {
	Publish(false);
}

std::unique_ptr<MotionTrackSession> MotionTrackSession::ContinueTracking() const {
	auto next = std::make_unique<MotionTrackSession>(domains_, roi_, direction_, model_);
	next->samples_ = samples_;
	next->origin_seed_frame_ = origin_seed_frame_;
	next->origin_center_x_ = origin_center_x_;
	next->origin_center_y_ = origin_center_y_;
	next->has_origin_ = has_origin_;
	next->revision_ = revision_;
	next->Publish(false);
	return next;
}

bool MotionTrackSnapshot::CanRepair(FrameInterval range) const {
	if (range.first < 0 || range.first < direction_domain.first || range.last > direction_domain.last ||
		range.last - range.first < 2) return false;
	for (int frame : {range.first, range.last}) {
		auto const *sample = FindSample(samples, frame);
		if (!sample || sample->status != TrackStatus::Ok) return false;
	}
	return true;
}

std::unique_ptr<MotionTrackSession> MotionTrackSession::IntervalArm(FrameInterval interval, TrackDirection direction, SamplingRegion const& region) const {
	if (direction == TrackDirection::Bidirectional || !Capture()->CanRepair(interval)) return {};
	auto domains = domains_;
	domains.direction_domain = domains.decode_interval = interval;
	auto arm = std::make_unique<MotionTrackSession>(domains, region.bounds, direction, model_);
	arm->SetBackendSeed(direction == TrackDirection::Forward ? interval.first : interval.last, region);
	return arm;
}

IntervalCandidate CompareInterval(MotionTrackSnapshot const& accepted, MotionTrackSnapshot const& forward,
	MotionTrackSnapshot const& backward, FrameInterval interval, std::vector<perspective::Vec2> const& corners, double limit) {
	using namespace perspective;
	IntervalCandidate result{.revision = accepted.revision, .interval = interval};
	if (corners.empty() || !std::isfinite(limit) || limit <= 0 || !accepted.CanRepair(interval) ||
		forward.stop_reason != AnalyzeStopReason::Completed || backward.stop_reason != AnalyzeStopReason::Completed ||
		forward.model != accepted.model || backward.model != accepted.model ||
		forward.origin_seed_frame != interval.first || backward.origin_seed_frame != interval.last) return result;
	auto absolute = [](MotionTrackSnapshot const& track, int frame) -> std::optional<Matrix3> {
		auto const *sample = FindSample(track.samples, frame);
		if (!sample) return {};
		auto h = RelativeStorageTransform(*sample, {.valid = true, .center_x = track.origin_center_x,
			.center_y = track.origin_center_y}, track.model);
		if (!h) return {};
		return Matrix3(h->matrix);
	};
	auto const first = absolute(accepted, interval.first), last = absolute(accepted, interval.last);
	if (!first || !last) return result;
	Matrix3 const origin({1, 0, accepted.origin_center_x, 0, 1, accepted.origin_center_y, 0, 0, 1});
	auto const inverse = origin.Inverse();
	if (!inverse) return result;
	double forward_error = 0, backward_error = 0;
	std::vector<TrackSample> left, right;
	for (int frame = interval.first; frame <= interval.last; ++frame) {
		auto f = absolute(forward, frame), b = absolute(backward, frame);
		if (!f || !b) {
			result.worst_frame = frame;
			return result;
		}
		// Each arm measures motion about its own ROI center. Compose in absolute
		// storage coordinates before returning to the original seed convention.
		Homography const a(*f * *first), z(*b * *last);
		for (auto corner : corners) {
			auto p = a.Map(corner), q = z.Map(corner);
			if (!p || !q) return result;
			double const distance = std::hypot(p->x - q->x, p->y - q->y);
			if (frame == interval.first) backward_error = std::max(backward_error, distance);
			if (frame == interval.last) forward_error = std::max(forward_error, distance);
			if (distance > result.disagreement) {
				result.disagreement = distance;
				result.worst_frame = frame;
			}
		}
		if (frame == interval.first || frame == interval.last) continue;
		auto append = [&](auto& samples, MotionTrackSnapshot const& track, Homography const& h) {
			auto sample = *FindSample(track.samples, frame);
			// Interval arms use different reference frames from the accepted track.
			sample.defocus = -1;
			auto m = (*inverse * h.Matrix() * origin).Values();
			if (!std::isfinite(m[8]) || std::abs(m[8]) < 1e-12) return false;
			double const w = m[8];
			for (double& v : m) v /= w;
			sample.transform.matrix = m;
			sample.center_x = accepted.origin_center_x + m[2];
			sample.center_y = accepted.origin_center_y + m[5];
			samples.push_back(sample);
			return true;
		};
		if (!append(left, forward, a) || !append(right, backward, z)) return result;
	}
	if (result.disagreement <= limit) result.samples = forward_error <= backward_error ? std::move(left) : std::move(right);
	return result;
}

bool MotionTrackSession::AcceptInterval(IntervalCandidate const& candidate) {
	if (candidate.revision != revision_ || candidate.samples.empty() ||
		!Capture()->CanRepair(candidate.interval) ||
		candidate.interval.last - candidate.interval.first - 1 != static_cast<int>(candidate.samples.size())) return false;
	int expected = candidate.interval.first;
	for (auto const& sample : candidate.samples)
		if (sample.frame != ++expected || sample.status != TrackStatus::Ok || sample.model != model_) return false;
	CommitSamples(candidate.samples);
	fade_interval_ = ExtractFadeInterval(samples_, backend_seed_frame_);
	Publish(false);
	return true;
}

RangeCheck MotionTrackSession::CheckRange() const {
	return CheckDecodeInterval(domains_.decode_interval);
}

void MotionTrackSession::DirectionState::Accept(TrackStepResult const& step, TrackModel model) {
	double const vx = step.candidate_center_x - last_x;
	double const vy = step.candidate_center_y - last_y;
	if (model == TrackModel::Similarity) {
		// Extrapolate only consecutive measurements. A failed frame breaks
		// the velocity history even if the next measurement succeeds.
		if (consecutive_failures == 0) {
			auto const& m = step.transform.matrix;
			double const da = m[0] - last_transform.matrix[0];
			double const db = m[3] - last_transform.matrix[3];
			double const scale = std::hypot(m[0], m[3]);
			double const change = std::hypot(da, db);
			double const factor = change > .1 * scale ? .1 * scale / change : 1;
			double const a = m[0] + (factor * da);
			double const b = m[3] + (factor * db);
			// Compare velocities at the same magnification, then project the
			// extrapolated displacement into the next frame's pixel scale.
			double const prior_scale = std::hypot(last_transform.matrix[0], last_transform.matrix[3]);
			double const next_scale = std::hypot(a, b);
			auto predict = [&](double speed, double prior) {
				double const limit = std::abs(speed) * .5;
				double const acceleration = speed - (prior * scale / prior_scale);
				return std::clamp((speed + std::clamp(acceleration, -limit, limit)) * next_scale / scale, -96., 96.);
			};
			prediction = SimilarityPose{.center_x = step.candidate_center_x + predict(vx, v_pred_x),
				.center_y = step.candidate_center_y + predict(vy, v_pred_y), .a = a, .b = b};
		}
		v_pred_x = consecutive_failures == 0 ? vx : 0;
		v_pred_y = consecutive_failures == 0 ? vy : 0;
	}
	else {
		// A held fade re-reports the same center, decaying the search velocity.
		v_pred_x = .5 * (v_pred_x + vx);
		v_pred_y = .5 * (v_pred_y + vy);
	}
	last_x = step.candidate_center_x;
	last_y = step.candidate_center_y;
	last_transform = step.transform;
	consecutive_failures = 0;
}

RoiRideAnchor MotionTrackSession::SetBackendSeed(int frame, SamplingRegion const& region) {
	auto const roi = region.bounds;
	auto const anchor = SetBackendSeed(frame, roi, roi.x + ((roi.w - 1) * 0.5), roi.y + ((roi.h - 1) * 0.5));
	seed_region_ = region.quad;
	return anchor;
}

RoiRideAnchor MotionTrackSession::SetBackendSeed(int frame, RoiRect roi, double center_x, double center_y) {
	seed_region_.reset();
	// A new seed defines a different sharp reference, even on Continue.
	for (auto& sample : samples_) sample.defocus = -1;
	auto const anchor = ReseedRoiAnchor(*Capture(), frame, center_x, center_y);
	roi_ = roi;
	backend_seed_frame_ = frame;
	backend_seed_x_ = center_x;
	backend_seed_y_ = center_y;
	// The next run rebuilds the backend template from the reseed frame's
	// pixels in their current pose, so the backend reports steps relative to
	// that pose -- not relative to the original seed. Remember the old
	// trajectory's accumulated centered warp at the Ok sample nearest the new
	// seed (identity when there is none) so WriteSeedSample and RunAnalyze
	// can compose it back in and published samples stay origin-relative.
	// Captured before the seed-frame sample is erased below.
	reseed_base_ = {};
	if (TrackSample const *base = NearestOkSample(samples_, frame))
		reseed_base_ = Centered(*base, origin_center_x_, origin_center_y_);
	// Continue replaces whatever sample sat on the seed frame with the manual
	// Ok seed written at the start of the next run.
	samples_.erase(
		std::remove_if(samples_.begin(), samples_.end(),
					   [frame](TrackSample const& s) { return s.frame == frame; }),
		samples_.end());
	fwd_ = DirectionState{};
	back_ = DirectionState{};
	fwd_.last_x = center_x;
	fwd_.last_y = center_y;
	back_ = fwd_;
	// The visibility curve around the new seed is not measured yet; the
	// next run's completion repopulates it.
	fade_interval_ = FadeInterval{};
	Publish(false);
	return anchor;
}

void MotionTrackSession::Invalidate(AnalyzeStopReason reason,
									std::string message, AnalyzeStopDetail detail) {
	stop_detail_ = detail;
	samples_.clear();
	// With the samples gone there is no trajectory left to measure a reseed
	// base against; the next run re-derives everything from a fresh seed.
	reseed_base_ = {};
	has_origin_ = false;
	fade_interval_ = FadeInterval{};
	last_stop_ = reason;
	diagnostic_ = std::move(message);
	Publish(false);
}

void MotionTrackSession::WriteSeedSample() {
	TrackSample seed;
	seed.frame = backend_seed_frame_;
	seed.model = model_;
	seed.status = TrackStatus::Ok;
	seed.confidence = 1.0;
	seed.center_x = backend_seed_x_;
	seed.center_y = backend_seed_y_;
	// The seed is its own fully-visible reference for the fade slice.
	seed.fade_visibility = 1.0;
	if (!has_origin_) {
		has_origin_ = true;
		origin_seed_frame_ = backend_seed_frame_;
		origin_center_x_ = backend_seed_x_;
		origin_center_y_ = backend_seed_y_;
	}
	seed.transform = Position(reseed_base_, backend_seed_x_ - origin_center_x_,
							  backend_seed_y_ - origin_center_y_);
	auto it = std::lower_bound(
		samples_.begin(), samples_.end(), seed.frame,
		[](TrackSample const& s, int f) { return s.frame < f; });
	if (it != samples_.end() && it->frame == seed.frame)
		*it = seed;
	else
		samples_.insert(it, seed);
}

void MotionTrackSession::CommitSamples(std::vector<TrackSample> batch) {
	// Replace any existing samples at the batch's frames: Continue can
	// re-track frames an earlier run already committed, and the fresh
	// estimate must win — duplicates would leave FindSample returning the
	// stale entry.
	for (auto const& s : batch) {
		auto it = std::lower_bound(
			samples_.begin(), samples_.end(), s.frame,
			[](TrackSample const& e, int f) { return e.frame < f; });
		if (it != samples_.end() && it->frame == s.frame)
			samples_.erase(it);
	}
	for (auto& s : batch)
		samples_.push_back(std::move(s));
	std::sort(samples_.begin(), samples_.end(),
			  [](TrackSample const& a, TrackSample const& b) {
				  return a.frame < b.frame;
			  });
}

void MotionTrackSession::Publish(bool running) {
	auto snapshot = std::make_shared<MotionTrackSnapshot>();
	snapshot->revision = ++revision_;
	snapshot->roi = roi_;
	snapshot->origin_seed_frame = origin_seed_frame_;
	snapshot->origin_center_x = origin_center_x_;
	snapshot->origin_center_y = origin_center_y_;
	snapshot->backend_seed_frame = backend_seed_frame_;
	snapshot->decode_interval = domains_.decode_interval;
	snapshot->direction_domain = domains_.direction_domain;
	// A one-way run never requests the opposite arm. Keep earlier seeds on
	// Continue, but leave the far endpoint intact so a premature stop is visible.
	if (!samples_.empty()) {
		if (direction_ == TrackDirection::Forward)
			snapshot->direction_domain.first = std::max(snapshot->direction_domain.first, samples_.front().frame);
		else if (direction_ == TrackDirection::Backward)
			snapshot->direction_domain.last = std::min(snapshot->direction_domain.last, samples_.back().frame);
	}
	snapshot->direction = direction_;
	snapshot->model = model_;
	snapshot->samples = samples_;
	snapshot->fade_interval = fade_interval_;
	snapshot->analyze_running = running;
	snapshot->stop_reason = last_stop_;
	snapshot->stop_detail = stop_detail_;
	snapshot->diagnostic_message = diagnostic_;
	snapshot->storage_width = domains_.storage_width;
	snapshot->storage_height = domains_.storage_height;
	for (auto const& s : snapshot->samples) {
		if (s.status == TrackStatus::Ok)
			++snapshot->success_count;
		else if (s.status == TrackStatus::Failed)
			++snapshot->failure_count;
	}
	if (backend_name_.empty())
		backend_name_ = "ncc-pyramid";
	snapshot->backend_name = backend_name_;
	snapshot->provider_generation = provider_generation_;
	published_.store(std::move(snapshot));
}

AnalyzeStopReason MotionTrackSession::RunAnalyze(
	MotionFrameReader& reader, TrackerBackend& backend,
	VideoProviderLeaseState::Handle& lease_handle, AnalyzeRunHooks hooks) {
	// The run owns the lease: whoever passed it in gets it back released, on
	// every exit path. Doing this only at the bottom leaked the lease through
	// the range-check and seed-transaction early returns, and WaitForLeaseDrain
	// would then block until the dialog closed.
	auto release_lease =
		agi::make_scope_exit([&] { lease_handle.Release(); });
	last_stop_ = AnalyzeStopReason::None;
	stop_detail_ = {};
	diagnostic_.clear();
	provider_generation_ = lease_handle.Generation();
	using Clock = std::chrono::steady_clock;
	auto start_timer = [&] { return hooks.observe_duration ? Clock::now() : Clock::time_point{}; };
	auto report = [&](char const *phase, Clock::time_point start) {
		if (hooks.observe_duration)
			hooks.observe_duration(phase, std::chrono::duration<double, std::milli>(Clock::now() - start).count());
	};

	if (CheckRange() == RangeCheck::TooLong) {
		Invalidate(AnalyzeStopReason::Error, "range exceeds the hard cap");
		return AnalyzeStopReason::Error;
	}

	backend_name_ = std::string(backend.Name());
	auto interruption = [&] {
		if (lease_handle.ChangeRequested()) return AnalyzeStopReason::ProviderChanged;
		if (hooks.user_cancelled && hooks.user_cancelled()) return AnalyzeStopReason::UserCanceled;
		return AnalyzeStopReason::None;
	};
	if (auto reason = interruption(); reason != AnalyzeStopReason::None) {
		if (reason == AnalyzeStopReason::ProviderChanged)
			Invalidate(reason, "video provider changed during analysis");
		else {
			last_stop_ = reason;
			Publish(false);
		}
		return reason;
	}

	// Seed fetch + Reset as an independent single-frame transaction.
	{
		GrayPatch patch;
		auto read = reader.FetchGray(backend_seed_frame_, roi_, patch);
		if (read.status != FrameReadStatus::Ok) {
			auto const reason = StopReasonFromFrameRead(read.status);
			Invalidate(reason, read.message, {.stage = AnalyzeStage::Read, .frame = backend_seed_frame_});
			return reason;
		}
		if (backend.Reset(TrackerSeed{
				.model = model_, .roi = roi_, .template_gray = patch.View(),
				.seed_frame = backend_seed_frame_, .region = seed_region_}) != TrackStatus::Ok) {
			Invalidate(AnalyzeStopReason::Error, "backend reset failed", {.stage = AnalyzeStage::Initialize, .frame = backend_seed_frame_});
			return AnalyzeStopReason::Error;
		}
		WriteSeedSample();
		Publish(false);
	}

	struct Arm {
		bool active = false;
		int step;  // +1 forward, -1 backward
		int first; // first frame to step (exclusive of seed)
		int last;  // last frame inclusive
		DirectionState *state;
	};
	std::vector<Arm> arms;
	if (direction_ != TrackDirection::Backward)
		arms.push_back({true, +1, backend_seed_frame_ + 1,
						domains_.direction_domain.last, &fwd_});
	if (direction_ != TrackDirection::Forward)
		arms.push_back({true, -1, backend_seed_frame_ - 1,
						domains_.direction_domain.first, &back_});

	Publish(true);

	// The backward arm counts down (first > last), so use the absolute span:
	// a signed sum would subtract the backward frames from the total and can
	// even go negative, which makes SetProgress report nonsense.
	int total_frames = 0;
	for (auto const& arm : arms)
		total_frames += std::abs(arm.last - arm.first) + 1;
	int done_frames = 0;

	// Hard stops abort the remaining arm; soft stops (Completed,
	// ConsecutiveFailures) only end the arm that produced them.
	AnalyzeStopReason hard_stop = AnalyzeStopReason::None;
	AnalyzeStopDetail failed_arm;

	for (auto& arm : arms) {
		if (hard_stop != AnalyzeStopReason::None)
			break;

		// The two arms share one backend instance; its per-arm tracking
		// state (last match, held window, fade state machine) belongs to
		// the frames on this arm's side of the seed only, or the second
		// arm's first steps would hold at the first arm's last position.
		backend.BeginDirectionArm();

		std::vector<TrackSample> delta;
		auto commit = [&] {
			auto const start = start_timer();
			if (!delta.empty())
				CommitSamples(delta);
			delta.clear();
			Publish(true);
			report("motion.batch_publish", start);
		};

		auto const direction = arm.step > 0 ? TrackDirection::Forward : TrackDirection::Backward;
		int cursor_frame = arm.first;
		int frames_since_commit = 0;
		std::vector<DecodedFrame> window;
		// The synchronous decode callback may poll cancellation on the video
		// worker. Only the analysis thread publishes or invalidates samples.
		auto stop_requested = [&] {
			hard_stop = interruption();
			return hard_stop != AnalyzeStopReason::None;
		};
		while (!stop_requested()) {
			bool const out_of_range =
				arm.step > 0 ? cursor_frame > arm.last : cursor_frame < arm.last;
			if (out_of_range) {
				commit();
				break;
			}

			auto const& state = *arm.state;
			TrackStepRequest request;
			request.frame = cursor_frame;
			request.init_transform = state.last_transform;
			request.search_center_x = state.last_x;
			request.search_center_y = state.last_y;
			request.prediction = state.prediction;
			if (model_ != TrackModel::Similarity) {
				request.search_center_x += std::clamp(state.v_pred_x, -24.0, 24.0);
				request.search_center_y += std::clamp(state.v_pred_y, -24.0, 24.0);
			}
			double const sx = request.prediction ? request.prediction->center_x : request.search_center_x;
			double const sy = request.prediction ? request.prediction->center_y : request.search_center_y;

			auto const expected_left_x = static_cast<int>(std::floor(
				sx - (roi_.w - 1) / 2.0 + 0.5));
			auto const expected_left_y = static_cast<int>(std::floor(
				sy - (roi_.h - 1) / 2.0 + 0.5));
			int radius = SearchRadiusForRoi();
			if (domains_.search_radius_override <= 0) {
				// Widen the capture window with the unclamped predicted speed:
				// fast pans can overshoot the prior clamp, and the target
				// then leaves a base-radius crop before NCC ever sees it. The
				// extra margin covers prediction lag, not just displacement.
				double const speed = std::max(std::abs(state.v_pred_x), std::abs(state.v_pred_y));
				radius = std::clamp(
					std::max(radius, static_cast<int>(std::ceil(speed)) + 32), radius, kMaxSearchRadius);
			}
			RoiRect crop{expected_left_x - radius, expected_left_y - radius,
						 roi_.w + 2 * radius, roi_.h + 2 * radius};
			if (model_ == TrackModel::Similarity || model_ == TrackModel::Affine || model_ == TrackModel::Homography) {
				auto const& m = request.init_transform.matrix;
				double extent_x = roi_.w * 0.5, extent_y = roi_.h * 0.5;
				for (double y : {-roi_.h * 0.5, roi_.h * 0.5})
					for (double x : {-roi_.w * 0.5, roi_.w * 0.5}) {
						double const w = m[6] * x + m[7] * y + m[8];
						if (w <= 0.2)
							continue;
						extent_x = std::max(extent_x, std::abs((m[0] * x + m[1] * y) / w));
						extent_y = std::max(extent_y, std::abs((m[3] * x + m[4] * y) / w));
					}
				if (request.prediction) {
					// Keep both starting poses in the crop, even after a sudden stop.
					auto const& p = *request.prediction;
					extent_x += std::max(0., std::abs(sx - state.last_x) - radius);
					extent_y += std::max(0., std::abs(sy - state.last_y) - radius);
					extent_x = std::max(extent_x, ((std::abs(p.a) * roi_.w) + (std::abs(p.b) * roi_.h)) * .5);
					extent_y = std::max(extent_y, ((std::abs(p.b) * roi_.w) + (std::abs(p.a) * roi_.h)) * .5);
				}
				// Bound the predicted crop as a growing plane leaves view.
				int const half_w = static_cast<int>(std::ceil(std::min(extent_x, static_cast<double>(std::max(roi_.w, domains_.storage_width))))) + radius;
				int const half_h = static_cast<int>(std::ceil(std::min(extent_y, static_cast<double>(std::max(roi_.h, domains_.storage_height))))) + radius;
				crop = {.x = static_cast<int>(std::floor(sx)) - half_w, .y = static_cast<int>(std::floor(sy)) - half_h, .w = 2 * half_w + 1, .h = 2 * half_h + 1};
			}

			// Padded pixels beyond the frame are not evidence of a match. Keep
			// them out of similarity fits and optical measurements at the edge.
			if (model_ == TrackModel::Similarity && domains_.storage_width >= 4 && domains_.storage_height >= 4) {
				int const right = std::clamp(crop.x + crop.w, 4, domains_.storage_width);
				int const bottom = std::clamp(crop.y + crop.h, 4, domains_.storage_height);
				crop.x = std::clamp(crop.x, 0, right - 4);
				crop.y = std::clamp(crop.y, 0, bottom - 4);
				crop.w = right - crop.x;
				crop.h = bottom - crop.y;
			}

			if (arm.step < 0 && cursor_frame > arm.last && window.empty()) {
				window = reader.ReadReverseWindow({.first = arm.last, .last = cursor_frame}, stop_requested,
					GrayWorkspace(model_, roi_, domains_.storage_width, domains_.storage_height));
				if (hard_stop != AnalyzeStopReason::None) {
					break;
				}
			}
			GrayPatch patch;
			FrameReadResult read;
			if (window.empty()) {
				read = reader.FetchGray(cursor_frame, crop, patch);
			}
			else {
				auto const start = start_timer();
				auto& slot = window.back();
				read = std::move(slot.read);
				if (read.status == FrameReadStatus::Ok) {
					if (slot.image.frame != cursor_frame || !video_analysis::CropGray(slot.image.View(), crop, patch)) {
						read = {.status = FrameReadStatus::Error, .message = "invalid decoded tracking frame"};
					}
					patch.frame = cursor_frame;
				}
				window.pop_back();
				report("motion.window_crop", start);
			}
			if (read.status == FrameReadStatus::ProviderChanged) {
				hard_stop = AnalyzeStopReason::ProviderChanged;
				break;
			}
			if (stop_requested()) {
				break;
			}
			if (read.status != FrameReadStatus::Ok) {
				// Keep the committed prefix (same as cancellation); only the
				// stop reason and diagnostic differ.
				commit();
				diagnostic_ = read.message.empty() ? "frame fetch failed"
												   : read.message;
				hard_stop = StopReasonFromFrameRead(read.status);
				stop_detail_ = {.stage = AnalyzeStage::Read, .frame = cursor_frame, .direction = direction};
				break;
			}

			request.image = patch.View();
			request.image_origin_x = crop.x;
			request.image_origin_y = crop.y;
			auto const start = start_timer();
			auto step = backend.Step(request);
			report("motion.registration", start);

			++done_frames;
			if (hooks.progress)
				hooks.progress(done_frames, total_frames);

			if (step.status == TrackStatus::Ok) {
				arm.state->Accept(step, model_);
				TrackSample sample;
				sample.frame = cursor_frame;
				sample.model = model_;
				sample.texture_balance = step.texture_balance;
				sample.inlier_fraction = step.inlier_fraction;
				sample.status = TrackStatus::Ok;
				sample.confidence = step.confidence;
				sample.residual = step.residual;
				sample.fade_visibility = step.fade_visibility;
				sample.defocus = step.defocus;
				sample.center_x = step.candidate_center_x;
				sample.center_y = step.candidate_center_y;
				// Shape remains template-relative in the direction state; the
				// published transform composes the complete reseed homography.
				sample.transform = Position(Multiply(step.transform, reseed_base_),
											step.candidate_center_x - origin_center_x_,
											step.candidate_center_y - origin_center_y_);
				delta.push_back(sample);
				cursor_frame += arm.step;
				if (++frames_since_commit >= 8) {
					frames_since_commit = 0;
					commit();
				}
				continue;
			}

			if (step.status == TrackStatus::Failed) {
				TrackSample sample;
				sample.frame = cursor_frame;
				sample.model = model_;
				sample.texture_balance = step.texture_balance;
				sample.inlier_fraction = step.inlier_fraction;
				sample.status = TrackStatus::Failed;
				sample.failure = step.failure;
				// Last accepted position: where the tracker lost the object;
				// the overlay draws failure marks there.
				sample.center_x = arm.state->last_x;
				sample.center_y = arm.state->last_y;
				delta.push_back(sample);
				commit();
				frames_since_commit = 0;
				arm.state->prediction.reset();
				++arm.state->consecutive_failures;
				cursor_frame += arm.step;
				if (arm.state->consecutive_failures >= kMaxConsecutiveFailures) {
					failed_arm = {.stage = AnalyzeStage::Step, .frame = sample.frame, .direction = direction, .failure = step.failure};
					break;
				}
				continue;
			}

			// InvalidInput etc.: hard stop for this direction.
			commit();
			stop_detail_ = {.stage = AnalyzeStage::Step, .frame = cursor_frame, .direction = direction};
			diagnostic_ = "backend rejected the step";
			hard_stop = AnalyzeStopReason::Error;
			break;
		}
		if (lease_handle.ChangeRequested() || hard_stop == AnalyzeStopReason::ProviderChanged) {
			hard_stop = AnalyzeStopReason::ProviderChanged;
			Invalidate(hard_stop, "video provider changed during analysis");
		}
		else if (hard_stop == AnalyzeStopReason::UserCanceled) {
			commit();
		}
	}

	if (hard_stop != AnalyzeStopReason::None)
		last_stop_ = hard_stop;
	else if (failed_arm.direction) {
		last_stop_ = AnalyzeStopReason::ConsecutiveFailures;
		stop_detail_ = failed_arm;
	}
	else
		last_stop_ = AnalyzeStopReason::Completed;

	// Phase B: derive the fade intervals from the curve this run recorded
	// (the committed prefix is kept on soft and hard stops alike, so a
	// partially tracked ramp still reports what was observed).
	fade_interval_ = ExtractFadeInterval(samples_, backend_seed_frame_);

	// release_lease drops the lease once the final snapshot is out.
	Publish(false);
	return last_stop_;
}

void FillApplyInputFromSnapshot(ApplyPlanInput& input,
								MotionTrackSnapshot const& snap) {
	input.samples = snap.samples;
	input.model = snap.model;
	input.origin_center_x = snap.origin_center_x;
	input.origin_center_y = snap.origin_center_y;
	input.decode_interval = snap.decode_interval;
	input.direction_domain = snap.direction_domain;
	input.storage_width = snap.storage_width;
	input.storage_height = snap.storage_height;
	input.fade_interval = snap.fade_interval;
}

namespace {
TrackTransform ShapeFromSample(TrackSample const& sample, MotionTrackSnapshot const& snap) {
	if (snap.model == TrackModel::Translation)
		return {};
	return Centered(sample, snap.origin_center_x, snap.origin_center_y);
}

void SetAnchorShape(RoiRideAnchor& anchor, TrackTransform const& shape) {
	anchor.m00 = shape.matrix[0];
	anchor.m01 = shape.matrix[1];
	anchor.m10 = shape.matrix[3];
	anchor.m11 = shape.matrix[4];
	anchor.p = shape.matrix[6];
	anchor.q = shape.matrix[7];
}
} // namespace

RoiRideAnchor RideAnchorAtFrame(MotionTrackSnapshot const& snap, int frame) {
	RoiRideAnchor anchor;
	auto const *s = FindSample(snap.samples, frame);
	if (!s || s->status != TrackStatus::Ok)
		return anchor;
	anchor.valid = true;
	anchor.frame = frame;
	anchor.center_x = s->center_x;
	anchor.center_y = s->center_y;
	SetAnchorShape(anchor, ShapeFromSample(*s, snap));
	return anchor;
}

std::optional<TrackTransform> RelativeStorageTransform(
	TrackSample const& sample, RoiRideAnchor const& anchor, TrackModel model, SimilarityChannels channels) {
	using perspective::Matrix3;
	if (!anchor.valid || sample.status != TrackStatus::Ok) return std::nullopt;
	Matrix3 const from_anchor({1, 0, -anchor.center_x, 0, 1, -anchor.center_y, 0, 0, 1});
	Matrix3 const to_frame({1, 0, sample.center_x, 0, 1, sample.center_y, 0, 0, 1});
	Matrix3 relative;
	if (model != TrackModel::Translation) {
		auto const inverse = Matrix3({anchor.m00, anchor.m01, 0, anchor.m10, anchor.m11, 0,
			anchor.p, anchor.q, 1}).Inverse();
		if (!inverse) return std::nullopt;
		// Remove translation before comparing the two centered shapes. With a
		// projective denominator this also changes the linear coefficients.
		auto const& m = sample.transform.matrix;
		auto const shape = Position(sample.transform, -m[2], -m[5]);
		relative = Matrix3(shape.matrix) * *inverse;
		if (model == TrackModel::Similarity)
			relative = Matrix3(channels.Select({.matrix = relative.Values()}).matrix);
	}
	return TrackTransform{.matrix = (to_frame * relative * from_anchor).Values()};
}

std::optional<TrackTransform> BindOutline(MotionTrackSnapshot const& track, int frame,
	perspective::Quad const& source, perspective::Quad const& target, SimilarityChannels channels) {
	using namespace perspective;
	auto const *sample = FindSample(track.samples, frame);
	if (!sample) return {};
	auto pose = RelativeStorageTransform(*sample, {.valid = true, .center_x = track.origin_center_x,
		.center_y = track.origin_center_y}, track.model, channels);
	if (!pose) return {};
	Rect const unit{.left = 0, .top = 0, .right = 1, .bottom = 1};
	auto before = MakeHomography(unit, source);
	auto after = MakeHomography(unit, target);
	if (!before || !after) return {};
	auto reference = Matrix3(pose->matrix).Inverse();
	auto inverse = before.value.Matrix().Inverse();
	if (!reference || !inverse) return {};
	return TrackTransform{.matrix = (*reference * after.value.Matrix() * *inverse).Values()};
}

std::optional<SamplingRegion> QuadRegion(perspective::Quad const& corners, perspective::GeometryError *error) {
	auto const validation = perspective::ValidateQuad(corners);
	if (error) *error = validation.error;
	if (!validation) {
		return {};
	}
	auto const [left, right] = std::ranges::minmax(corners, {}, &perspective::Vec2::x);
	auto const [top, bottom] = std::ranges::minmax(corners, {}, &perspective::Vec2::y);
	int const x = static_cast<int>(std::floor(left.x));
	int const y = static_cast<int>(std::floor(top.y));
	return SamplingRegion{.bounds = {.x = x, .y = y, .w = static_cast<int>(std::ceil(right.x)) - x,
		.h = static_cast<int>(std::ceil(bottom.y)) - y}, .quad = corners};
}

SamplingRegion MapRegionToFrame(MotionTrackSnapshot const& snap, int frame,
	SamplingRegion const& region, RoiRideAnchor const& anchor) {
	auto const *dst = FindSample(snap.samples, frame);
	if (!anchor.valid || dst == nullptr || dst->status != TrackStatus::Ok) {
		return region;
	}
	auto const relative = RelativeStorageTransform(*dst, anchor, snap.model);
	if (!relative) {
		return region;
	}
	perspective::Homography const warp(perspective::Matrix3(relative->matrix));
	auto const roi = region.bounds;
	auto corners = region.quad.value_or(perspective::MakeQuad({.left = static_cast<double>(roi.x), .top = static_cast<double>(roi.y),
		.right = static_cast<double>(roi.x) + roi.w, .bottom = static_cast<double>(roi.y) + roi.h}));
	double sign = 0;
	for (auto& corner : corners) {
		double const w = warp.Denominator(corner);
		auto const mapped = warp.Map(corner);
		if (!mapped || std::abs(w) < 1e-9 || sign * w < 0 ||
			std::max(std::abs(mapped->x), std::abs(mapped->y)) > std::numeric_limits<int>::max() / 4.0) {
			return region;
		}
		sign = w;
		corner = *mapped;
	}
	auto mapped = QuadRegion(corners);
	if (!mapped) {
		return region;
	}
	if (!region.quad) {
		mapped->quad.reset();
	}
	return *mapped;
}

RoiRideAnchor ReseedRoiAnchor(MotionTrackSnapshot const& snap, int frame,
							  double center_x, double center_y) {
	RoiRideAnchor anchor;
	anchor.valid = true;
	anchor.frame = frame;
	anchor.center_x = center_x;
	anchor.center_y = center_y;
	if (TrackSample const *base = NearestOkSample(snap.samples, frame))
		SetAnchorShape(anchor, ShapeFromSample(*base, snap));
	return anchor;
}

double MotionTrackSession::EffectiveRadius(int roi_max_side) {
	return std::clamp(static_cast<double>(roi_max_side), 48.0, static_cast<double>(kMaxSearchRadius));
}

// Derives one direction's fade interval from the visibility curve,
// mirroring dialog_align's inside/outside walks around its strict boundary:
//   1. the seed-adjacent samples form the fully-visible platform
//      (BuildPlateauReference) that defines the plateau level and its band;
//   2. the plateau run is confirmed window-by-window
//      (FindConfirmedPlateauStart); the first failing window localizes the
//      ramp start (its first below-band sample), and the window just inside
//      is the confirmed plateau tail FitVisibilityCurve's contract requires;
//   3. the outside walk collects from the ramp start outward until the
//      low-signal early stop or the fit cap (dialog_align's max_fade_frames
//      clamp; the 2000 ms half of its derivation needs timecodes the
//      frame-domain session does not have);
//   4. reversed (deep end first) and concatenated with the plateau tail
//      walked toward the seed, the samples are ordered exactly as
//      FitVisibilityCurve demands: outside of the fade toward the
//      fully-visible anchor, ending in the confirmed plateau.
// The fit's inner_index then lands on the plateau tail's ramp-side edge --
// the last (fade-out) / first (fade-in) fully-visible frame -- and
// outer_index on the first persistently visible sample of the ramp.
FadeInterval MotionTrackSession::ExtractFadeInterval(
	std::vector<TrackSample> const& samples, int seed_frame) {
	FadeInterval interval;
	auto const *seed =
		seed_frame >= 0 ? FindSample(samples, seed_frame) : nullptr;
	if (!seed || seed->status != TrackStatus::Ok || seed->fade_visibility < 0.0)
		return interval;

	auto extract_direction = [&](int step) {
		FadeIntervalEdge edge;
		// Contiguous measured Ok samples from the seed outward; index 0 is
		// the seed itself (visibility 1.0 -- the template is its own
		// reference). A missing, failed or unmeasured frame ends the run:
		// the confirmation windows need contiguous samples, and the curve
		// beyond a gap was never observed.
		std::vector<double> vis{seed->fade_visibility};
		std::vector<int> frames{seed_frame};
		for (int f = seed_frame + step;; f += step) {
			auto const *s = FindSample(samples, f);
			if (!s || s->status != TrackStatus::Ok || s->fade_visibility < 0.0)
				break;
			vis.push_back(s->fade_visibility);
			frames.push_back(f);
		}
		int const n = int(vis.size());
		if (n < 2 * kFadePlateauSamples + kFadeMinOutsideSamples)
			return edge;

		auto const platform = video_analysis::BuildPlateauReference(
			std::span<double const>(vis).first(kFadePlateauSamples));
		if (!platform.valid)
			return edge;

		// Confirmed plateau run from the seed: advance while the window at
		// each start still matches the platform reference. Stopping one
		// sample past the last confirming start leaves the failing window,
		// which contains the departure.
		int b = 0;
		while (b + kFadePlateauSamples <= n && video_analysis::FindConfirmedPlateauStart(
												   std::span<double const>(vis).subspan(b), platform,
												   kFadePlateauSamples) == 0)
			++b;
		if (b + kFadePlateauSamples > n)
			return edge; // plateau reaches the end: no ramp was observed

		// Ramp start: the first below-band sample inside the failing window.
		double const plateau_floor = platform.level - platform.level_band;
		int r = b;
		for (int i = b; i < b + kFadePlateauSamples && i < n; ++i)
			if (vis[i] < plateau_floor) {
				r = i;
				break;
			}
		// The plateau tail handed to the fit must itself be confirmed.
		if (r < kFadePlateauSamples || n - r < kFadeMinOutsideSamples)
			return edge;
		if (video_analysis::FindConfirmedPlateauStart(
				std::span<double const>(vis).subspan(
					r - kFadePlateauSamples, kFadePlateauSamples),
				platform, kFadePlateauSamples) != 0)
			return edge;

		int low_run = 0;
		int outside_end = r; // one past the last collected outside index
		for (int i = r; i < n && i - r < kFadeMaxFitFrames; ++i) {
			++outside_end;
			if (vis[i] <= platform.level * kFadeLowSignalFraction)
				++low_run;
			else
				low_run = 0;
			if (low_run >= kFadeLowSignalConfirmation)
				break;
		}
		if (outside_end - r < kFadeMinOutsideSamples)
			return edge;

		std::vector<double> window;
		std::vector<int> window_frames;
		window.reserve(size_t(outside_end - r + kFadePlateauSamples));
		window_frames.reserve(window.capacity());
		for (int i = outside_end - 1; i >= r; --i) {
			window.push_back(vis[i]);
			window_frames.push_back(frames[i]);
		}
		for (int i = r - 1; i >= r - kFadePlateauSamples; --i) {
			window.push_back(vis[i]);
			window_frames.push_back(frames[i]);
		}

		auto const fit = video_analysis::FitVisibilityCurve(
			window, kFadePlateauSamples);
		if (!fit.detected)
			return edge;
		edge.detected = true;
		edge.outer_frame = window_frames[size_t(fit.outer_index)];
		edge.full_visibility_frame = window_frames[size_t(fit.inner_index)];
		edge.confidence = fit.confidence;
		return edge;
	};

	interval.fade_out = extract_direction(+1);
	interval.fade_in = extract_direction(-1);
	return interval;
}

int MotionTrackSession::SearchRadiusForRoi() const {
	if (domains_.search_radius_override > 0)
		return std::clamp(domains_.search_radius_override, 4, kMaxSearchRadius);
	int const max_side = std::max(roi_.w, roi_.h);
	return int(EffectiveRadius(max_side));
}

} // namespace aegisub::motion_track
