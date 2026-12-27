#include <main.h>

#include "../../src/motion_track/session.h"
#include "../../src/plane_edit/session.h"
#include "../../src/motion_track/synthetic_frame_reader.h"
#include "../../src/plane_edit/translation_backend.h"

#include <cmath>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace {
using namespace aegisub::motion_track;
using aegisub::plane_edit::TranslationTrackerBackend;

RoiRect const kObject{40, 30, 24, 16};
double const kVx = 5.0;
constexpr double kDeg = 3.14159265358979323846 / 180.0;

SyntheticTranslationScene MakeScene(double vx, double vy) {
	SyntheticTranslationScene::Config config;
	config.width = 320;
	config.height = 240;
	config.frame_count = 40;
	config.object_at_frame0 = kObject;
	config.velocity_x = vx;
	config.velocity_y = vy;
	return SyntheticTranslationScene(config);
}

SessionDomains Domains(int first, int last) {
	SessionDomains d;
	d.decode_interval = FrameInterval{0, 39};
	d.direction_domain = FrameInterval{first, last};
	d.video_frame_count = 40;
	d.search_radius_override = 14;
	return d;
}

double CenterX(int frame) { return 40 + 11.5 + kVx * frame; }
double CenterY() { return 30 + 7.5; }

struct FlatAfterReader final : MotionFrameReader {
	MotionFrameReader& base;
	int flat_from;
	explicit FlatAfterReader(MotionFrameReader& base, int flat_from)
		: base(base), flat_from(flat_from) {}

	FrameReadResult FetchGray(int frame, RoiRect roi, GrayPatch& out) override {
		if (frame >= flat_from) {
			out.frame = frame;
			out.origin_x = roi.x;
			out.origin_y = roi.y;
			out.width = std::max(roi.w, 0);
			out.height = std::max(roi.h, 0);
			out.stride = out.width;
			out.gray.assign(size_t(out.width) * size_t(out.height), 77);
			return FrameReadResult{FrameReadStatus::Ok, {}};
		}
		return base.FetchGray(frame, roi, out);
	}
};

std::shared_ptr<VideoProviderLeaseState> FreshLease() {
	return VideoProviderLeaseState::Create();
}

// Always-Ok reader handing back constant-gray crops; enough for backends
// that never look at the pixels.
struct FlatReader final : MotionFrameReader {
	FrameReadResult FetchGray(int frame, RoiRect roi, GrayPatch& out) override {
		out.frame = frame;
		out.origin_x = roi.x;
		out.origin_y = roi.y;
		out.width = std::max(roi.w, 0);
		out.height = std::max(roi.h, 0);
		out.stride = out.width;
		out.gray.assign(static_cast<size_t>(out.width) * static_cast<size_t>(out.height), 77);
		return FrameReadResult{.status = FrameReadStatus::Ok};
	}
};

double SampleRotation(TrackSample const& s) {
	return std::atan2(s.transform.matrix[3], s.transform.matrix[0]);
}

// Scripted similarity backend: after every Reset, each Step reports a pure
// rotation of (frame - reset frame) * step_rotation -- template-relative,
// i.e. identity at the reset frame -- at a center drifting along +x. The
// session-level composition of a reseed base against these scripted
// increments is then exact (R(a)·R(b) = R(a+b)).
class ScriptedSimilarityBackend final : public TrackerBackend {
	public:
	double step_rotation = 0.0; // radians per stepped frame
	bool fail_backward = false;

	TrackModel Model() const override { return TrackModel::Similarity; }
	std::string_view Name() const noexcept override {
		return "scripted-similarity";
	}

	TrackStatus Reset(TrackerSeed const& seed) override {
		if (seed.model != TrackModel::Similarity)
			return TrackStatus::Unsupported;
		reset_frame_ = seed.seed_frame;
		return TrackStatus::Ok;
	}

	TrackStepResult Step(TrackStepRequest const& request) override {
		if (fail_backward && request.frame < reset_frame_)
			return {.frame = request.frame, .status = TrackStatus::Failed, .failure = TrackFailureReason::AmbiguousPeak};
		TrackStepResult result;
		result.frame = request.frame;
		result.status = TrackStatus::Ok;
		result.confidence = 1.0;
		double const angle = (request.frame - reset_frame_) * step_rotation;
		double const c = std::cos(angle);
		double const s = std::sin(angle);
		// Column-vector layout: [m00 m01; m10 m11] = R(angle).
		result.transform.matrix[0] = c;
		result.transform.matrix[1] = -s;
		result.transform.matrix[3] = s;
		result.transform.matrix[4] = c;
		result.candidate_center_x = 100.0 + 2.0 * request.frame;
		result.candidate_center_y = 80.0;
		return result;
	}

	private:
	int reset_frame_ = -1;
};
}

TEST(motion_track_session, interval_candidates_detect_corner_drift_and_publish_only_the_open_interval) {
	auto scene = MakeScene(kVx, 0.0);
	SyntheticFrameReader reader(scene);
	TranslationTrackerBackend backend;
	MotionTrackSession session(Domains(0, 39), kObject, TrackDirection::Forward, TrackModel::Translation);
	session.SetBackendSeed(0, kObject, CenterX(0), CenterY());
	auto lease = FreshLease();
	auto handle = lease->Acquire();
	ASSERT_EQ(AnalyzeStopReason::Completed, session.RunAnalyze(reader, backend, handle, {}));
	auto original = session.Capture();
	FrameInterval const interval{.first = 10, .last = 24};
	auto forward = session.IntervalArm(interval, TrackDirection::Forward, {.bounds = {.x = 90, .y = 30, .w = 24, .h = 16}});
	auto backward = session.IntervalArm(interval, TrackDirection::Backward, {.bounds = {.x = 160, .y = 30, .w = 24, .h = 16}});
	ASSERT_TRUE(forward && backward);
	for (auto *arm : {forward.get(), backward.get()}) {
		handle = lease->Acquire();
		ASSERT_EQ(AnalyzeStopReason::Completed, arm->RunAnalyze(reader, backend, handle, {}));
	}
	std::vector<perspective::Vec2> corners{{.x = 0, .y = 0}, {.x = 300, .y = 50}};
	auto candidate = CompareInterval(*original, *forward->Capture(), *backward->Capture(), interval, corners, 1.0);
	ASSERT_EQ(13u, candidate.samples.size());
	EXPECT_EQ(original, session.Capture());
	auto failed = *backward->Capture();
	failed.stop_reason = AnalyzeStopReason::UserCanceled;
	EXPECT_TRUE(CompareInterval(*original, *forward->Capture(), failed, interval, corners, 1.0).samples.empty());
	failed.stop_reason = AnalyzeStopReason::DecodeError;
	EXPECT_TRUE(CompareInterval(*original, *forward->Capture(), failed, interval, corners, 1.0).samples.empty());
	failed.stop_reason = AnalyzeStopReason::Completed;
	failed.samples[5].center_x += 2;
	auto rejected = CompareInterval(*original, *forward->Capture(), failed, interval, corners, 1.0);
	EXPECT_TRUE(rejected.samples.empty());
	EXPECT_EQ(15, rejected.worst_frame);
	EXPECT_TRUE(session.AcceptInterval(candidate));
	EXPECT_FALSE(session.AcceptInterval(candidate));
	auto updated = session.Capture();
	for (int i = 0; i < 40; ++i) {
		if (i > 10 && i < 24) continue;
		EXPECT_EQ(original->samples[i].transform.matrix, updated->samples[i].transform.matrix);
		EXPECT_EQ(original->samples[i].center_x, updated->samples[i].center_x);
	}
}

TEST(motion_track_session, opposing_arms_reject_rotation_even_with_stationary_centers) {
	MotionTrackSnapshot track;
	track.model = TrackModel::Similarity;
	track.origin_seed_frame = 24;
	track.direction_domain = {.first = 0, .last = 96};
	track.stop_reason = AnalyzeStopReason::Completed;
	for (int i = 0; i < 97; ++i)
		track.samples.push_back({.frame = i, .model = track.model, .status = TrackStatus::Ok});
	auto forward = track, backward = track;
	forward.origin_seed_frame = 40;
	backward.origin_seed_frame = 64;
	double const theta = 0.5 * kDeg;
	backward.samples[52].transform.matrix = {std::cos(theta), -std::sin(theta), 0,
		std::sin(theta), std::cos(theta), 0, 0, 0, 1};
	auto result = CompareInterval(track, forward, backward, {.first = 40, .last = 64}, {{.x = 300, .y = 0}}, 1);
	EXPECT_TRUE(result.samples.empty());
	EXPECT_EQ(52, result.worst_frame);
	EXPECT_NEAR(2.618, result.disagreement, 0.001);
}

TEST(motion_track_session, forward_run_completes_with_analytic_centers) {
	auto scene = MakeScene(kVx, 0.0);
	SyntheticFrameReader reader(scene);
	TranslationTrackerBackend backend;

	MotionTrackSession session(Domains(0, 39), kObject, TrackDirection::Forward, TrackModel::Translation);
	session.SetBackendSeed(0, kObject, CenterX(0), CenterY());

	auto lease = VideoProviderLeaseState::Create();
	auto handle = lease->Acquire();
	auto stop = session.RunAnalyze(reader, backend, handle, {});
	EXPECT_EQ(AnalyzeStopReason::Completed, stop);

	auto snap = session.Capture();
	ASSERT_EQ(snap->samples.size(), size_t(40));
	for (int f : {0, 10, 25, 39}) {
		auto const *s = FindSample(snap->samples, f);
		ASSERT_NE(nullptr, s);
		EXPECT_NEAR(CenterX(f), s->center_x, 0.25) << "frame " << f;
	}
	// Origin-relative published transform.
	auto const *last = FindSample(snap->samples, 39);
	EXPECT_NEAR(last->transform.matrix[2],
				last->center_x - snap->origin_center_x, 1e-9);
}

TEST(motion_track_session,
	 continue_at_frame_11_replaces_seed_and_keeps_centers_continuous) {
	auto scene = MakeScene(kVx, 0.0);
	SyntheticFrameReader reader(scene);
	TranslationTrackerBackend backend;

	// First pass: track 0..10 then cancel (frames 11..39 stay Missing).
	MotionTrackSession session(Domains(0, 39), kObject, TrackDirection::Forward, TrackModel::Translation);
	session.SetBackendSeed(0, kObject, CenterX(0), CenterY());
	int done = 0;
	auto lease = VideoProviderLeaseState::Create();
	auto handle = lease->Acquire();
	auto stop = session.RunAnalyze(
		reader, backend, handle,
		{[&] { return done >= 11; }, [&](int d, int) { done = d; }});
	EXPECT_EQ(AnalyzeStopReason::UserCanceled, stop);

	auto snap = session.Capture();
	auto const *s10 = FindSample(snap->samples, 10);
	ASSERT_NE(nullptr, s10);
	if (auto const *s12 = FindSample(snap->samples, 12))
		EXPECT_EQ(TrackStatus::Missing, s12->status);
	std::uint64_t const revision_before = snap->revision;

	// Continue: reseed at frame 11 near the analytic center, rerun to the end.
	session.SetBackendSeed(11, RoiRect{40 + int(5 * 11), 30, 24, 16},
						   CenterX(11), CenterY());
	handle = lease->Acquire();
	stop = session.RunAnalyze(reader, backend, handle, {});
	EXPECT_EQ(AnalyzeStopReason::Completed, stop);

	snap = session.Capture();
	EXPECT_GT(snap->revision, revision_before);
	EXPECT_EQ(snap->origin_seed_frame, 0); // Continue never moves the origin

	auto const *seed_sample = FindSample(snap->samples, 11);
	ASSERT_NE(nullptr, seed_sample);
	EXPECT_EQ(TrackStatus::Ok, seed_sample->status);

	auto const *prev = FindSample(snap->samples, 10);
	auto const *next = FindSample(snap->samples, 12);
	ASSERT_NE(nullptr, prev);
	ASSERT_NE(nullptr, next);
	EXPECT_NEAR(seed_sample->center_x - prev->center_x, 5.0, 0.25);
	EXPECT_NEAR(next->center_x - seed_sample->center_x, 5.0, 0.25);
}

TEST(motion_track_session, stop_detail_follows_the_failed_arm_and_resets_on_retry) {
	FlatReader reader;
	ScriptedSimilarityBackend backend;
	auto lease = FreshLease();
	for (auto direction : {TrackDirection::Backward, TrackDirection::Bidirectional}) {
		MotionTrackSession session(Domains(0, 10), kObject, direction, TrackModel::Similarity);
		auto run = [&] {
			session.SetBackendSeed(5, kObject, CenterX(5), CenterY());
			auto handle = lease->Acquire();
			return session.RunAnalyze(reader, backend, handle, {});
		};
		backend.fail_backward = true;
		ASSERT_EQ(AnalyzeStopReason::ConsecutiveFailures, run());
		auto const failed = session.Capture();
		EXPECT_EQ(2, failed->stop_detail.frame);
		EXPECT_EQ(TrackDirection::Backward, failed->stop_detail.direction);
		EXPECT_EQ(TrackFailureReason::AmbiguousPeak, failed->stop_detail.failure);
		backend.fail_backward = false;
		ASSERT_EQ(AnalyzeStopReason::Completed, run());
		EXPECT_EQ(-1, session.Capture()->stop_detail.frame);
		EXPECT_EQ(TrackFailureReason::None, session.Capture()->stop_detail.failure);
	}
}

TEST(motion_track_session, consecutive_flat_frames_stop_the_direction) {
	auto scene = MakeScene(kVx, 0.0);
	SyntheticFrameReader reader(scene);
	FlatAfterReader flat_after(reader, 25);
	TranslationTrackerBackend backend;

	MotionTrackSession session(Domains(0, 39), kObject, TrackDirection::Forward, TrackModel::Translation);
	session.SetBackendSeed(0, kObject, CenterX(0), CenterY());

	auto lease = VideoProviderLeaseState::Create();
	auto handle = lease->Acquire();
	auto stop = session.RunAnalyze(
		flat_after, backend, handle,
		{});
	EXPECT_EQ(AnalyzeStopReason::ConsecutiveFailures, stop);

	auto snap = session.Capture();
	for (int f = 28; f <= 39; ++f) {
		auto const *s = FindSample(snap->samples, f);
		if (s)
			EXPECT_EQ(TrackStatus::Missing, s->status) << "frame " << f;
	}
	auto const *ok26 = FindSample(snap->samples, 24);
	EXPECT_NE(nullptr, ok26);
}

TEST(motion_track_session, range_caps_match_documented_thresholds) {
	EXPECT_EQ(RangeCheck::Ok, CheckDecodeInterval(FrameInterval{0, 39}));
	EXPECT_EQ(RangeCheck::NeedsConfirmation, CheckDecodeInterval(FrameInterval{0, 1501}));
	EXPECT_EQ(RangeCheck::TooLong, CheckDecodeInterval(FrameInterval{0, 10001}));

	MotionTrackSession ok(Domains(0, 39), kObject, TrackDirection::Forward, TrackModel::Translation);
	EXPECT_EQ(RangeCheck::Ok, ok.CheckRange());

	SessionDomains big = Domains(0, 39);
	big.decode_interval = FrameInterval{0, 1501};
	MotionTrackSession confirm(big, kObject, TrackDirection::Forward, TrackModel::Translation);
	EXPECT_EQ(RangeCheck::NeedsConfirmation, confirm.CheckRange());

	SessionDomains huge = Domains(0, 39);
	huge.decode_interval = FrameInterval{0, 10001};
	MotionTrackSession reject(huge, kObject, TrackDirection::Forward, TrackModel::Translation);
	EXPECT_EQ(RangeCheck::TooLong, reject.CheckRange());

	// A TooLong domain must abort the run before touching any frames.
	auto scene = MakeScene(0.0, 0.0);
	SyntheticFrameReader reader(scene);
	TranslationTrackerBackend backend;
	SessionDomains reject2 = Domains(0, 39);
	reject2.decode_interval = FrameInterval{0, 10001};
	MotionTrackSession session(reject2, kObject, TrackDirection::Forward, TrackModel::Translation);
	session.SetBackendSeed(0, kObject, CenterX(0), CenterY());
	auto lease_too = VideoProviderLeaseState::Create();
	auto handle_too = lease_too->Acquire();
	EXPECT_EQ(AnalyzeStopReason::Error,
			  session.RunAnalyze(reader, backend, handle_too, {}));
}

TEST(motion_track_session, cancellation_or_retirement_before_seed_skips_decode_and_releases_lease) {
	struct UnexpectedReader final : MotionFrameReader {
		FrameReadResult FetchGray(int, RoiRect, GrayPatch&) override {
			ADD_FAILURE() << "A cancelled or retired run attempted to decode the seed";
			return {.status = FrameReadStatus::DecodeError, .message = "unexpected seed read"};
		}
	} reader;
	for (bool retire : {false, true}) {
		SCOPED_TRACE(retire);
		TranslationTrackerBackend backend;
		MotionTrackSession session(Domains(0, 39), kObject, TrackDirection::Forward, TrackModel::Translation);
		session.SetBackendSeed(0, kObject, CenterX(0), CenterY());
		auto lease = FreshLease();
		auto handle = lease->Acquire();
		if (retire) lease->Begin();
		auto expected = retire ? AnalyzeStopReason::ProviderChanged : AnalyzeStopReason::UserCanceled;
		EXPECT_EQ(expected, session.RunAnalyze(reader, backend, handle, {.user_cancelled = [] { return true; }}));
		EXPECT_FALSE(handle);
		auto snapshot = session.Capture();
		EXPECT_EQ(expected, snapshot->stop_reason);
		EXPECT_FALSE(snapshot->analyze_running);
		EXPECT_TRUE(snapshot->samples.empty());
	}
}

TEST(motion_track_session, provider_retirement_invalidates_the_run) {
	auto scene = MakeScene(3.0, 0.0);
	SyntheticFrameReader reader(scene);
	TranslationTrackerBackend backend;
	auto lease_state = VideoProviderLeaseState::Create();

	MotionTrackSession session(Domains(0, 39), kObject, TrackDirection::Forward, TrackModel::Translation);
	session.SetBackendSeed(0, kObject, CenterX(0), CenterY());

	lease_state->Begin();                 // retire before the run starts
	auto handle = lease_state->Acquire(); // fails; still reports changed
	EXPECT_FALSE(handle);
	auto stop = session.RunAnalyze(reader, backend, handle, {});

	auto snap = session.Capture();
	EXPECT_TRUE(snap->samples.empty());
}

TEST(motion_track_session, one_way_coverage_starts_at_seed_and_keeps_previous_arm_on_continue) {
	for (auto direction : {TrackDirection::Forward, TrackDirection::Backward}) {
		MotionTrackSession session(Domains(3, 32), kObject, direction, TrackModel::Translation);
		session.SetBackendSeed(15, {.x = 115, .y = 30, .w = 24, .h = 16}, CenterX(15), CenterY());
		auto scene = MakeScene(kVx, 0);
		SyntheticFrameReader reader(scene);
		TranslationTrackerBackend backend;
		auto lease = FreshLease();
		auto handle = lease->Acquire();
		ASSERT_EQ(AnalyzeStopReason::Completed, session.RunAnalyze(reader, backend, handle, {}));
		int const next = direction == TrackDirection::Forward ? 20 : 10;
		session.SetBackendSeed(next, {.x = 40 + 5 * next, .y = 30, .w = 24, .h = 16}, CenterX(next), CenterY());
		auto const snapshot = session.Capture();
		EXPECT_EQ(direction == TrackDirection::Forward ? 15 : 3, snapshot->direction_domain.first);
		EXPECT_EQ(direction == TrackDirection::Backward ? 15 : 32, snapshot->direction_domain.last);
		int const outside = direction == TrackDirection::Forward ? 14 : 16;
		FrameInterval const range{.first = outside - 1, .last = outside + 1};
		EXPECT_FALSE(session.IntervalArm(range, direction, {.bounds = kObject}));
		IntervalCandidate candidate{.revision = snapshot->revision, .interval = range,
			.samples = {{.frame = outside, .status = TrackStatus::Ok}}};
		EXPECT_FALSE(session.AcceptInterval(candidate));
		EXPECT_EQ(snapshot, session.Capture());
	}
}

TEST(motion_track_session, bidirectional_tracks_both_arms) {
	auto scene = MakeScene(kVx, 0.0);
	SyntheticFrameReader reader(scene);
	TranslationTrackerBackend backend;

	MotionTrackSession session(Domains(0, 39), kObject,
							   TrackDirection::Bidirectional,
							   TrackModel::Translation);
	session.SetBackendSeed(20, RoiRect{40 + int(5 * 20), 30, 24, 16},
						   CenterX(20), CenterY());

	auto lease = VideoProviderLeaseState::Create();
	auto handle = lease->Acquire();
	auto stop = session.RunAnalyze(reader, backend, handle, {});
	EXPECT_EQ(AnalyzeStopReason::Completed, stop);

	auto snap = session.Capture();
	ASSERT_EQ(snap->samples.size(), size_t(40));
	for (int f : {0, 1, 19, 20, 21, 38, 39}) {
		auto const *s = FindSample(snap->samples, f);
		ASSERT_NE(nullptr, s) << "frame " << f;
		EXPECT_EQ(TrackStatus::Ok, s->status) << "frame " << f;
		EXPECT_NEAR(CenterX(f), s->center_x, 0.25) << "frame " << f;
	}
}

TEST(motion_track_session, decode_error_keeps_committed_prefix) {
	auto scene = MakeScene(kVx, 0.0);
	SyntheticFrameReader base(scene);
	struct FailAfterReader final : MotionFrameReader {
		MotionFrameReader& base;
		int fail_from;
		explicit FailAfterReader(MotionFrameReader& b, int f)
			: base(b), fail_from(f) {}
		FrameReadResult FetchGray(int frame, RoiRect roi,
								  GrayPatch& out) override {
			if (frame >= fail_from)
				return FrameReadResult{FrameReadStatus::DecodeError, "boom"};
			return base.FetchGray(frame, roi, out);
		}
	} reader{base, 30};
	TranslationTrackerBackend backend;

	MotionTrackSession session(Domains(0, 39), kObject,
							   TrackDirection::Forward,
							   TrackModel::Translation);
	session.SetBackendSeed(0, kObject, CenterX(0), CenterY());

	auto lease = VideoProviderLeaseState::Create();
	auto handle = lease->Acquire();
	auto stop = session.RunAnalyze(reader, backend, handle, {});
	EXPECT_EQ(AnalyzeStopReason::DecodeError, stop);

	auto snap = session.Capture();
	EXPECT_EQ(30, snap->stop_detail.frame);
	EXPECT_EQ(TrackDirection::Forward, snap->stop_detail.direction);
	EXPECT_EQ(AnalyzeStage::Read, snap->stop_detail.stage);
	// The committed prefix survives; only the failing frame onward is missing.
	auto const *s10 = FindSample(snap->samples, 10);
	ASSERT_NE(nullptr, s10);
	EXPECT_EQ(TrackStatus::Ok, s10->status);
	auto const *s29 = FindSample(snap->samples, 29);
	ASSERT_NE(nullptr, s29);
	EXPECT_EQ(TrackStatus::Ok, s29->status);
	EXPECT_EQ(nullptr, FindSample(snap->samples, 30));
}

TEST(motion_track_session, reader_receives_the_seed_and_each_step_in_order) {
	struct RecordingReader final : MotionFrameReader {
		SyntheticFrameReader source{MakeScene(kVx, 0.0)};
		std::vector<int> frames;

		FrameReadResult FetchGray(int frame, RoiRect roi, GrayPatch& out) override {
			frames.push_back(frame);
			return source.FetchGray(frame, roi, out);
		}
	} reader;
	TranslationTrackerBackend backend;
	MotionTrackSession session(Domains(0, 20), kObject,
							   TrackDirection::Forward,
							   TrackModel::Translation);
	session.SetBackendSeed(0, kObject, CenterX(0), CenterY());
	auto lease = FreshLease();
	auto handle = lease->Acquire();
	auto stop = session.RunAnalyze(reader, backend, handle, {});
	EXPECT_EQ(AnalyzeStopReason::Completed, stop);
	ASSERT_EQ(21u, reader.frames.size());
	for (int frame = 0; frame <= 20; ++frame)
		EXPECT_EQ(frame, reader.frames[frame]);

	auto snap = session.Capture();
	auto const *seed = FindSample(snap->samples, 0);
	ASSERT_NE(nullptr, seed);
	EXPECT_EQ(TrackStatus::Ok, seed->status);
	auto const *last = FindSample(snap->samples, 20);
	ASSERT_NE(nullptr, last);
	EXPECT_EQ(TrackStatus::Ok, last->status);
	EXPECT_NEAR(CenterX(20), last->center_x, 0.25);
}

TEST(motion_track_session, continue_overlap_replaces_stale_samples) {
	auto scene = MakeScene(kVx, 0.0);
	SyntheticFrameReader reader(scene);
	TranslationTrackerBackend backend;

	MotionTrackSession session(Domains(0, 20), kObject,
							   TrackDirection::Forward,
							   TrackModel::Translation);
	// The ROI must sit on the object AS OF the seed frame (it has moved kVx
	// px per frame since frame 0); seeding on the frame-0 footprint would
	// template the static background, whose bumpy correlation surface the
	// ambiguity gate rightly rejects.
	session.SetBackendSeed(10, RoiRect{40 + int(kVx * 10), 30, 24, 16},
						   CenterX(10), CenterY());

	auto lease = FreshLease();
	auto handle = lease->Acquire();
	EXPECT_EQ(AnalyzeStopReason::Completed,
			  session.RunAnalyze(reader, backend, handle, {}));
	auto const after_first = session.Capture()->samples.size(); // frames 10..20

	// Continue from an EARLIER frame: 11..20 get re-tracked; the fresh
	// estimates must replace the committed ones, not duplicate them.
	session.SetBackendSeed(5, RoiRect{40 + int(kVx * 5), 30, 24, 16},
						   CenterX(5), CenterY());
	handle = lease->Acquire();
	EXPECT_EQ(AnalyzeStopReason::Completed,
			  session.RunAnalyze(reader, backend, handle, {}));

	auto snap = session.Capture();
	ASSERT_EQ(snap->samples.size(), after_first + 5); // frames 5..9 added only
	for (int f = 5; f <= 20; ++f) {
		auto const *s = FindSample(snap->samples, f);
		ASSERT_NE(nullptr, s) << "frame " << f;
		EXPECT_EQ(TrackStatus::Ok, s->status) << "frame " << f;
	}
}

TEST(motion_track_session, seed_fetch_preserves_decode_error_stop_reason) {
	auto scene = MakeScene(kVx, 0.0);
	struct SeedFailReader final : MotionFrameReader {
		FrameReadResult FetchGray(int, RoiRect, GrayPatch&) override {
			return {FrameReadStatus::DecodeError, "seed boom"};
		}
	} reader;
	TranslationTrackerBackend backend;
	MotionTrackSession session(Domains(0, 39), kObject, TrackDirection::Forward,
							   TrackModel::Translation);
	session.SetBackendSeed(0, kObject, CenterX(0), CenterY());
	auto lease = VideoProviderLeaseState::Create();
	auto handle = lease->Acquire();
	auto stop = session.RunAnalyze(reader, backend, handle, {});
	EXPECT_EQ(AnalyzeStopReason::DecodeError, stop);
	EXPECT_EQ(AnalyzeStopReason::DecodeError, session.Capture()->stop_reason);
	EXPECT_EQ("seed boom", session.Capture()->diagnostic_message);
}

namespace {
MotionTrackSnapshot SnapshotWithSamples(TrackModel model,
										std::vector<TrackSample> samples) {
	MotionTrackSnapshot snap;
	snap.model = model;
	snap.samples = std::move(samples);
	return snap;
}

TrackSample OkSample(int frame, double cx, double cy) {
	TrackSample s;
	s.frame = frame;
	s.status = TrackStatus::Ok;
	s.center_x = cx;
	s.center_y = cy;
	return s;
}
} // namespace

TEST(motion_track_session, relative_projection_reuses_the_reference_pose_before_pixel_rounding) {
	auto sample = OkSample(52, 110.25, 70.5);
	sample.transform.matrix = {0, -1, 10.25, 1, 0, -29.5, 0, 0, 1};
	RoiRideAnchor anchor{.valid = true, .frame = 24, .center_x = 100, .center_y = 100, .m00 = 2, .m11 = 2};
	auto const projected = RelativeStorageTransform(sample, anchor, TrackModel::Similarity);
	ASSERT_TRUE(projected);
	auto const& m = projected->matrix;
	EXPECT_DOUBLE_EQ(100.25, m[0] * 140 + m[1] * 120 + m[2]);
	EXPECT_DOUBLE_EQ(90.5, m[3] * 140 + m[4] * 120 + m[5]);
	anchor.m00 = 0;
	EXPECT_FALSE(RelativeStorageTransform(sample, anchor, TrackModel::Similarity));
}

TEST(plane_edit_session, tracking_settings_preserve_preferences_across_models_and_output_modes) {
	ApplyPlanOptions preferred;
	preferred.smooth_frames = 5;
	preferred.apply_fad = true;
	preferred.stabilization.enable = true;
	preferred.scale_border = true;
	preferred.compact_epsilon = 0.42;
	preferred.position_decimals = 3;
	for (auto mode : {ApplyMode::Compact, ApplyMode::Exact}) {
		preferred.mode = mode;
		for (auto model : {TrackModel::Affine, TrackModel::Homography, TrackModel::Similarity, TrackModel::Translation}) {
			SCOPED_TRACE(static_cast<int>(model));
			auto const settings = aegisub::plane_edit::ResolveTrackingSettings(model, preferred, true);
			bool const translation = model == TrackModel::Translation;
			bool const similarity = model == TrackModel::Similarity;
			bool const growth = similarity && mode == ApplyMode::Exact;
			EXPECT_EQ(translation, settings.translation);
			EXPECT_EQ(translation, settings.template_refresh);
			EXPECT_EQ(translation, settings.apply.apply_fad);
			EXPECT_EQ(translation ? 5 : 0, settings.apply.smooth_frames);
			bool const jitter = similarity || translation;
			EXPECT_EQ(jitter, settings.can_stabilize);
			EXPECT_EQ(jitter, settings.apply.stabilization.enable);
			EXPECT_EQ(growth, settings.apply.scale_border);
			EXPECT_EQ(growth, settings.apply.scale_shadow);
			EXPECT_EQ(growth, settings.apply.scale_blur);
			EXPECT_EQ(mode, settings.apply.mode);
			EXPECT_DOUBLE_EQ(0.42, settings.apply.compact_epsilon);
			EXPECT_EQ(3, settings.apply.position_decimals);
		}
	}
	preferred.scale_border = false;
	preferred.stabilization.enable = false;
	preferred.apply_fad = false;
	auto const zoom = aegisub::plane_edit::ResolveTrackingSettings(TrackModel::Similarity, preferred, false);
	EXPECT_TRUE(zoom.can_scale_effects);
	EXPECT_TRUE(zoom.can_stabilize);
	EXPECT_FALSE(zoom.apply.scale_border);
	EXPECT_FALSE(zoom.apply.stabilization.enable);
	auto const move = aegisub::plane_edit::ResolveTrackingSettings(TrackModel::Translation, preferred, false);
	EXPECT_FALSE(move.template_refresh);
	EXPECT_FALSE(move.apply.apply_fad);
}

TEST(plane_edit_session, disabled_rotation_keeps_the_same_reference_for_binding_and_repair) {
	auto sample = OkSample(1, 10, 20);
	sample.transform.matrix = {0, -2, 10, 2, 0, 20, 0, 0, 1};
	auto track = SnapshotWithSamples(TrackModel::Similarity, {OkSample(0, 0, 0), sample});
	auto const source = perspective::MakeQuad({.left = 10, .top = 20, .right = 110, .bottom = 60});
	aegisub::plane_edit::PlaneEditSession session;
	session.Bind({17});
	session.Measure(0, source, {.first = 0, .last = 1}, false);
	ApplyPlanInput input;
	input.timecodes = agi::vfr::Framerate(25.0);
	input.video_frame_count = 2;
	input.options.channels.rotation = false;
	auto target = session.TargetAt(0, track, 1, input.timecodes, true, input.options.channels);
	ASSERT_TRUE(target);
	EXPECT_DOUBLE_EQ(30, (*target)[0].x);
	EXPECT_DOUBLE_EQ(60, (*target)[0].y);
	ASSERT_TRUE(session.BindFrame(0, track, 1, input.options.channels));
	auto layout = BindOutline(track, 1, source, source, input.options.channels);
	ASSERT_TRUE(layout);
	EXPECT_EQ(layout->matrix, session.At(0).layout->matrix);
	auto shifted = source;
	for (auto& corner : shifted) corner.x += 10;
	ASSERT_EQ(aegisub::plane_edit::EditResult::Ready, session.StageEdit(input, 0, track, 1, shifted, FrameInterval{1, 1}, {}));
	EXPECT_DOUBLE_EQ(5, input.repairs.at(0).at(1)[0].x);
	EXPECT_DOUBLE_EQ(0, input.repairs.at(0).at(1)[0].y);
}

TEST(plane_edit_session, edits_follow_original_ids_and_never_bridge_missing_frames) {
	auto track = SnapshotWithSamples(TrackModel::Translation, {OkSample(0, 0, 0), OkSample(2, 10, 5), OkSample(3, 15, 6)});
	perspective::Quad const source{{{.x = 10, .y = 20}, {.x = 110, .y = 20}, {.x = 110, .y = 60}, {.x = 10, .y = 60}}};
	agi::vfr::Framerate const fps(25.0);
	aegisub::plane_edit::PlaneEditSession session;
	session.Bind({17, 42});
	for (size_t i : {0, 1})
		session.Measure(i, source, {.first = 0, .last = 2}, false);
	ASSERT_TRUE(session.BindFrame(1, track, 2));
	EXPECT_FALSE(session.BindFrame(1, track, 1));
	session.Bind({42, 17});
	auto const bound = session.TargetAt(0, track, 2, fps);
	auto const other = session.TargetAt(1, track, 2, fps);
	ASSERT_TRUE(bound);
	ASSERT_TRUE(other);
	EXPECT_NEAR(10, (*bound)[0].x, 1e-8);
	EXPECT_NEAR(20, (*other)[0].x, 1e-8);
	EXPECT_FALSE(session.TargetAt(0, track, 1, fps));
	EXPECT_FALSE(session.TargetAt(0, track, 3, fps));
	ApplyPlanInput input;
	EXPECT_THROW(session.FillEdits(input, {17, 42}), std::logic_error);
	EXPECT_TRUE(input.layouts.empty());
	session.FillEdits(input, {42, 17});
	ASSERT_EQ(1u, input.layouts.size());
	EXPECT_NEAR(-10, input.layouts.at(0).matrix[2], 1e-8);
}

TEST(plane_edit_session, temporary_static_drags_leave_the_bound_layout_intact) {
	using namespace perspective;
	aegisub::plane_edit::PlaneEditSession session;
	session.Bind({17, 42});
	auto track = SnapshotWithSamples(TrackModel::Translation, {OkSample(0, 0, 0), OkSample(2, 10, 5)});
	Quad const source{{{.x = 10, .y = 20}, {.x = 110, .y = 20}, {.x = 110, .y = 60}, {.x = 10, .y = 60}}};
	session.Measure(1, source, {.first = 0, .last = 2}, false);
	ASSERT_TRUE(session.BindFrame(1, track, 2));
	EXPECT_FALSE(session.CanWriteStatic(42));
	ASSERT_TRUE(session.BeginTemporary(1));
	EXPECT_FALSE(session.BeginTemporary(0));
	auto& quad = session.QuadEditor();
	ASSERT_EQ(PerspectiveQuadEditError::None, quad.Bind(source, true, true));
	for (int i = 0; i < 3; ++i) {
		ASSERT_EQ(PerspectiveQuadEditError::None, quad.BeginGesture(PerspectiveQuadHandle::Center, {.x = 60, .y = 40}));
		ASSERT_EQ(PerspectiveQuadEditError::None, quad.UpdateGesture({.x = 75, .y = 40}));
		ASSERT_EQ(PerspectiveQuadEditError::None, i == 2 ? quad.CancelGesture() : quad.FinishGesture());
	}
	ASSERT_TRUE(quad.Target());
	EXPECT_DOUBLE_EQ(40, quad.Target()->front().x);
	session.Bind({42, 17});
	EXPECT_EQ(42, session.TemporaryLine());
	session.EndTemporary();
	EXPECT_FALSE(quad.IsBound());
	EXPECT_FALSE(session.CanWriteStatic(42));
	auto target = session.TargetAt(0, track, 0, agi::vfr::Framerate(25.0));
	ASSERT_TRUE(target);
	EXPECT_NEAR(0, target->front().x, 1e-8);
	EXPECT_EQ(2, session.At(0).binding_frame);
	session.Bind({17});
	EXPECT_TRUE(session.CanWriteStatic(42));
	EXPECT_FALSE(session.CanWriteStatic(17));
}

TEST(plane_edit_session, tracked_drag_uses_final_pointer_and_preserves_parked_static_target) {
	using namespace perspective;
	using Session = aegisub::plane_edit::PlaneEditSession;
	Session session;
	session.Bind({17, 42});
	Quad const source{{{.x = 10, .y = 20}, {.x = 110, .y = 20}, {.x = 110, .y = 60}, {.x = 10, .y = 60}}};
	auto& quad = session.QuadEditor();
	ASSERT_EQ(PerspectiveQuadEditError::None, quad.Bind(source, true, true));
	ASSERT_EQ(PerspectiveQuadEditError::None, quad.Nudge({.x = 25, .y = 0}));
	Session::GestureContext const start{.line_id = 42, .frame = 3, .generation = 7};
	auto begin = [&] { return session.BeginDrag(start, PerspectiveQuadHandle::Center, {.x = 60, .y = 40}, source); };
	for (auto stale : {Session::GestureContext{.line_id = 17, .frame = 3, .generation = 7},
					   Session::GestureContext{.line_id = 42, .frame = 4, .generation = 7},
					   Session::GestureContext{.line_id = 42, .frame = 3, .generation = 8}}) {
		ASSERT_EQ(PerspectiveQuadEditError::None, begin());
		ASSERT_EQ(PerspectiveQuadEditError::None, quad.UpdateGesture({.x = 68, .y = 40}));
		EXPECT_FALSE(session.FinishTrackedDrag(stale, {.x = 90, .y = 40}, {}, {}));
		EXPECT_FALSE(quad.IsGestureActive());
		ASSERT_TRUE(quad.Target());
		EXPECT_DOUBLE_EQ(35, quad.Target()->front().x);
	}
	ASSERT_EQ(PerspectiveQuadEditError::None, begin());
	auto result = session.FinishTrackedDrag(start, {.x = 90, .y = 40}, {}, {});
	ASSERT_TRUE(result);
	EXPECT_DOUBLE_EQ(40, result->front().x);
	EXPECT_DOUBLE_EQ(35, quad.Target()->front().x);
	ASSERT_EQ(PerspectiveQuadEditError::None, begin());
	EXPECT_FALSE(session.FinishTrackedDrag(start, {.x = 60, .y = 40}, {}, {}));
}

struct plane_edit_snap : testing::Test {
	using Session = aegisub::plane_edit::PlaneEditSession;
	Session session;
	Session::GestureContext const current{.line_id = 42, .frame = 3, .generation = std::nullopt};
	std::vector<unsigned char> pixels = std::vector<unsigned char>(128 * 128 * 4, 0);
	Session::SnapFrame frame{.frame = 3, .image = {.data = pixels.data(), .stride = 512, .width = 128, .height = 128}, .width = 64, .height = 64};

	void Begin(double right_y = 14) {
		using namespace perspective;
		Quad const source{{{.x = 12, .y = 12}, {.x = 55, .y = right_y}, {.x = 55, .y = 50}, {.x = 12, .y = 50}}};
		for (int y = 36; y < 128; ++y) {
			std::fill_n(&pixels[((128 * y) + 32) * 4], (128 - 32) * 4, 255);
		}
		ASSERT_EQ(PerspectiveQuadEditError::None, session.QuadEditor().Bind(source, true, true));
		ASSERT_EQ(PerspectiveQuadEditError::None, session.BeginDrag(current, PerspectiveQuadHandle::TopLeft, source.front()));
	}

	void Update(Session::SnapFrame const& image, perspective::PerspectiveQuadGestureModifiers modifiers = {}) {
		ASSERT_EQ(perspective::PerspectiveQuadEditError::None, session.UpdateDrag(current, {.x = 15, .y = 16}, modifiers, image));
	}

	std::optional<perspective::Quad> DragTrackedEdge(double bottom) {
		using namespace perspective;
		Session::GestureContext const tracked{.line_id = 42, .frame = 3, .generation = 7};
		std::fill(pixels.begin() + (36 * 512), pixels.end(), 255);
		frame.width = frame.height = 128;
		Quad const source{{{.x = 10, .y = 25}, {.x = 110, .y = 25}, {.x = 110, .y = bottom}, {.x = 10, .y = bottom}}};
		EXPECT_EQ(PerspectiveQuadEditError::None, session.BeginDrag(tracked, PerspectiveQuadHandle::EdgeTop, {.x = 60, .y = 25}, source));
		return session.FinishTrackedDrag(tracked, {.x = 60, .y = 32}, {}, frame);
	}
};

TEST_F(plane_edit_snap, maps_the_intersection_back_to_script_coordinates) {
	Begin();
	Update(frame);
	ASSERT_TRUE(session.SnapPoint());
	auto const& quad = session.QuadEditor();
	EXPECT_NEAR(16, quad.Target()->front().x, .125);
	EXPECT_NEAR(18, quad.Target()->front().y, .125);
}

TEST_F(plane_edit_snap, control_click_snaps_without_drag_and_allows_manual_adjustment) {
	using namespace perspective;
	Begin();
	Update({});
	auto& quad = session.QuadEditor();
	ASSERT_EQ(PerspectiveQuadEditError::None, quad.FinishGesture());
	ASSERT_EQ(PerspectiveQuadEditError::None, session.BeginDrag(current, PerspectiveQuadHandle::TopLeft, quad.Target()->front()));
	Update(frame);
	EXPECT_FALSE(quad.GestureChanged());
	Update(frame, {.symmetric = true});
	ASSERT_TRUE(session.SnapPoint());
	EXPECT_NEAR(16, quad.Target()->front().x, .125);
	EXPECT_NEAR(18, quad.Target()->front().y, .125);
	EXPECT_DOUBLE_EQ(55, (*quad.Target())[2].x);
	ASSERT_EQ(PerspectiveQuadEditError::None, quad.FinishGesture());
	ASSERT_EQ(PerspectiveQuadEditError::None, session.BeginDrag(current, PerspectiveQuadHandle::TopLeft, quad.Target()->front()));
	Update({});
	EXPECT_DOUBLE_EQ(15, quad.Target()->front().x);
	EXPECT_DOUBLE_EQ(16, quad.Target()->front().y);
}

TEST_F(plane_edit_snap, disabling_snap_restores_the_unmodified_pointer) {
	Begin();
	Update(frame);
	auto const& quad = session.QuadEditor();
	Update({});
	EXPECT_FALSE(session.SnapPoint());
	EXPECT_DOUBLE_EQ(15, quad.Target()->front().x);
	EXPECT_DOUBLE_EQ(16, quad.Target()->front().y);
}

TEST_F(plane_edit_snap, far_end_outside_the_normal_band_keeps_the_pointer) {
	// A vertical gap of 12 pixels here needs 12.06 along the sloped edge normal.
	Begin(12);
	Update(frame);
	EXPECT_FALSE(session.SnapPoint());
	EXPECT_DOUBLE_EQ(15, session.QuadEditor().Target()->front().x);
	EXPECT_DOUBLE_EQ(16, session.QuadEditor().Target()->front().y);
}

TEST_F(plane_edit_snap, modifiers_recompute_from_the_drag_start) {
	Begin();
	Update(frame);
	auto const& quad = session.QuadEditor();
	Update(frame, {.axis_locked = true});
	EXPECT_DOUBLE_EQ(12, quad.Target()->front().x);
	EXPECT_DOUBLE_EQ(16, quad.Target()->front().y);
	Update(frame, {.symmetric = true});
	EXPECT_DOUBLE_EQ(52, (*quad.Target())[2].x);
	EXPECT_DOUBLE_EQ(46, (*quad.Target())[2].y);
}

TEST_F(plane_edit_snap, stale_frame_drops_snap_and_cancel_restores_the_original) {
	Begin();
	Update(frame);
	frame.frame = 4;
	Update(frame);
	EXPECT_FALSE(session.SnapPoint());
	auto& quad = session.QuadEditor();
	EXPECT_DOUBLE_EQ(15, quad.Target()->front().x);
	ASSERT_EQ(perspective::PerspectiveQuadEditError::None, quad.CancelGesture());
	EXPECT_DOUBLE_EQ(12, quad.Target()->front().x);
}
TEST_F(plane_edit_snap, tracked_edge_snaps_on_release) {
	auto result = DragTrackedEdge(80);
	ASSERT_TRUE(result);
	EXPECT_NEAR(36, (*result)[0].y, .25);
	EXPECT_NEAR(36, (*result)[1].y, .25);
	EXPECT_FALSE(session.QuadEditor().Target());
}

TEST_F(plane_edit_snap, collapsing_candidate_keeps_the_raw_edge) {
	auto result = DragTrackedEdge(36);
	ASSERT_TRUE(result);
	EXPECT_DOUBLE_EQ(32, result->front().y);
}

TEST(plane_edit_session, whole_track_drags_start_from_the_accepted_layout) {
	using namespace aegisub::plane_edit;
	auto const track = SnapshotWithSamples(TrackModel::Translation, {OkSample(0, 0, 0)});
	perspective::Quad const source{{{.x = 10, .y = 20}, {.x = 110, .y = 20}, {.x = 110, .y = 60}, {.x = 10, .y = 60}}};
	PlaneEditSession session;
	session.Bind({17});
	session.Measure(0, source, {.first = 0, .last = 0}, false);
	TrackTransform accepted;
	accepted.matrix[2] = 50;
	session.SetLayout(0, accepted, 0);
	ApplyPlanInput input;
	input.timecodes = agi::vfr::Framerate(25.0);
	for (int offset : {55, 48}) {
		SCOPED_TRACE(offset);
		auto target = source;
		for (auto& point : target) point.x += offset;
		ASSERT_EQ(EditResult::Ready, session.StageEdit(input, 0, track, 0, target, std::nullopt, {}));
		EXPECT_NEAR(offset, input.layouts.at(0).matrix[2], 1e-8);
		auto const current = session.TargetAt(0, track, 0, input.timecodes);
		ASSERT_TRUE(current);
		EXPECT_NEAR(60, (*current)[0].x, 1e-8);
	}
}

TEST(motion_track_session, coverage_holds_only_bounded_failures_without_an_apply_plan) {
	std::vector<TrackSample> samples{OkSample(1, 0, 0), OkSample(2, 0, 0), OkSample(3, 0, 0),
		OkSample(5, 0, 0), OkSample(6, 0, 0), OkSample(7, 0, 0)};
	for (auto i : {0, 2, 3, 5}) samples[i].status = TrackStatus::Failed;
	auto const coverage = ResolveCoverage(samples, {.first = 1, .last = 7}, {.first = 1, .last = 7});
	ASSERT_EQ(7u, coverage.size());
	EXPECT_EQ(nullptr, coverage[0]);
	EXPECT_EQ(&samples[1], coverage[1]);
	EXPECT_EQ(&samples[1], coverage[2]);
	EXPECT_EQ(nullptr, coverage[3]);
	EXPECT_EQ(&samples[1], coverage[4]);
	EXPECT_EQ(&samples[4], coverage[5]);
	EXPECT_EQ(nullptr, coverage[6]);
	FrameInterval const inner{.first = 3, .last = 5};
	EXPECT_EQ(&samples[1], ResolveCoverage(samples, {.first = 2, .last = 6}, inner).at(0));
	EXPECT_EQ(nullptr, ResolveCoverage(samples, {.first = 2, .last = 5}, inner).at(0));
	EXPECT_EQ(nullptr, ResolveCoverage(samples, {.first = 3, .last = 6}, inner).at(2));
}

TEST(plane_edit_session, range_selection_requires_tracked_anchors_but_allows_retracking_a_gap) {
	auto track = SnapshotWithSamples(TrackModel::Translation,
		{OkSample(4, 0, 0), OkSample(5, 1, 0), OkSample(6, 2, 0), OkSample(8, 4, 0)});
	track.decode_interval = {.first = 0, .last = 10};
	track.direction_domain = {.first = 4, .last = 10};
	track.samples[1].status = TrackStatus::Failed;
	EXPECT_TRUE(track.CanRepair({4, 8}));
	EXPECT_FALSE(track.CanRepair({8, 4}));
	EXPECT_FALSE(track.CanRepair({5, 8}));
	EXPECT_FALSE(track.CanRepair({4, 7}));
	EXPECT_FALSE(track.CanRepair({4, 10}));
	EXPECT_FALSE(track.CanRepair({6, 6}));
	track.direction_domain = {.first = 6, .last = 10};
	EXPECT_FALSE(track.CanRepair({4, 8}));
	track.direction_domain = {.first = 0, .last = 6};
	EXPECT_FALSE(track.CanRepair({4, 8}));
	EXPECT_TRUE(track.CanRepair({4, 6}));
}

TEST(plane_edit_session, single_frame_can_correct_a_hold_but_range_interpolation_requires_tracking) {
	using namespace aegisub::plane_edit;
	auto track = SnapshotWithSamples(TrackModel::Translation, {OkSample(1, 10, 0), OkSample(3, 30, 0)});
	track.direction_domain = track.decode_interval = {.first = 0, .last = 4};
	PlaneEditSession session;
	session.Bind({17});
	perspective::Quad const source{{{.x = 10, .y = 20}, {.x = 110, .y = 20}, {.x = 110, .y = 60}, {.x = 10, .y = 60}}};
	session.Measure(0, source, track.direction_domain, false);
	ApplyPlanInput input;
	input.video_frame_count = 5;
	input.timecodes = agi::vfr::Framerate(25.0);
	input.options = ResolveTrackingSettings(track.model, {}, false).apply;
	for (int frame : {0, 2, 4}) {
		auto target = source;
		for (auto& p : target) {
			p.x += 40;
		}
		FrameInterval const single{.first = frame, .last = frame};
		ASSERT_EQ(EditResult::Ready, session.StageEdit(input, 0, track, frame, target, single, {}));
		EXPECT_NEAR(frame == 4 ? 10 : 30, input.repairs.at(0).at(frame)[0].x, 1e-8);
	}
	EXPECT_EQ(EditResult::Gap, session.StageEdit(input, 0, track, 2, source, FrameInterval{.first = 1, .last = 3}, {}));
}

TEST(plane_edit_session, frame_edits_preserve_neighbors_and_range_interpolation) {
	using namespace aegisub::plane_edit;
	auto track = SnapshotWithSamples(TrackModel::Translation,
		{OkSample(0, 0, 0), OkSample(1, 0, 0), OkSample(2, 0, 0), OkSample(3, 0, 0), OkSample(4, 0, 0)});
	perspective::Quad const source{{{.x = 10, .y = 20}, {.x = 110, .y = 20}, {.x = 110, .y = 60}, {.x = 10, .y = 60}}};
	PlaneEditSession session;
	session.Bind({17});
	FrameInterval const span{.first = 0, .last = 4};
	session.Measure(0, source, span, false);
	ApplyPlanInput input;
	input.video_frame_count = 5;
	input.timecodes = agi::vfr::Framerate(25.0);
	auto edit = [&](int frame, double offset, FrameInterval range) {
		auto target = source;
		for (auto& p : target) p.y += offset;
		ASSERT_EQ(EditResult::Ready, session.StageEdit(input, 0, track, frame, target, range, {}));
		session.SetRepair(0, std::move(input.repairs.at(0)));
	};
	edit(2, 10, span);
	for (int frame : {1, 2, 0, 4}) edit(frame, 20 + frame, {.first = frame, .last = frame});
	auto check = [&](std::array<double, 5> expected) {
		for (int i = 0; i < 5; ++i) {
			auto target = session.TargetAt(0, track, i, input.timecodes);
			ASSERT_TRUE(target);
			EXPECT_NEAR(expected[i], (*target)[0].y, 1e-8) << i;
		}
	};
	check({40, 41, 42, 25, 44});
	ASSERT_TRUE(session.UndoRepair());
	check({40, 41, 42, 25, 20});
}

TEST(plane_edit_session, selective_repair_undo_is_reversible_and_follows_line_ids) {
	aegisub::plane_edit::PlaneEditSession session;
	session.Bind({17, 42});
	RepairKeys repair{{5, {}}};
	repair.at(5)[0].x = 3;
	session.SetRepair(0, repair);
	session.SetLayout(0, {}, 8);
	session.SetLayout(0, {}, 8);
	session.Bind({42, 17});
	ASSERT_TRUE(session.UndoRepair());
	EXPECT_FALSE(session.UndoRepair());
	EXPECT_TRUE(session.At(1).repairs.empty());
	EXPECT_EQ(8, session.At(1).binding_frame);
	ASSERT_TRUE(session.StepHistory(false));
	EXPECT_EQ(3, session.At(1).repairs.at(5)[0].x);
	EXPECT_TRUE(session.CanUndoRepair());
	ASSERT_TRUE(session.StepHistory(true));
	EXPECT_TRUE(session.At(1).repairs.empty());
	EXPECT_EQ(8, session.At(1).binding_frame);
	ASSERT_TRUE(session.StepHistory(false));
	ASSERT_TRUE(session.StepHistory(false));
	EXPECT_FALSE(session.At(1).layout);
	session.SetLayout(0, {}, 3);
	EXPECT_FALSE(session.StepHistory(true));
	session.Bind({42});
	EXPECT_FALSE(session.CanUndoRepair());
	ASSERT_TRUE(session.StepHistory(false));
	EXPECT_FALSE(session.StepHistory(false));
}

TEST(plane_edit_session, repair_keeps_endpoints_and_undo_follows_remaining_line) {
	using namespace aegisub::plane_edit;
	auto track = SnapshotWithSamples(TrackModel::Translation, {OkSample(0, 0, 0), OkSample(1, 5, 0), OkSample(2, 10, 0)});
	perspective::Quad const source{{{.x = 10, .y = 20}, {.x = 110, .y = 20}, {.x = 110, .y = 60}, {.x = 10, .y = 60}}};
	FrameInterval const span{.first = 0, .last = 2};
	PlaneEditSession session;
	session.Bind({17, 42});
	ApplyPlanInput input;
	input.timecodes = agi::vfr::Framerate(25.0);
	for (size_t i : {0, 1}) {
		session.Measure(i, source, span, false);
		int const cuts[] = {1};
		EXPECT_EQ(EditResult::SceneBoundary, session.StageEdit(input, i, track, 1, source, span, cuts));
		EXPECT_FALSE(input.repairs.contains(i));
		ASSERT_EQ(EditResult::Ready, session.StageEdit(input, i, track, 1, source, span, {}));
		session.SetRepair(i, std::move(input.repairs.at(i)));
	}
	session.Bind({17});
	for (int frame : {0, 1, 2}) {
		auto const target = session.TargetAt(0, track, frame, input.timecodes);
		ASSERT_TRUE(target);
		EXPECT_NEAR(frame == 2 ? 20 : 10, (*target)[0].x, 1e-8);
	}
	ASSERT_TRUE(session.UndoRepair());
	EXPECT_FALSE(session.CanUndoRepair());
	auto const restored = session.TargetAt(0, track, 1, input.timecodes);
	ASSERT_TRUE(restored);
	EXPECT_NEAR(15, (*restored)[0].x, 1e-8);
}

TEST(motion_track_session, later_line_keeps_its_drawn_position_at_its_own_reference_frame) {
	auto snap = SnapshotWithSamples(TrackModel::Translation, {OkSample(24, 100, 80), OkSample(52, 135, 70)});
	snap.origin_center_x = 100;
	snap.origin_center_y = 80;
	perspective::Quad const source{{{.x = 10, .y = 20}, {.x = 110, .y = 20}, {.x = 110, .y = 60}, {.x = 10, .y = 60}}};
	auto target = source;
	for (auto& p : target) p.x += 12;
	auto layout = BindOutline(snap, 52, source, target);
	ASSERT_TRUE(layout);
	EXPECT_NEAR(-23, layout->matrix[2], 1e-8);
	EXPECT_NEAR(10, layout->matrix[5], 1e-8);
	EXPECT_FALSE(BindOutline(snap, 40, source, target));
}

TEST(motion_track_session, ride_anchor_requires_ok_sample_at_frame) {
	auto snap = SnapshotWithSamples(TrackModel::Translation,
									{OkSample(0, 100, 100), OkSample(10, 200, 150)});
	auto const anchor = RideAnchorAtFrame(snap, 0);
	ASSERT_TRUE(anchor.valid);
	EXPECT_EQ(0, anchor.frame);
	EXPECT_DOUBLE_EQ(100.0, anchor.center_x);
	EXPECT_DOUBLE_EQ(100.0, anchor.center_y);
	// Translation anchors keep the identity linear part.
	EXPECT_DOUBLE_EQ(1.0, anchor.m00);
	EXPECT_DOUBLE_EQ(0.0, anchor.m01);

	// Frame without a sample at all.
	EXPECT_FALSE(RideAnchorAtFrame(snap, 5).valid);
}

TEST(motion_track_session, ride_preserves_quad_corners_before_rounding_the_crop) {
	auto snap = SnapshotWithSamples(TrackModel::Translation, {OkSample(0, 100, 100), OkSample(10, 200.25, 150.5)});
	SamplingRegion region{.bounds = {.x = 88, .y = 92, .w = 24, .h = 16},
		.quad = perspective::Quad{{{.x = 92, .y = 92}, {.x = 112, .y = 96}, {.x = 108, .y = 108}, {.x = 88, .y = 104}}}};
	auto const mapped = MapRegionToFrame(snap, 10, region, RideAnchorAtFrame(snap, 0));
	ASSERT_TRUE(mapped.quad);
	EXPECT_DOUBLE_EQ(192.25, mapped.quad->front().x);
	EXPECT_DOUBLE_EQ(142.5, mapped.quad->front().y);
	EXPECT_EQ(188, mapped.bounds.x);
	EXPECT_EQ(142, mapped.bounds.y);
	EXPECT_EQ(25, mapped.bounds.w);
	EXPECT_EQ(17, mapped.bounds.h);
}

TEST(motion_track_session, map_roi_to_frame_rides_translation) {
	auto snap = SnapshotWithSamples(TrackModel::Translation,
									{OkSample(0, 100, 100), OkSample(10, 200, 150)});
	auto const anchor = RideAnchorAtFrame(snap, 0);

	// A box edited at the anchor frame rides the trajectory: the offset the
	// tracked center accumulated by frame 10 carries the rectangle along.
	RoiRect const roi{88, 92, 24, 16};
	RoiRect const mapped = MapRegionToFrame(snap, 10, {.bounds = roi}, anchor).bounds;
	EXPECT_EQ(188, mapped.x);
	EXPECT_EQ(142, mapped.y);
	EXPECT_EQ(24, mapped.w);
	EXPECT_EQ(16, mapped.h);

	// Without a ride at either end the rectangle passes through unchanged:
	// that is the raw-storage fallback Analyze seeds with.
	EXPECT_EQ(roi.x, MapRegionToFrame(snap, 5, {.bounds = roi}, anchor).bounds.x);
	EXPECT_EQ(roi.y, MapRegionToFrame(snap, 5, {.bounds = roi}, anchor).bounds.y);
	RoiRideAnchor invalid;
	EXPECT_EQ(roi.x, MapRegionToFrame(snap, 10, {.bounds = roi}, invalid).bounds.x);
	EXPECT_EQ(roi.y, MapRegionToFrame(snap, 10, {.bounds = roi}, invalid).bounds.y);
}

TEST(motion_track_session, map_roi_to_frame_rotates_similarity_bbox) {
	TrackSample rotated = OkSample(5, 150, 120);
	// +90 degrees: (dx, dy) -> (-dy, dx).
	rotated.transform.matrix = {0.0, -1.0, 0.0,
								1.0, 0.0, 0.0,
								0.0, 0.0, 1.0};
	auto snap = SnapshotWithSamples(
		TrackModel::Similarity, {OkSample(0, 100, 100), rotated});
	auto const anchor = RideAnchorAtFrame(snap, 0);

	// 24x16 at the anchor becomes the bounding box of the rotated quad:
	// 16 wide, 24 tall, centered on the frame-5 sample.
	RoiRect const mapped = MapRegionToFrame(snap, 5, {.bounds = {.x = 88, .y = 92, .w = 24, .h = 16}}, anchor).bounds;
	EXPECT_EQ(142, mapped.x);
	EXPECT_EQ(108, mapped.y);
	EXPECT_EQ(16, mapped.w);
	EXPECT_EQ(24, mapped.h);
}

TEST(motion_track_session, map_roi_to_frame_encloses_fractional_corners) {
	TrackSample scaled = OkSample(5, 100, 100);
	scaled.transform.matrix = {1.05, 0.0, 0.0,
							   0.0, 1.05, 0.0,
							   0.0, 0.0, 1.0};
	auto snap = SnapshotWithSamples(
		TrackModel::Similarity, {OkSample(0, 100, 100), scaled});
	auto const anchor = RideAnchorAtFrame(snap, 0);

	// Corners at 90 and 110 map to 89.5 and 110.5. Nearest rounding of both
	// extrema would shrink to [90, 110); floor/ceil keeps every source pixel.
	RoiRect const mapped = MapRegionToFrame(snap, 5, {.bounds = {.x = 90, .y = 90, .w = 20, .h = 20}}, anchor).bounds;
	EXPECT_EQ(89, mapped.x);
	EXPECT_EQ(89, mapped.y);
	EXPECT_EQ(22, mapped.w);
	EXPECT_EQ(22, mapped.h);
}

TEST(motion_track_session, homography_roi_ride_divides_by_projective_denominator) {
	TrackSample projected = OkSample(1, 120, 90);
	// T(20,-10) * K, where K has denominator 1 + 0.01*x.
	projected.transform.matrix = {1.2, 0, 20, -0.1, 1, -10, 0.01, 0, 1};
	auto snap = SnapshotWithSamples(TrackModel::Homography,
									{OkSample(0, 100, 100), projected});
	snap.origin_center_x = snap.origin_center_y = 100;
	auto const anchor = RideAnchorAtFrame(snap, 0);
	auto const mapped = MapRegionToFrame(snap, 1, {.bounds = {.x = 90, .y = 90, .w = 20, .h = 20}}, anchor).bounds;
	EXPECT_EQ(108, mapped.x);
	EXPECT_EQ(78, mapped.y);
	EXPECT_EQ(22, mapped.w);
	EXPECT_EQ(24, mapped.h);
	auto const projective_anchor = RideAnchorAtFrame(snap, 1);
	EXPECT_DOUBLE_EQ(0.01, projective_anchor.p);
	EXPECT_NEAR(1, projective_anchor.m00, 1e-12);
	// The same-frame ride includes K^-1 and must preserve the rectangle.
	auto const unchanged = MapRegionToFrame(snap, 1, {.bounds = mapped}, projective_anchor).bounds;
	EXPECT_EQ(mapped.x, unchanged.x);
	EXPECT_EQ(mapped.y, unchanged.y);
	EXPECT_EQ(mapped.w, unchanged.w);
	EXPECT_EQ(mapped.h, unchanged.h);
}

TEST(motion_track_session, roi_crossing_projective_horizon_is_not_mapped) {
	TrackSample projected = OkSample(1, 100, 100);
	projected.transform.matrix[6] = 0.1;
	auto snap = SnapshotWithSamples(TrackModel::Homography,
									{OkSample(0, 100, 100), projected});
	snap.origin_center_x = snap.origin_center_y = 100;
	RoiRect const roi{.x = 80, .y = 90, .w = 40, .h = 20};
	auto const mapped = MapRegionToFrame(snap, 1, {.bounds = roi}, RideAnchorAtFrame(snap, 0)).bounds;
	EXPECT_EQ(roi.x, mapped.x);
	EXPECT_EQ(roi.y, mapped.y);
	EXPECT_EQ(roi.w, mapped.w);
	EXPECT_EQ(roi.h, mapped.h);
}

TEST(motion_track_session, reseed_roi_anchor_uses_accumulated_linear_part) {
	TrackSample rotated = OkSample(5, 150, 120);
	rotated.transform.matrix = {0.0, -1.0, 0.0,
								1.0, 0.0, 0.0,
								0.0, 0.0, 1.0};
	auto snap = SnapshotWithSamples(
		TrackModel::Similarity, {OkSample(0, 100, 100), rotated});

	auto const anchor = ReseedRoiAnchor(snap, 5, 150.0, 120.0);
	ASSERT_TRUE(anchor.valid);
	EXPECT_EQ(5, anchor.frame);
	EXPECT_DOUBLE_EQ(150.0, anchor.center_x);
	EXPECT_DOUBLE_EQ(120.0, anchor.center_y);
	EXPECT_DOUBLE_EQ(0.0, anchor.m00);
	EXPECT_DOUBLE_EQ(-1.0, anchor.m01);
	EXPECT_DOUBLE_EQ(1.0, anchor.m10);
	EXPECT_DOUBLE_EQ(0.0, anchor.m11);

	// The Continue seed rectangle is already storage at the seed frame. An
	// identity linear part would rotate it again; the reseed pose must not.
	RoiRect const roi{142, 108, 16, 24};
	RoiRect const mapped = MapRegionToFrame(snap, 5, {.bounds = roi}, anchor).bounds;
	EXPECT_EQ(roi.x, mapped.x);
	EXPECT_EQ(roi.y, mapped.y);
	EXPECT_EQ(roi.w, mapped.w);
	EXPECT_EQ(roi.h, mapped.h);

	RoiRideAnchor identity{true, 5, 150.0, 120.0, 1.0, 0.0, 0.0, 1.0};
	RoiRect const doubled = MapRegionToFrame(snap, 5, {.bounds = roi}, identity).bounds;
	EXPECT_NE(roi.x, doubled.x);
	EXPECT_NE(roi.y, doubled.y);
}

// Continue over an existing Similarity trajectory must not reset the
// published transform to the new template's frame: the reseeded backend
// measures against the reseed frame's current pose, so the session composes
// that accumulated base back in and samples stay origin-relative.
TEST(motion_track_session, similarity_continue_composes_reseed_base) {
	ScriptedSimilarityBackend backend;
	FlatReader reader;
	RoiRect const roi{.x = 88, .y = 72, .w = 24, .h = 16};

	MotionTrackSession session(Domains(0, 39), roi, TrackDirection::Forward,
							   TrackModel::Similarity);
	session.SetBackendSeed(0, roi, 100.0, 80.0);

	auto lease = FreshLease();
	auto handle = lease->Acquire();
	// First pass: +2 deg per frame. The progress hook fires after frame 13's
	// step but before its sample is pushed, and the cancel is only observed
	// at the next loop top, so Ok 0..13 end up committed.
	backend.step_rotation = 2.0 * kDeg;
	int done = 0;
	auto stop = session.RunAnalyze(
		reader, backend, handle,
		{.user_cancelled = [&] { return done >= 13; },
		 .progress = [&](int d, int) { done = d; }});
	EXPECT_EQ(AnalyzeStopReason::UserCanceled, stop);

	auto before = session.Capture();
	auto const *s12 = FindSample(before->samples, 12);
	ASSERT_NE(nullptr, s12);
	EXPECT_NEAR(24.0 * kDeg, SampleRotation(*s12), 1e-9);
	std::vector<TrackSample> const old_samples = before->samples;

	// Continue at frame 16, which has no sample: the base must come from the
	// nearest Ok sample (frame 13), i.e. R(26 deg) -- not identity.
	session.SetBackendSeed(16, roi, 132.0, 80.0);
	backend.step_rotation = 0.5 * kDeg;
	handle = lease->Acquire();
	stop = session.RunAnalyze(reader, backend, handle, {});
	EXPECT_EQ(AnalyzeStopReason::Completed, stop);

	auto snap = session.Capture();
	// Manual seed at 16: linear part equals the reseed base, translation
	// anchored at the origin center (frame 0's center = 100, 80).
	auto const *seed16 = FindSample(snap->samples, 16);
	ASSERT_NE(nullptr, seed16);
	EXPECT_EQ(TrackStatus::Ok, seed16->status);
	EXPECT_NEAR(26.0 * kDeg, SampleRotation(*seed16), 1e-9);
	EXPECT_NEAR(1.0, std::hypot(seed16->transform.matrix[0], seed16->transform.matrix[3]),
				1e-9);
	EXPECT_NEAR(32.0, seed16->transform.matrix[2], 1e-9);
	EXPECT_NEAR(0.0, seed16->transform.matrix[5], 1e-9);

	// Frames the second run never reached keep their first-pass samples
	// byte-for-byte; 14..15 were never tracked (cancelled first pass).
	for (auto const& s : old_samples) {
		auto const *b = FindSample(snap->samples, s.frame);
		ASSERT_NE(nullptr, b) << "frame " << s.frame;
		EXPECT_TRUE(s.transform.matrix == b->transform.matrix)
			<< "frame " << s.frame;
		EXPECT_DOUBLE_EQ(s.center_x, b->center_x) << "frame " << s.frame;
	}
	EXPECT_EQ(nullptr, FindSample(snap->samples, 14));

	// Reseeded frames: published rotation is base (26 deg) composed with the
	// template-relative increment (0.5 deg/frame from frame 16) -- angles add
	// under rotation composition, instead of restarting from identity. The
	// scripted centers drift as 100 + 2 * frame with the origin at (100, 80).
	for (int f = 17; f <= 39; ++f) {
		auto const *s = FindSample(snap->samples, f);
		ASSERT_NE(nullptr, s) << "frame " << f;
		EXPECT_EQ(TrackStatus::Ok, s->status) << "frame " << f;
		EXPECT_NEAR(26.0 * kDeg + (f - 16) * 0.5 * kDeg,
					SampleRotation(*s), 1e-9)
			<< "frame " << f;
		EXPECT_NEAR(1.0, std::hypot(s->transform.matrix[0], s->transform.matrix[3]),
					1e-9)
			<< "frame " << f;
		EXPECT_NEAR(100.0 + 2.0 * f, s->center_x, 1e-9) << "frame " << f;
	}
}

// Translation Continue regression: the reseed base is identity (translation
// samples carry no rotation/scale), so every published sample -- the manual
// seed included -- keeps the identity linear part and the trajectory stays
// translation-only.
TEST(motion_track_session, continue_keeps_translation_linear_identity) {
	auto scene = MakeScene(kVx, 0.0);
	SyntheticFrameReader reader(scene);
	TranslationTrackerBackend backend;

	MotionTrackSession session(Domains(0, 39), kObject,
							   TrackDirection::Forward,
							   TrackModel::Translation);
	session.SetBackendSeed(0, kObject, CenterX(0), CenterY());

	auto lease = FreshLease();
	auto handle = lease->Acquire();
	EXPECT_EQ(AnalyzeStopReason::Completed,
			  session.RunAnalyze(reader, backend, handle, {}));

	session.SetBackendSeed(25, RoiRect{.x = 40 + static_cast<int>(kVx * 25), .y = 30, .w = 24, .h = 16},
						   CenterX(25), CenterY());
	handle = lease->Acquire();
	EXPECT_EQ(AnalyzeStopReason::Completed,
			  session.RunAnalyze(reader, backend, handle, {}));

	auto snap = session.Capture();
	ASSERT_EQ(snap->samples.size(), size_t(40));
	for (auto const& s : snap->samples) {
		ASSERT_EQ(TrackStatus::Ok, s.status) << "frame " << s.frame;
		EXPECT_DOUBLE_EQ(1.0, s.transform.matrix[0]) << "frame " << s.frame;
		EXPECT_DOUBLE_EQ(0.0, s.transform.matrix[1]) << "frame " << s.frame;
		EXPECT_DOUBLE_EQ(0.0, s.transform.matrix[3]) << "frame " << s.frame;
		EXPECT_DOUBLE_EQ(1.0, s.transform.matrix[4]) << "frame " << s.frame;
	}
	// Translation keeps anchoring at the shared origin across the reseed.
	auto const *last = FindSample(snap->samples, 39);
	ASSERT_NE(nullptr, last);
	EXPECT_NEAR(last->center_x - snap->origin_center_x,
				last->transform.matrix[2], 1e-9);
}

// With no Ok sample to measure a base from (samples invalidated), Continue
// degrades to the old behavior: identity linear parts and a fresh origin at
// the new seed.
namespace {
class ScriptedPlanarBackend final : public TrackerBackend {
	int seed_frame_ = 0;

	public:
	std::vector<TrackStepRequest> requests;
	[[nodiscard]] TrackModel Model() const override { return TrackModel::Homography; }
	[[nodiscard]] std::string_view Name() const noexcept override { return "scripted-planar"; }
	TrackStatus Reset(TrackerSeed const& seed) override {
		seed_frame_ = seed.seed_frame;
		requests.clear();
		return TrackStatus::Ok;
	}
	TrackStepResult Step(TrackStepRequest const& request) override {
		// Store the prior only; the borrowed image does not outlive Step.
		auto saved = request;
		saved.image = {};
		requests.push_back(saved);
		double const d = request.frame - seed_frame_;
		TrackStepResult result;
		result.frame = request.frame;
		result.status = TrackStatus::Ok;
		result.candidate_center_x = 100 + 2 * request.frame;
		result.candidate_center_y = 80;
		result.transform.matrix = {1, 0.01 * d, 0, 0.02 * d, 1, 0,
								   0.0001 * d, -0.0002 * d, 1};
		return result;
	}
};
} // namespace

TEST(motion_track_session, homography_continue_composes_complete_reseed_matrix) {
	ScriptedPlanarBackend backend;
	FlatReader reader;
	RoiRect const roi{.x = 88, .y = 72, .w = 24, .h = 16};
	MotionTrackSession session(Domains(0, 4), roi, TrackDirection::Forward,
							   TrackModel::Homography);
	session.SetBackendSeed(0, roi, 100, 80);
	auto lease = FreshLease();
	auto handle = lease->Acquire();
	ASSERT_EQ(AnalyzeStopReason::Completed, session.RunAnalyze(reader, backend, handle, {}));
	ASSERT_EQ(4u, backend.requests.size());
	EXPECT_DOUBLE_EQ(0, backend.requests[0].init_transform.matrix[6]);
	EXPECT_DOUBLE_EQ(0.0001, backend.requests[1].init_transform.matrix[6]);
	// Reseeding preserves K2; the next step reports K1 relative to the new
	// image, so its published shape must be K1*K2, not K1 or an affine cut.
	session.SetBackendSeed(2, {.x = 92, .y = 72, .w = 24, .h = 16}, 104, 80);
	handle = lease->Acquire();
	ASSERT_EQ(AnalyzeStopReason::Completed, session.RunAnalyze(reader, backend, handle, {}));
	ASSERT_EQ(2u, backend.requests.size());
	EXPECT_DOUBLE_EQ(0, backend.requests[0].init_transform.matrix[6]);
	EXPECT_DOUBLE_EQ(0.0001, backend.requests[1].init_transform.matrix[6]);
	auto const snapshot = session.Capture();
	EXPECT_EQ(0, snapshot->origin_seed_frame);
	auto const *seed = FindSample(snapshot->samples, 2);
	ASSERT_NE(nullptr, seed);
	EXPECT_NEAR(0.0002, seed->transform.matrix[6], 1e-12);
	auto const *result = FindSample(snapshot->samples, 3);
	ASSERT_NE(nullptr, result);
	EXPECT_NEAR(0.000292, result->transform.matrix[6], 1e-12);
	EXPECT_NEAR(-0.000598, result->transform.matrix[7], 1e-12);
	EXPECT_NEAR(1.002152, result->transform.matrix[0], 1e-12);
	EXPECT_NEAR(0.026412, result->transform.matrix[1], 1e-12);
	EXPECT_NEAR(0.06, result->transform.matrix[3], 1e-12);
	EXPECT_NEAR(1.0004, result->transform.matrix[4], 1e-12);
	EXPECT_DOUBLE_EQ(6, result->transform.matrix[2]);
	EXPECT_DOUBLE_EQ(106, result->center_x);
}

TEST(motion_track_session, homography_bidirectional_priors_are_independent) {
	ScriptedPlanarBackend backend;
	FlatReader reader;
	RoiRect const roi{.x = 92, .y = 72, .w = 24, .h = 16};
	MotionTrackSession session(Domains(0, 4), roi, TrackDirection::Bidirectional,
							   TrackModel::Homography);
	session.SetBackendSeed(2, roi, 104, 80);
	auto lease = FreshLease();
	auto handle = lease->Acquire();
	ASSERT_EQ(AnalyzeStopReason::Completed, session.RunAnalyze(reader, backend, handle, {}));
	ASSERT_EQ(4u, backend.requests.size());
	EXPECT_EQ(3, backend.requests[0].frame);
	EXPECT_EQ(1, backend.requests[2].frame);
	EXPECT_DOUBLE_EQ(0, backend.requests[0].init_transform.matrix[6]);
	EXPECT_DOUBLE_EQ(0, backend.requests[2].init_transform.matrix[6]);
	EXPECT_DOUBLE_EQ(0.0001, backend.requests[1].init_transform.matrix[6]);
	EXPECT_DOUBLE_EQ(-0.0001, backend.requests[3].init_transform.matrix[6]);
}

TEST(motion_track_session, rebuilt_seed_anchor_drops_previous_projective_shape) {
	ScriptedPlanarBackend backend;
	FlatReader reader;
	RoiRect const roi{.x = 88, .y = 72, .w = 24, .h = 16};
	MotionTrackSession previous(Domains(0, 4), roi, TrackDirection::Forward,
								TrackModel::Homography);
	previous.SetBackendSeed(0, roi, 100, 80);
	auto lease = FreshLease();
	auto handle = lease->Acquire();
	ASSERT_EQ(AnalyzeStopReason::Completed, previous.RunAnalyze(reader, backend, handle, {}));
	auto const previous_snapshot = previous.Capture();
	auto const previous_anchor = RideAnchorAtFrame(*previous_snapshot, 4);
	ASSERT_NE(0, previous_anchor.p);
	ASSERT_NE(0, previous_anchor.m01);

	// Changing direction rebuilds the session after the ROI has been moved
	// into the current frame's storage coordinates. The old shape must not
	// be installed as the new session's overlay anchor.
	RoiRect const current_roi{.x = 96, .y = 72, .w = 24, .h = 16};
	MotionTrackSession rebuilt(Domains(0, 4), current_roi, TrackDirection::Backward,
							   TrackModel::Homography);
	auto const anchor = rebuilt.SetBackendSeed(4, current_roi, 108, 80);
	EXPECT_TRUE(anchor.valid);
	EXPECT_EQ(4, anchor.frame);
	EXPECT_DOUBLE_EQ(108, anchor.center_x);
	EXPECT_DOUBLE_EQ(80, anchor.center_y);
	EXPECT_DOUBLE_EQ(1, anchor.m00);
	EXPECT_DOUBLE_EQ(1, anchor.m11);
	EXPECT_DOUBLE_EQ(0, anchor.m01);
	EXPECT_DOUBLE_EQ(0, anchor.m10);
	EXPECT_DOUBLE_EQ(0, anchor.p);
	EXPECT_DOUBLE_EQ(0, anchor.q);
	handle = lease->Acquire();
	ASSERT_EQ(AnalyzeStopReason::Completed, rebuilt.RunAnalyze(reader, backend, handle, {}));
	auto const snapshot = rebuilt.Capture();
	EXPECT_EQ(4, snapshot->origin_seed_frame);
	auto const mapped = MapRegionToFrame(*snapshot, 4, {.bounds = current_roi}, anchor).bounds;
	EXPECT_EQ(current_roi.x, mapped.x);
	EXPECT_EQ(current_roi.y, mapped.y);
	EXPECT_EQ(current_roi.w, mapped.w);
	EXPECT_EQ(current_roi.h, mapped.h);
	// The old session remains a distinct trajectory, with its old origin.
	EXPECT_EQ(0, previous_snapshot->origin_seed_frame);
	EXPECT_EQ(5u, previous_snapshot->samples.size());
}

TEST(motion_track_session, continued_seed_anchor_matches_published_projective_shape) {
	ScriptedPlanarBackend backend;
	FlatReader reader;
	RoiRect const roi{.x = 88, .y = 72, .w = 24, .h = 16};
	MotionTrackSession session(Domains(0, 4), roi, TrackDirection::Forward,
							   TrackModel::Homography);
	session.SetBackendSeed(0, roi, 100, 80);
	auto lease = FreshLease();
	auto handle = lease->Acquire();
	ASSERT_EQ(AnalyzeStopReason::Completed, session.RunAnalyze(reader, backend, handle, {}));

	RoiRect const reseeded_roi{.x = 92, .y = 72, .w = 24, .h = 16};
	auto const accepted = session.Capture();
	auto candidate = session.ContinueTracking();
	auto const anchor = candidate->SetBackendSeed(2, reseeded_roi, 104, 80);
	EXPECT_EQ(accepted, session.Capture());
	EXPECT_NEAR(0.02, anchor.m01, 1e-12);
	EXPECT_NEAR(0.04, anchor.m10, 1e-12);
	EXPECT_NEAR(0.0002, anchor.p, 1e-12);
	EXPECT_NEAR(-0.0004, anchor.q, 1e-12);
	handle = lease->Acquire();
	ASSERT_EQ(AnalyzeStopReason::Completed, candidate->RunAnalyze(reader, backend, handle, {}));
	EXPECT_EQ(accepted, session.Capture());
	auto const snapshot = candidate->Capture();
	auto const published = RideAnchorAtFrame(*snapshot, 2);
	EXPECT_EQ(0, snapshot->origin_seed_frame);
	EXPECT_DOUBLE_EQ(anchor.center_x, published.center_x);
	EXPECT_DOUBLE_EQ(anchor.center_y, published.center_y);
	EXPECT_DOUBLE_EQ(anchor.m00, published.m00);
	EXPECT_DOUBLE_EQ(anchor.m01, published.m01);
	EXPECT_DOUBLE_EQ(anchor.m10, published.m10);
	EXPECT_DOUBLE_EQ(anchor.m11, published.m11);
	EXPECT_DOUBLE_EQ(anchor.p, published.p);
	EXPECT_DOUBLE_EQ(anchor.q, published.q);
	auto const mapped = MapRegionToFrame(*snapshot, 2, {.bounds = reseeded_roi}, anchor).bounds;
	EXPECT_EQ(reseeded_roi.x, mapped.x);
	EXPECT_EQ(reseeded_roi.y, mapped.y);
	EXPECT_EQ(reseeded_roi.w, mapped.w);
	EXPECT_EQ(reseeded_roi.h, mapped.h);
}

TEST(motion_track_session, changed_model_or_direction_rejects_apply_until_controls_match_again) {
	ScriptedPlanarBackend backend;
	FlatReader reader;
	MotionTrackSession session(Domains(0, 4), kObject, TrackDirection::Forward,
							   TrackModel::Homography);
	session.SetBackendSeed(0, kObject, 100, 80);
	auto lease = FreshLease();
	auto handle = lease->Acquire();
	ASSERT_EQ(AnalyzeStopReason::Completed, session.RunAnalyze(reader, backend, handle, {}));
	auto const snapshot = session.Capture();
	ASSERT_EQ(5, snapshot->success_count);
	EXPECT_TRUE(MotionTrackSettingsMatch(*snapshot, TrackDirection::Forward, TrackModel::Homography));
	EXPECT_FALSE(MotionTrackSettingsMatch(*snapshot, TrackDirection::Forward, TrackModel::Translation));
	EXPECT_FALSE(MotionTrackSettingsMatch(*snapshot, TrackDirection::Backward, TrackModel::Homography));
	EXPECT_FALSE(MotionTrackSettingsMatch(*snapshot, TrackDirection::Bidirectional, TrackModel::Affine));
	// Switching controls back uses the original samples; it must not reset
	// the session or reinterpret the trajectory under a different model.
	EXPECT_TRUE(MotionTrackSettingsMatch(*snapshot, TrackDirection::Forward, TrackModel::Homography));
	EXPECT_EQ(snapshot, session.Capture());
	EXPECT_EQ(0, session.Capture()->origin_seed_frame);
	EXPECT_EQ(5u, session.Capture()->samples.size());
	EXPECT_NEAR(0.0004, FindSample(session.Capture()->samples, 4)->transform.matrix[6], 1e-12);
}

TEST(motion_track_session, continue_after_invalidate_uses_identity_base) {
	ScriptedSimilarityBackend backend;
	FlatReader reader;
	RoiRect const roi{.x = 88, .y = 72, .w = 24, .h = 16};

	MotionTrackSession session(Domains(0, 39), roi, TrackDirection::Forward,
							   TrackModel::Similarity);
	session.SetBackendSeed(0, roi, 100.0, 80.0);
	backend.step_rotation = 2.0 * kDeg;

	auto lease = FreshLease();
	auto handle = lease->Acquire();
	EXPECT_EQ(AnalyzeStopReason::Completed,
			  session.RunAnalyze(reader, backend, handle, {}));

	// Reseeding here would capture a non-identity base (frame 20 sits at
	// R(40 deg)); Invalidate must throw it away together with the samples.
	session.SetBackendSeed(20, roi, 140.0, 80.0);
	session.Invalidate(AnalyzeStopReason::Error, "test invalidation");

	handle = lease->Acquire();
	EXPECT_EQ(AnalyzeStopReason::Completed,
			  session.RunAnalyze(reader, backend, handle, {}));

	auto snap = session.Capture();
	EXPECT_EQ(20, snap->origin_seed_frame);
	auto const *seed = FindSample(snap->samples, 20);
	ASSERT_NE(nullptr, seed);
	EXPECT_EQ(TrackStatus::Ok, seed->status);
	EXPECT_DOUBLE_EQ(1.0, seed->transform.matrix[0]);
	EXPECT_DOUBLE_EQ(0.0, seed->transform.matrix[1]);
	EXPECT_DOUBLE_EQ(0.0, seed->transform.matrix[3]);
	EXPECT_DOUBLE_EQ(1.0, seed->transform.matrix[4]);
	EXPECT_DOUBLE_EQ(0.0, seed->transform.matrix[2]);
	for (int f = 21; f <= 39; ++f) {
		auto const *s = FindSample(snap->samples, f);
		ASSERT_NE(nullptr, s) << "frame " << f;
		EXPECT_NEAR((f - 20) * 2.0 * kDeg, SampleRotation(*s), 1e-9)
			<< "frame " << f;
	}
}
