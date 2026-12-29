#include <main.h>

#include "../../src/motion_track/session.h"
#include "../../src/plane_edit/registration.h"
#include "../../src/motion_track/types.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <utility>
#include <vector>

namespace {
using namespace aegisub::motion_track;
using aegisub::plane_edit::PlanarTrackerBackend;
using aegisub::plane_edit::PlanarTrackerConfig;

RoiRect const kObj{60, 40, 44, 32};
constexpr double kPi = 3.14159265358979323846;

std::uint8_t Clamp8(double v) {
	return static_cast<std::uint8_t>(std::clamp(v, 0.0, 255.0));
}

// Anisotropic object texture: gradients in several directions make both
// rotation and scale observable.
double ObjectTex(double u, double v) {
	double const s = 0.5 * std::sin(u * 0.31 + 1.7) * std::cos(v * 0.23 + 0.4)
	              + 0.3 * std::sin((u + v) * 0.17 + 0.9)
	              + 0.45 * std::sin(u * 0.83 + 2.2) * std::cos(v * 0.71 + 1.1);
	return 128.0 + 46.0 * s;
}

double BackgroundTex(int x, int y) {
	return 96.0 + 10.0 * std::sin(x * 0.05) + 8.0 * std::cos(y * 0.06);
}

struct SimilarityMotion {
	double cx = 0.0, cy = 0.0;
	double rot = 0.0; // radians
	double scale = 1.0;
};

// Deterministic scene whose object translates, rotates and scales smoothly.
class SimilarityScene {
public:
	SimilarityScene(double vx, double vy, double w_rot, double w_scale,
	                double texture_margin = 0.0, double texture_frequency = 1.0)
	: vx_(vx), vy_(vy), w_rot_(w_rot), w_scale_(w_scale), texture_margin_(texture_margin), texture_frequency_(texture_frequency) {}

	int Width() const { return 160; }
	int Height() const { return 120; }
	int Frames() const { return 30; }

	SimilarityMotion MotionAt(int frame) const {
		SimilarityMotion m;
		m.cx = kObj.x + (kObj.w - 1) / 2.0 + vx_ * frame;
		m.cy = kObj.y + (kObj.h - 1) / 2.0 + vy_ * frame;
		m.rot = w_rot_ * frame;
		m.scale = 1.0 + w_scale_ * frame;
		return m;
	}

	std::uint8_t Pixel(int x, int y, int frame) const {
		auto const m = MotionAt(frame);
		double const dx = x - m.cx;
		double const dy = y - m.cy;
		double const c = std::cos(-m.rot), s = std::sin(-m.rot);
		double const u = (c * dx - s * dy) / m.scale;
		double const v = (s * dx + c * dy) / m.scale;
		double const hw = (kObj.w - 1) / 2.0;
		double const hh = (kObj.h - 1) / 2.0;
		if (std::abs(u) <= hw + texture_margin_ && std::abs(v) <= hh + texture_margin_)
			return Clamp8(ObjectTex(u * texture_frequency_, v * texture_frequency_));
		return Clamp8(BackgroundTex(x, y));
	}

private:
	double vx_, vy_, w_rot_, w_scale_, texture_margin_, texture_frequency_;
};

class SimilarityFrameReader final : public MotionFrameReader {
public:
	explicit SimilarityFrameReader(SimilarityScene const& scene)
	: scene_(scene) {}

	FrameReadResult FetchGray(int frame, RoiRect roi, GrayPatch& out) override {
		if (frame < 0 || frame >= scene_.Frames())
			return FrameReadResult{FrameReadStatus::FrameUnavailable,
			                       "frame out of range"};
		int const w = std::max(roi.w, 0);
		int const h = std::max(roi.h, 0);
		out.frame = frame;
		out.origin_x = roi.x;
		out.origin_y = roi.y;
		out.width = w;
		out.height = h;
		out.stride = w;
		out.gray.assign(size_t(w) * size_t(h), 128);
		for (int y = 0; y < h; ++y)
			for (int x = 0; x < w; ++x) {
				int const sx = roi.x + x;
				int const sy = roi.y + y;
				if (sx >= 0 && sy >= 0 && sx < scene_.Width()
				    && sy < scene_.Height())
					out.gray[size_t(y) * w + size_t(x)] =
					    scene_.Pixel(sx, sy, frame);
			}
		return FrameReadResult{FrameReadStatus::Ok, {}};
	}

private:
	SimilarityScene const& scene_;
};

TrackerSeed MakeSeed(GrayPatch const& patch) {
	TrackerSeed seed;
	seed.model = TrackModel::Similarity;
	seed.roi = RoiRect{patch.origin_x, patch.origin_y, patch.width,
	                   patch.height};
	seed.template_gray = patch.View();
	seed.seed_frame = patch.frame;
	return seed;
}

GrayPatch SeedPatch(SimilarityScene const& scene) {
	SimilarityFrameReader reader(scene);
	GrayPatch patch;
	EXPECT_EQ(FrameReadStatus::Ok, reader.FetchGray(0, kObj, patch).status);
	return patch;
}

TrackStepResult StepSim(PlanarTrackerBackend& backend,
                        SimilarityScene const& scene, int frame,
                        SimilarityMotion const& expected, double init_rot,
                        double init_scale, int radius) {
	auto const ex = int(std::floor(
	    expected.cx - (kObj.w - 1) / 2.0 + 0.5));
	auto const ey = int(std::floor(
	    expected.cy - (kObj.h - 1) / 2.0 + 0.5));
	RoiRect crop{ex - radius, ey - radius, kObj.w + 2 * radius,
	             kObj.h + 2 * radius};
	SimilarityFrameReader reader(scene);
	GrayPatch patch;
	if (reader.FetchGray(frame, crop, patch).status != FrameReadStatus::Ok)
		return TrackStepResult{};

	TrackStepRequest request;
	request.frame = frame;
	request.image = patch.View();
	request.image_origin_x = crop.x;
	request.image_origin_y = crop.y;
	request.search_center_x = expected.cx;
	request.search_center_y = expected.cy;
	double const a = init_scale * std::cos(init_rot);
	double const b = init_scale * std::sin(init_rot);
	request.init_transform.matrix = {a, -b, 0, b, a, 0, 0, 0, 1};
	return backend.Step(request);
}

double EstimatedRotation(TrackStepResult const& r) {
	return std::atan2(r.transform.matrix[3], r.transform.matrix[0]);
}

double EstimatedScale(TrackStepResult const& r) {
	return std::hypot(r.transform.matrix[0], r.transform.matrix[3]);
}

// Runs the backend over frames [1..last] chaining the previous estimate as
// the init pose (exactly what the session does); caller must have Reset the
// backend with the scene's frame-0 seed.
std::vector<TrackStepResult> TrackOverScene(PlanarTrackerBackend& backend,
                                            SimilarityScene const& scene,
                                            int last, int radius = 16) {
	std::vector<TrackStepResult> results;
	double rot = 0.0;
	double scale = 1.0;
	for (int frame = 1; frame <= last; ++frame) {
		auto const expected = scene.MotionAt(frame);
		auto result = StepSim(backend, scene, frame, expected, rot, scale,
		                      radius);
		EXPECT_EQ(TrackStatus::Ok, result.status) << "frame " << frame << " failure=" << int(result.failure) << " conf=" << result.confidence << " res=" << result.residual;
		if (result.status != TrackStatus::Ok) break;
		rot = EstimatedRotation(result);
		scale = EstimatedScale(result);
		results.push_back(result);
	}
	return results;
}
}

TEST(motion_track_similarity, model_name_and_reset_validation) {
	PlanarTrackerBackend backend(TrackModel::Similarity);
	EXPECT_EQ(TrackModel::Similarity, backend.Model());
	EXPECT_EQ("ecc-similarity", backend.Name());
	SimilarityScene scene(1.0, 0.0, 0.0, 0.0);
	auto const motion = scene.MotionAt(1);
	EXPECT_EQ(TrackStatus::InvalidInput, StepSim(backend, scene, 1, motion, 0.0, 1.0, 16).status);

	TrackerSeed bad_model;
	bad_model.model = TrackModel::Translation;
	EXPECT_EQ(TrackStatus::Unsupported, backend.Reset(bad_model));

	TrackerSeed bad_view;
	bad_view.model = TrackModel::Similarity;
	EXPECT_EQ(TrackStatus::InvalidInput, backend.Reset(bad_view));

	auto seed = SeedPatch(scene);
	ASSERT_EQ(TrackStatus::Ok, backend.Reset(MakeSeed(seed)));
	std::ranges::fill(seed.gray, 0);

	auto const result = StepSim(backend, scene, 1, motion, 0.0, 1.0, 16);
	EXPECT_EQ(TrackStatus::Ok, result.status);
	EXPECT_GT(result.confidence, 0.9);
	EXPECT_NEAR(0.0, EstimatedRotation(result), 1e-3);
	EXPECT_NEAR(1.0, EstimatedScale(result), 0.01);
	EXPECT_NEAR(motion.cx, result.candidate_center_x, 0.3);
	EXPECT_NEAR(motion.cy, result.candidate_center_y, 0.3);
}

TEST(motion_track_similarity, recovers_large_motion_from_previous_center) {
	SimilarityScene scene(-12, 8, 0.025, 0.02, 4.0);
	PlanarTrackerBackend backend(TrackModel::Similarity);
	ASSERT_EQ(TrackStatus::Ok, backend.Reset(MakeSeed(SeedPatch(scene))));
	auto const result = StepSim(backend, scene, 1, scene.MotionAt(0), 0, 1, 20);
	ASSERT_EQ(TrackStatus::Ok, result.status);
	auto const truth = scene.MotionAt(1);
	EXPECT_NEAR(truth.cx, result.candidate_center_x, 0.15);
	EXPECT_NEAR(truth.cy, result.candidate_center_y, 0.15);
	EXPECT_NEAR(truth.rot, EstimatedRotation(result), 0.005);
	EXPECT_NEAR(truth.scale, EstimatedScale(result), 0.005);
}

TEST(motion_track_similarity, recovers_cumulative_rotation) {
	// 0.5 deg/frame for 25 frames = 12.5 degrees total.
	SimilarityScene scene(1.5, 0.8, 0.5 * kPi / 180.0, 0.0);
	PlanarTrackerBackend backend(TrackModel::Similarity);
	ASSERT_EQ(TrackStatus::Ok, backend.Reset(MakeSeed(SeedPatch(scene))));
	auto const results = TrackOverScene(backend, scene, 25);
	ASSERT_EQ(25u, results.size());
	for (int frame = 1; frame <= 25; ++frame) {
		auto const motion = scene.MotionAt(frame);
		auto const& r = results[size_t(frame - 1)];
		EXPECT_NEAR(motion.rot, EstimatedRotation(r), 0.02)
		    << "frame " << frame;
		EXPECT_NEAR(1.0, EstimatedScale(r), 0.02) << "frame " << frame;
		EXPECT_NEAR(motion.cx, r.candidate_center_x, 0.6)
		    << "frame " << frame;
		EXPECT_NEAR(motion.cy, r.candidate_center_y, 0.6)
		    << "frame " << frame;
	}
}

TEST(motion_track_similarity, defocus_does_not_turn_zoom_into_rotation_or_shrinkage) {
	// Each bar is a pair of Gaussian-blurred steps. The distance between
	// bar centers is independent of the changing edge spread.
	auto image = [](double zoom, double sigma) {
		std::vector<std::uint8_t> pixels(128 * 128);
		for (int y = 0; y < 128; ++y) {
			for (int x = 0; x < 128; ++x) {
				auto bar = [=](double p, double center, double half) {
					double const d = p - 63.5 - center * zoom;
					return .5 * (std::erf((d + half * zoom) / (sigma * std::numbers::sqrt2)) -
					             std::erf((d - half * zoom) / (sigma * std::numbers::sqrt2)));
				};
				double const strokes = bar(x, -18, 2) * bar(y, -3, 19) + bar(x, 2, 2) * bar(y, 5, 16)
					+ bar(x, 17, 3) * bar(y, -7, 9) + bar(x, -8, 6) * bar(y, -16, 2);
				pixels[128 * y + x] = Clamp8(30 + 190 * strokes);
			}
		}
		return pixels;
	};
	auto seed = image(1, .65);
	PlanarTrackerBackend backend(TrackModel::Similarity);
	ASSERT_EQ(TrackStatus::Ok, backend.Reset({.model = TrackModel::Similarity, .roi = {32, 32, 64, 64},
		.template_gray = {.data = seed.data() + 32 * 128 + 32, .stride = 128, .width = 64, .height = 64}}));
	TrackTransform prior;
	for (int step = 1; step <= 25; ++step) {
		SCOPED_TRACE(step);
		double const zoom = 1 + step * .01;
		auto pixels = image(zoom, std::hypot(.65 * zoom, .12 * step));
		auto result = backend.Step({.frame = step, .image = {.data = pixels.data(), .stride = 128, .width = 128, .height = 128},
			.search_center_x = 63.5, .search_center_y = 63.5, .init_transform = prior});
		ASSERT_EQ(TrackStatus::Ok, result.status);
		EXPECT_NEAR(zoom, EstimatedScale(result), .012);
		EXPECT_NEAR(0, EstimatedRotation(result), .01);
		EXPECT_NEAR(63.5, result.candidate_center_x, .25);
		EXPECT_NEAR(63.5, result.candidate_center_y, .25);
		prior = result.transform;
	}
}

TEST(motion_track_similarity, recovers_cumulative_scale) {
	// +0.5%/frame for 25 frames = 1.125 total.
	SimilarityScene scene(1.0, -0.6, 0.0, 0.005);
	PlanarTrackerBackend backend(TrackModel::Similarity);
	ASSERT_EQ(TrackStatus::Ok, backend.Reset(MakeSeed(SeedPatch(scene))));
	auto const results = TrackOverScene(backend, scene, 25);
	ASSERT_EQ(25u, results.size());
	for (int frame = 1; frame <= 25; ++frame) {
		auto const motion = scene.MotionAt(frame);
		auto const& r = results[size_t(frame - 1)];
		EXPECT_NEAR(motion.scale, EstimatedScale(r), 0.02)
		    << "frame " << frame;
		EXPECT_NEAR(0.0, EstimatedRotation(r), 0.02) << "frame " << frame;
		EXPECT_NEAR(motion.cx, r.candidate_center_x, 0.6)
		    << "frame " << frame;
	}
}

TEST(motion_track_similarity, recovers_combined_rotation_scale_translation) {
	SimilarityScene scene(1.2, 0.9, 0.3 * kPi / 180.0, 0.004);
	PlanarTrackerBackend backend(TrackModel::Similarity);
	ASSERT_EQ(TrackStatus::Ok, backend.Reset(MakeSeed(SeedPatch(scene))));
	auto const results = TrackOverScene(backend, scene, 25);
	ASSERT_EQ(25u, results.size());
	for (int frame = 1; frame <= 25; ++frame) {
		auto const motion = scene.MotionAt(frame);
		auto const& r = results[size_t(frame - 1)];
		EXPECT_NEAR(motion.rot, EstimatedRotation(r), 0.02)
		    << "frame " << frame;
		EXPECT_NEAR(motion.scale, EstimatedScale(r), 0.02)
		    << "frame " << frame;
		EXPECT_NEAR(motion.cx, r.candidate_center_x, 0.6)
		    << "frame " << frame;
		EXPECT_NEAR(motion.cy, r.candidate_center_y, 0.6)
		    << "frame " << frame;
	}
}

TEST(motion_track_similarity, converges_from_identity_on_moderate_pose) {
	// One step from the identity init with a substantial pose difference:
	// the Gauss-Newton basin must cover it without a prior. ~8 degrees,
	// scale 1.08, small translation by frame 27.
	SimilarityScene big(1.0, 0.5, 8.0 * kPi / 180.0 / 27.0, 0.08 / 27.0);
	PlanarTrackerBackend backend(TrackModel::Similarity);
	ASSERT_EQ(TrackStatus::Ok, backend.Reset(MakeSeed(SeedPatch(big))));
	auto const motion = big.MotionAt(27);
	auto const result = StepSim(backend, big, 27, motion, 0.0, 1.0, 20);
	EXPECT_EQ(TrackStatus::Ok, result.status);
	EXPECT_NEAR(motion.rot, EstimatedRotation(result), 0.03);
	EXPECT_NEAR(motion.scale, EstimatedScale(result), 0.03);
	EXPECT_NEAR(motion.cx, result.candidate_center_x, 0.8);
	EXPECT_NEAR(motion.cy, result.candidate_center_y, 0.8);
}

TEST(motion_track_similarity, subpixel_pose_stays_stable_through_scale_and_direction_changes) {
	// Keep the ROI inside the texture. Measure rendered-point motion against
	// analytic truth, including immediate reversals, with the previous estimate
	// (not the true center) initializing the next frame.
	for (double scale_step : {-0.008, 0.008}) {
		SCOPED_TRACE(scale_step);
		SimilarityScene scene(0.23, -0.17, 0.003, scale_step, 4.0, 2.0);
		PlanarTrackerBackend backend(TrackModel::Similarity);
		ASSERT_EQ(TrackStatus::Ok, backend.Reset(MakeSeed(SeedPatch(scene))));
		auto prior = scene.MotionAt(0);
		double previous_error_x[5] = {}, previous_error_y[5] = {};
		double max_error = 0.0, max_step_error = 0.0;
		for (int step = 1; step <= 50; ++step) {
			int const frame = step <= 25 ? step : 50 - step;
			auto const truth = scene.MotionAt(frame);
			auto const result = StepSim(backend, scene, frame, prior,
										prior.rot, prior.scale, 16);
			ASSERT_EQ(TrackStatus::Ok, result.status) << "step " << step;
			for (int point = 0; point < 5; ++point) {
				double const x = point == 0 ? 0.0 : (point & 1 ? -1.0 : 1.0) * (kObj.w - 1) / 2.0;
				double const y = point == 0 ? 0.0 : (point & 2 ? -1.0 : 1.0) * (kObj.h - 1) / 2.0;
				auto const& m = result.transform.matrix;
				double const error_x = result.candidate_center_x + m[0] * x + m[1] * y -
									   (truth.cx + truth.scale * (std::cos(truth.rot) * x - std::sin(truth.rot) * y));
				double const error_y = result.candidate_center_y + m[3] * x + m[4] * y -
									   (truth.cy + truth.scale * (std::sin(truth.rot) * x + std::cos(truth.rot) * y));
				max_error = std::max(max_error, std::hypot(error_x, error_y));
				max_step_error = std::max(max_step_error,
										  std::hypot(error_x - previous_error_x[point], error_y - previous_error_y[point]));
				previous_error_x[point] = error_x;
				previous_error_y[point] = error_y;
			}
			prior = {.cx = result.candidate_center_x, .cy = result.candidate_center_y, .rot = EstimatedRotation(result), .scale = EstimatedScale(result)};
		}
		EXPECT_LT(max_error, 0.15);
		EXPECT_LT(max_step_error, 0.12);
		RecordProperty(scale_step < 0 ? "shrink_max_error" : "grow_max_error", std::to_string(max_error));
		RecordProperty(scale_step < 0 ? "shrink_max_step_error" : "grow_max_step_error", std::to_string(max_step_error));
	}
}

TEST(motion_track_similarity, session_keeps_enlarged_rotated_template_inside_search_crop) {
	SimilarityScene scene(0.0, 0.0, 0.004, 0.04, 4.0);
	SimilarityFrameReader reader(scene);
	PlanarTrackerBackend backend(TrackModel::Similarity);
	SessionDomains domains;
	domains.decode_interval = {.first = 0, .last = 29};
	domains.direction_domain = {.first = 0, .last = 29};
	domains.video_frame_count = scene.Frames();
	domains.storage_width = scene.Width();
	domains.storage_height = scene.Height();
	domains.search_radius_override = 4;
	auto lease = VideoProviderLeaseState::Create();
	auto handle = lease->Acquire();
	MotionTrackSession session(domains, kObj, TrackDirection::Forward, TrackModel::Similarity);
	auto const seed = scene.MotionAt(0);
	session.SetBackendSeed(0, kObj, seed.cx, seed.cy);
	ASSERT_EQ(AnalyzeStopReason::Completed, session.RunAnalyze(reader, backend, handle, {}));
	auto const snapshot = session.Capture();
	for (int frame = 1; frame <= 29; ++frame) {
		auto const *sample = FindSample(snapshot->samples, frame);
		ASSERT_NE(nullptr, sample) << "frame " << frame;
		ASSERT_EQ(TrackStatus::Ok, sample->status) << "frame " << frame;
		auto const truth = scene.MotionAt(frame);
		EXPECT_NEAR(truth.scale, std::hypot(sample->transform.matrix[0], sample->transform.matrix[3]), 0.01);
		EXPECT_NEAR(truth.rot, std::atan2(sample->transform.matrix[3], sample->transform.matrix[0]), 0.01);
		EXPECT_NEAR(truth.cx, sample->center_x, 0.15);
		EXPECT_NEAR(truth.cy, sample->center_y, 0.15);
	}
}

TEST(motion_track_similarity, partial_occlusion_keeps_pose_but_full_occlusion_is_rejected) {
	for (double motion : {0.0, 1.0}) {
		SCOPED_TRACE(motion);
		SimilarityScene scene(0.3 * motion, -0.2 * motion, 0.003 * motion, 0.005 * motion, 4.0);
		PlanarTrackerBackend backend(TrackModel::Similarity);
		ASSERT_EQ(TrackStatus::Ok, backend.Reset(MakeSeed(SeedPatch(scene))));
		SimilarityFrameReader reader(scene);
		GrayPatch image;
		RoiRect const crop{.x = kObj.x - 16, .y = kObj.y - 16, .w = kObj.w + 32, .h = kObj.h + 32};
		ASSERT_EQ(FrameReadStatus::Ok, reader.FetchGray(1, crop, image).status);
		for (int y = 16; y < 16 + kObj.h; ++y)
			for (int x = 16 + 3 * kObj.w / 4; x < 16 + kObj.w; ++x)
				image.gray[static_cast<size_t>(y) * image.stride + x] = 240;
		TrackStepRequest request;
		request.frame = 1;
		request.image = image.View();
		request.image_origin_x = crop.x;
		request.image_origin_y = crop.y;
		request.search_center_x = scene.MotionAt(0).cx;
		request.search_center_y = scene.MotionAt(0).cy;
		auto const partial = backend.Step(request);
		ASSERT_EQ(TrackStatus::Ok, partial.status);
		auto const truth = scene.MotionAt(1);
		EXPECT_NEAR(truth.cx, partial.candidate_center_x, 0.15);
		EXPECT_NEAR(truth.cy, partial.candidate_center_y, 0.15);
		EXPECT_NEAR(truth.rot, EstimatedRotation(partial), 0.005);
		EXPECT_NEAR(truth.scale, EstimatedScale(partial), 0.005);
		std::ranges::fill(image.gray, 128);
		auto const full = backend.Step(request);
		EXPECT_EQ(TrackStatus::Failed, full.status);
		EXPECT_EQ(TrackFailureReason::NccLow, full.failure);
	}
}

TEST(motion_track_similarity, sparse_edges_preserve_motion_or_fail_when_unobservable) {
	// Most pixels still match before alignment. The few changed edges carry
	// the motion; a zero median residual must not classify them as occlusion.
	constexpr int radius = 16;
	int const width = kObj.w + 2 * radius;
	int const height = kObj.h + 2 * radius;
	std::vector<std::uint8_t> pixels(static_cast<size_t>(kObj.w) * kObj.h, 30);
	for (int y = 10; y < 22; ++y)
		for (int x = 12; x < 28; ++x)
			pixels[static_cast<size_t>(y) * kObj.w + x] = 200;
	TrackerSeed seed;
	seed.model = TrackModel::Similarity;
	seed.roi = kObj;
	seed.template_gray = {.data = pixels.data(), .stride = kObj.w, .width = kObj.w, .height = kObj.h};
	seed.seed_frame = 0;
	for (bool horizontal : {false, true}) {
		SCOPED_TRACE(horizontal);
		for (int shift : {-5, -3, -1, 0, 1, 3, 5}) {
			SCOPED_TRACE(shift);
			int const dx = horizontal ? shift : 0;
			int const dy = horizontal ? 0 : shift;
			std::vector<std::uint8_t> image(static_cast<size_t>(width) * height, 30);
			for (int y = 10; y < 22; ++y)
				for (int x = 12; x < 28; ++x)
					image[static_cast<size_t>(y + radius + dy) * width + x + radius + dx] = 200;
			PlanarTrackerBackend backend(TrackModel::Similarity);
			ASSERT_EQ(TrackStatus::Ok, backend.Reset(seed));
			TrackStepRequest request;
			request.frame = 1;
			request.image = {.data = image.data(), .stride = width, .width = width, .height = height};
			request.image_origin_x = kObj.x - radius;
			request.image_origin_y = kObj.y - radius;
			request.search_center_x = kObj.x + (kObj.w - 1) / 2.0;
			request.search_center_y = kObj.y + (kObj.h - 1) / 2.0;
			auto const result = backend.Step(request);
			ASSERT_EQ(TrackStatus::Ok, result.status);
			EXPECT_NEAR(request.search_center_x + dx, result.candidate_center_x, 0.05);
			EXPECT_NEAR(request.search_center_y + dy, result.candidate_center_y, 0.05);
			EXPECT_NEAR(0.0, EstimatedRotation(result), 0.005);
			EXPECT_NEAR(1.0, EstimatedScale(result), 0.005);
			if (horizontal) {
				// A new foreground stripe leaves the object visible but can
				// remove all horizontal motion gradients from the robust fit.
				for (int y = 0; y < kObj.h; ++y)
					for (int x = 33; x < kObj.w; ++x)
						image[static_cast<size_t>(y + radius) * width + x + radius] = 240;
				auto const occluded = backend.Step(request);
				if (shift == 0) {
					ASSERT_EQ(TrackStatus::Ok, occluded.status);
					EXPECT_NEAR(request.search_center_x, occluded.candidate_center_x, 0.05);
					EXPECT_NEAR(request.search_center_y, occluded.candidate_center_y, 0.05);
					EXPECT_NEAR(0.0, EstimatedRotation(occluded), 0.005);
					EXPECT_NEAR(1.0, EstimatedScale(occluded), 0.005);
				}
				else {
					EXPECT_EQ(TrackStatus::Failed, occluded.status);
					EXPECT_EQ(TrackFailureReason::NccLow, occluded.failure);
				}
			}
		}
	}
}

TEST(motion_track_similarity, sparse_stationary_target_ignores_adjacent_distractors) {
	constexpr int pad = 24;
	int const width = kObj.w + (2 * pad);
	int const height = kObj.h + (2 * pad);
	std::vector<std::uint8_t> image(static_cast<size_t>(width) * height, 30);
	auto paint = [&](int x, int y, int w, int h, std::uint8_t value) {
		for (int row = y; row < y + h; ++row) {
			std::fill_n(image.data() + ((row + pad) * width) + x + pad, w, value);
		}
	};
	paint(12, 10, 16, 12, 200);
	PlanarTrackerBackend backend(TrackModel::Similarity);
	ASSERT_EQ(TrackStatus::Ok, backend.Reset({.model = TrackModel::Similarity, .roi = kObj,
		.template_gray = {.data = image.data() + (pad * width) + pad, .stride = width, .width = kObj.w, .height = kObj.h}}));
	TrackStepRequest const request{.image = {.data = image.data(), .stride = width, .width = width, .height = height},
		.search_center_x = pad + ((kObj.w - 1) * 0.5), .search_center_y = pad + ((kObj.h - 1) * 0.5)};
	struct Distractor {
		int y, width, height;
		std::uint8_t value;
	};
	for (auto const d : {Distractor{.y = 10, .width = 16, .height = 12, .value = 200},
						 Distractor{.y = 10, .width = 16, .height = 12, .value = 240},
						 Distractor{.y = 0, .width = 15, .height = kObj.h, .value = 240}}) {
		SCOPED_TRACE(d.height);
		SCOPED_TRACE(d.value);
		paint(29, 0, 16, kObj.h, 30);
		paint(29, d.y, d.width, d.height, d.value);
		auto const result = backend.Step(request);
		EXPECT_EQ(TrackStatus::Ok, result.status);
		EXPECT_NEAR(request.search_center_x, result.candidate_center_x, 0.05);
		EXPECT_NEAR(request.search_center_y, result.candidate_center_y, 0.05);
	}
}

namespace {
void RenderSoftRectangle(std::vector<std::uint8_t>& image, int width, int height, SimilarityMotion pose) {
	auto const [cx, cy, angle, scale] = pose;
	auto edge = [](double d) { return 0.5 * std::erfc(d / (1.2 * std::numbers::sqrt2)); };
	for (int y = 0; y < height; ++y) {
		for (int x = 0; x < width; ++x) {
			double const u = (((x - cx) * std::cos(angle)) + ((y - cy) * std::sin(angle))) / scale;
			double const v = (((y - cy) * std::cos(angle)) - ((x - cx) * std::sin(angle))) / scale;
			image[(static_cast<size_t>(y) * width) + x] = static_cast<std::uint8_t>(std::round(30 + (170 * edge(std::abs(u) - 8) * edge(std::abs(v) - 6))));
		}
	}
}

void ExpectSoftEdgePose(TrackStepResult const& result, SimilarityMotion expected) {
	EXPECT_NEAR(expected.cx, result.candidate_center_x, 0.15);
	EXPECT_NEAR(expected.cy, result.candidate_center_y, 0.15);
	EXPECT_NEAR(expected.rot, EstimatedRotation(result), 0.015);
	EXPECT_NEAR(expected.scale, EstimatedScale(result), 0.02);
}

void CheckSoftEdges(SimilarityMotion prior) {
	constexpr int pad = 24;
	int const width = kObj.w + (2 * pad);
	int const height = kObj.h + (2 * pad);
	std::vector<std::uint8_t> image(static_cast<size_t>(width) * height);
	double const cx = pad + ((kObj.w - 1) * 0.5);
	double const cy = pad + ((kObj.h - 1) * 0.5);
	RenderSoftRectangle(image, width, height, {.cx = cx, .cy = cy});
	PlanarTrackerBackend backend(TrackModel::Similarity);
	ASSERT_EQ(TrackStatus::Ok, backend.Reset({.model = TrackModel::Similarity, .roi = kObj,
		.template_gray = {.data = image.data() + (pad * width) + pad, .stride = width, .width = kObj.w, .height = kObj.h}}));
	TrackStepRequest request{.image = {.data = image.data(), .stride = width, .width = width, .height = height},
		.search_center_x = cx, .search_center_y = cy};
	double const a = prior.scale * std::cos(prior.rot);
	double const b = prior.scale * std::sin(prior.rot);
	request.init_transform.matrix = {a, -b, 0, b, a, 0, 0, 0, 1};
	for (int frame = 1; frame <= 20; ++frame) {
		SCOPED_TRACE(frame);
		SimilarityMotion const truth{.cx = cx + (0.6 * frame), .cy = cy - (0.4 * frame),
			.rot = prior.rot + (0.01 * frame), .scale = prior.scale + (0.008 * frame)};
		RenderSoftRectangle(image, width, height, truth);
		auto const result = backend.Step(request);
		ASSERT_EQ(TrackStatus::Ok, result.status);
		ExpectSoftEdgePose(result, truth);
		request.search_center_x = result.candidate_center_x;
		request.search_center_y = result.candidate_center_y;
		request.init_transform = result.transform;
	}
}
} // namespace

TEST(motion_track_similarity, sparse_soft_edges_follow_subpixel_motion_with_a_shape_prior) {
	CheckSoftEdges({});
	CheckSoftEdges({.rot = 0.35, .scale = 1.3});
}

TEST(motion_track_similarity, flat_template_fails_with_ncc_low) {
	PlanarTrackerBackend backend(TrackModel::Similarity);
	std::vector<std::uint8_t> flat(size_t(kObj.w) * kObj.h, 90);
	TrackerSeed seed;
	seed.model = TrackModel::Similarity;
	seed.roi = kObj;
	seed.template_gray = GrayView{flat.data(), kObj.w, kObj.w, kObj.h};
	seed.seed_frame = 0;
	ASSERT_EQ(TrackStatus::Ok, backend.Reset(seed));

	SimilarityScene scene(1.0, 0.0, 0.0, 0.0);
	auto const motion = scene.MotionAt(1);
	auto const result = StepSim(backend, scene, 1, motion, 0.0, 1.0, 16);
	EXPECT_EQ(TrackStatus::Failed, result.status);
	EXPECT_EQ(TrackFailureReason::NccLow, result.failure);
}

TEST(motion_track_similarity, checks_measured_zoom_and_search_correction_in_their_own_coordinates) {
	// The corners move 2.72 px from zoom alone. A correct zoom hint leaves
	// only the translation to solve, so both changes fit a 3 px limit.
	SimilarityScene scene(2, 0, 0, .1, 8);
	PlanarTrackerConfig config;
	config.max_corner_step = 3;
	PlanarTrackerBackend backend(TrackModel::Similarity, config);
	ASSERT_EQ(TrackStatus::Ok, backend.Reset(MakeSeed(SeedPatch(scene))));
	SimilarityFrameReader reader(scene);
	GrayPatch patch;
	ASSERT_EQ(FrameReadStatus::Ok, reader.FetchGray(1, {.w = scene.Width(), .h = scene.Height()}, patch).status);
	auto const start = scene.MotionAt(0);
	TrackStepRequest request{.frame = 1, .image = patch.View(), .search_center_x = start.cx, .search_center_y = start.cy};
	request.prediction = SimilarityPose{.center_x = start.cx, .center_y = start.cy, .a = 1.1, .b = 0};
	auto const result = backend.Step(request);
	ASSERT_EQ(TrackStatus::Ok, result.status);
	EXPECT_NEAR(scene.MotionAt(1).cx, result.candidate_center_x, .1);
	EXPECT_NEAR(1.1, EstimatedScale(result), .005);
	// An accurate hint must not hide an excessive measured shape change.
	config.max_corner_step = 2.5;
	PlanarTrackerBackend strict(TrackModel::Similarity, config);
	ASSERT_EQ(TrackStatus::Ok, strict.Reset(MakeSeed(SeedPatch(scene))));
	EXPECT_EQ(TrackFailureReason::JumpTooLarge, strict.Step(request).failure);
	// Underestimating zoom now puts a corner outside the search bound.
	request.prediction->a = 1.02;
	EXPECT_EQ(TrackFailureReason::JumpTooLarge, backend.Step(request).failure);
}

TEST(motion_track_similarity, per_step_bound_violation_reports_jump) {
	// Tighten the per-step rotation bound below the true motion: the
	// refinement converges, but the sanity gate must reject the step.
	SimilarityScene turning(1.0, 0.0, 0.02, 0.0); // 0.02 rad at frame 1
	PlanarTrackerConfig config;
	config.max_rotation_per_step = 0.01;
	PlanarTrackerBackend strict(TrackModel::Similarity, config);
	ASSERT_EQ(TrackStatus::Ok,
	          strict.Reset(MakeSeed(SeedPatch(turning))));
	auto const motion = turning.MotionAt(1);
	auto const result = StepSim(strict, turning, 1, motion, 0.0, 1.0, 16);
	EXPECT_EQ(TrackStatus::Failed, result.status);
	EXPECT_EQ(TrackFailureReason::JumpTooLarge, result.failure);
}

namespace {
// Analytic frames keep the expected centers and zoom independent of registration.
struct MotionSequence final : MotionFrameReader {
	std::vector<SimilarityMotion> poses;
	double (*texture)(double, double, int) = [](double u, double v, int) { return ObjectTex(u, v); };
	FrameInterval occlusion;
	bool full_occlusion = false;

	FrameReadResult FetchGray(int frame, RoiRect roi, GrayPatch& out) override {
		auto const& pose = poses.at(frame);
		double const c = std::cos(pose.rot) / pose.scale;
		double const s = std::sin(pose.rot) / pose.scale;
		out.frame = frame;
		out.origin_x = roi.x;
		out.origin_y = roi.y;
		out.width = out.stride = roi.w;
		out.height = roi.h;
		out.gray.resize(static_cast<size_t>(roi.w) * roi.h);
		for (int y = 0; y < roi.h; ++y) {
			for (int x = 0; x < roi.w; ++x) {
				double const dx = roi.x + x - pose.cx;
				double const dy = roi.y + y - pose.cy;
				bool const hidden = frame >= occlusion.first && frame <= occlusion.last && (full_occlusion || dx > 16);
				out.gray[(static_cast<size_t>(y) * roi.w) + x] = hidden ? 75 : Clamp8(texture((c * dx) + (s * dy), (c * dy) - (s * dx), frame));
			}
		}
		return {.status = FrameReadStatus::Ok};
	}

	std::vector<TrackSample> Track() {
		SessionDomains domains;
		domains.video_frame_count = static_cast<int>(poses.size());
		domains.decode_interval = domains.direction_domain = {.first = 0, .last = domains.video_frame_count - 1};
		domains.storage_width = 512;
		domains.storage_height = 256;
		RoiRect const roi{.x = 96, .y = 96, .w = 64, .h = 64};
		auto leases = VideoProviderLeaseState::Create();
		auto lease = leases->Acquire();
		PlanarTrackerBackend backend(TrackModel::Similarity);
		MotionTrackSession session(domains, roi, TrackDirection::Forward, TrackModel::Similarity);
		session.SetBackendSeed(0, roi, 127.5, 127.5);
		EXPECT_EQ(AnalyzeStopReason::Completed, session.RunAnalyze(*this, backend, lease, {}));
		return session.Capture()->samples;
	}
};
} // namespace

TEST(motion_track_similarity, zoom_limits_use_the_last_measurement_even_when_velocity_reverses) {
	for (auto const [first, ratio] : {std::pair{1.1, 1.35}, {0.91, 0.73}, {1.1, 0.775}, {1.1, 1.1}}) {
		SCOPED_TRACE(ratio);
		MotionSequence scene;
		for (double scale : {1., first, first * ratio}) {
			scene.poses.push_back({.cx = 127.5, .cy = 127.5, .scale = scale});
		}
		auto const samples = scene.Track();
		ASSERT_EQ(3U, samples.size());
		ASSERT_EQ(TrackStatus::Ok, samples[1].status);
		ASSERT_NEAR(first, samples[1].transform.matrix[0], .005);
		if (ratio < .75 || ratio > 1.333) {
			EXPECT_EQ(TrackStatus::Failed, samples[2].status);
			EXPECT_EQ(TrackFailureReason::JumpTooLarge, samples[2].failure);
		}
		else {
			ASSERT_EQ(TrackStatus::Ok, samples[2].status);
			EXPECT_NEAR(first * ratio, samples[2].transform.matrix[0], .005);
		}
	}
}

TEST(motion_track_similarity, accelerated_pan_stops_without_skipping_or_advancing_to_another_cell) {
	for (bool grid : {false, true}) {
		SCOPED_TRACE(grid);
		MotionSequence scene;
		// One mark distinguishes otherwise identical grid cells.
		if (grid) {
			scene.texture = [](double u, double v, int) {
				double const mark = std::exp(-(((u + 17) * (u + 17)) + (v * v)) / 32);
				return 128 + (50 * std::cos(2 * kPi * u / 13)) + (50 * std::cos(2 * kPi * v / 17)) - (90 * mark);
			};
		}
		for (int frame = 0; frame <= 8; ++frame) {
			int const t = std::min(frame, 6);
			scene.poses.push_back({.cx = 127.5 + ((grid ? 3 : 4) * t * t), .cy = 127.5});
		}
		auto const samples = scene.Track();
		ASSERT_EQ(scene.poses.size(), samples.size());
		for (size_t i = 0; i < samples.size(); ++i) {
			SCOPED_TRACE(i);
			ASSERT_EQ(TrackStatus::Ok, samples[i].status);
			EXPECT_NEAR(scene.poses[i].cx, samples[i].center_x, .15);
			EXPECT_NEAR(scene.poses[i].cy, samples[i].center_y, .15);
		}
	}
}

namespace {
void ExpectDiscPose(TrackSample const& sample, SimilarityMotion const& truth) {
	ASSERT_EQ(TrackStatus::Ok, sample.status) << "failure=" << static_cast<int>(sample.failure);
	auto const& m = sample.transform.matrix;
	EXPECT_NEAR(truth.cx, sample.center_x, .15);
	EXPECT_NEAR(truth.cy, sample.center_y, .15);
	EXPECT_NEAR(truth.rot, std::atan2(m[3], m[0]), .005);
	EXPECT_NEAR(truth.scale, std::hypot(m[0], m[3]), .005);
}

void SetDiscMotion(MotionSequence& scene, int frames) {
	for (int i = 0; i < frames; ++i) {
		scene.poses.push_back({.cx = 127.5 + (2.4 * i), .cy = 127.5 - (1.5 * i), .rot = .02 * i, .scale = 1 + (.015 * i)});
	}
}

void CheckDiscMotion(MotionSequence& scene, int frames) {
	SetDiscMotion(scene, frames);
	auto const samples = scene.Track();
	ASSERT_EQ(scene.poses.size(), samples.size());
	for (size_t i = 1; i < samples.size(); ++i) {
		SCOPED_TRACE(i);
		ExpectDiscPose(samples[i], scene.poses[i]);
	}
}

struct Disc {
	double x, y, radius, gray;
};

double PaintDisc(double gray, double u, double v, Disc disc) {
	double const alpha = std::clamp(((disc.radius - std::hypot(u - disc.x, v - disc.y)) * .5) + .5, 0., 1.);
	return (gray * (1 - alpha)) + (disc.gray * alpha);
}

double SparseDiscs(double u, double v, bool permute) {
	constexpr Disc spots[] = {
		{.x = -21, .y = -18, .radius = 7, .gray = 40},
		{.x = 9, .y = -23, .radius = 5, .gray = 200},
		{.x = -7, .y = 8, .radius = 9, .gray = 210},
		{.x = 25, .y = -7, .radius = 7, .gray = 30},
		{.x = 19, .y = 24, .radius = 5, .gray = 90},
		{.x = -20, .y = 26, .radius = 4, .gray = 80},
	};
	double gray = 137;
	constexpr size_t order[] = {4, 3, 0, 1, 5, 2};
	for (size_t i = 0; i < std::size(spots); ++i) {
		auto const& appearance = spots[permute ? order[i] : i];
		gray = PaintDisc(gray, u, v, {.x = spots[i].x, .y = spots[i].y, .radius = appearance.radius, .gray = appearance.gray});
	}
	return gray;
}
} // namespace

TEST(motion_track_similarity, sparse_discs_preserve_motion_through_partial_occlusion) {
	for (bool occluded : {false, true}) {
		SCOPED_TRACE(occluded);
		MotionSequence scene;
		scene.texture = [](double u, double v, int) { return SparseDiscs(u, v, false); };
		if (occluded) {
			scene.occlusion = {.first = 6, .last = 12};
		}
		CheckDiscMotion(scene, 19);
	}
}

TEST(motion_track_similarity, sparse_appearance_change_does_not_hold_the_previous_pose) {
	MotionSequence scene;
	SetDiscMotion(scene, 7);
	scene.texture = [](double u, double v, int frame) { return SparseDiscs(u, v, frame == 6); };
	scene.occlusion = {.first = 6, .last = 6};
	auto const samples = scene.Track();
	ASSERT_EQ(scene.poses.size(), samples.size());
	for (size_t i = 1; i < 6; ++i) {
		SCOPED_TRACE(i);
		ExpectDiscPose(samples[i], scene.poses[i]);
	}
	if (samples[6].status == TrackStatus::Failed) {
		EXPECT_EQ(TrackFailureReason::NccLow, samples[6].failure);
	}
	else {
		ExpectDiscPose(samples[6], scene.poses[6]);
	}
}

TEST(motion_track_similarity, sparse_occlusion_rejects_missing_or_rotationally_ambiguous_edges) {
	for (bool single_disc : {false, true}) {
		SCOPED_TRACE(single_disc);
		MotionSequence scene;
		scene.poses = {{.cx = 127.5, .cy = 127.5}, {.cx = 127.5, .cy = 127.5, .rot = .02}};
		scene.texture = [](double u, double v, int) { return SparseDiscs(u, v, false); };
		scene.occlusion = {.first = 1, .last = 1};
		if (single_disc) {
			// The small off-center mark disambiguates rotation only in the seed.
			scene.texture = [](double u, double v, int) {
				double const gray = PaintDisc(137, u, v, {.x = 0, .y = 0, .radius = 9, .gray = 40});
				return PaintDisc(gray, u, v, {.x = 25, .y = -7, .radius = 4, .gray = 210});
			};
		}
		else {
			scene.full_occlusion = true;
		}
		auto const samples = scene.Track();
		ASSERT_EQ(2U, samples.size());
		EXPECT_EQ(TrackStatus::Failed, samples[1].status);
		EXPECT_EQ(TrackFailureReason::NccLow, samples[1].failure);
	}
}

TEST(motion_track_similarity, partial_occlusion_during_zoom_preserves_real_rotation) {
	MotionSequence scene;
	scene.occlusion = {.first = 6, .last = 12};
	scene.texture = [](double u, double v, int) {
		// A field of soft discs has broad flat areas between short edges.
		double gray = 137;
		for (int i = 0; i < 42; ++i) {
			double const x = ((i * 37) % 83) - 41;
			double const y = (((i * i * 3) + 11) % 83) - 41;
			double const radius = 3 + (i % 7);
			double const alpha = std::clamp(((radius - std::hypot(u - x, v - y)) * .5) + .5, 0., 1.);
			gray = std::lerp(gray, 35. + ((i * 29) % 180), alpha);
		}
		return gray;
	};
	CheckDiscMotion(scene, 15);
}

TEST(motion_track_similarity, session_runs_similarity_and_fills_transform) {
	SimilarityScene scene(1.2, 0.6, 0.4 * kPi / 180.0, 0.003);
	SimilarityFrameReader reader(scene);
	PlanarTrackerBackend backend(TrackModel::Similarity);

	SessionDomains domains;
	domains.decode_interval = FrameInterval{0, 29};
	domains.direction_domain = FrameInterval{0, 29};
	domains.video_frame_count = scene.Frames();
	domains.storage_width = scene.Width();
	domains.storage_height = scene.Height();
	domains.search_radius_override = 24;

	auto lease = VideoProviderLeaseState::Create();
	auto handle = lease->Acquire();

	MotionTrackSession session(domains, kObj, TrackDirection::Forward,
	                           TrackModel::Similarity);
	// Seed at frame 10: the ROI must sit on the object AS OF frame 10.
	RoiRect const seed_roi{int(60 + 1.2 * 10), int(40 + 0.6 * 10), 44, 32};
	double const seed_cx = seed_roi.x + (kObj.w - 1) / 2.0;
	double const seed_cy = seed_roi.y + (kObj.h - 1) / 2.0;
	session.SetBackendSeed(10, seed_roi, seed_cx, seed_cy);

	AnalyzeRunHooks hooks;
	auto const stop = session.RunAnalyze(reader, backend, handle, hooks);
	EXPECT_EQ(AnalyzeStopReason::Completed, stop);

	auto const snap = session.Capture();
	ASSERT_TRUE(snap != nullptr);
	EXPECT_EQ(TrackModel::Similarity, snap->model);
	EXPECT_EQ("ecc-similarity", snap->backend_name);

	for (int frame = 11; frame <= 29; ++frame) {
		auto const* sample = FindSample(snap->samples, frame);
		ASSERT_NE(nullptr, sample) << "frame " << frame;
		EXPECT_EQ(TrackStatus::Ok, sample->status) << "frame " << frame;
		auto const motion = scene.MotionAt(frame);
		double const rot = std::atan2(sample->transform.matrix[3],
		                              sample->transform.matrix[0]);
		double const scale = std::hypot(sample->transform.matrix[0],
		                                sample->transform.matrix[3]);
		EXPECT_NEAR(motion.rot - scene.MotionAt(10).rot, rot, 0.03)
		    << "frame " << frame;
		EXPECT_NEAR(motion.scale / scene.MotionAt(10).scale, scale, 0.03)
		    << "frame " << frame;
		EXPECT_NEAR(motion.cx, sample->center_x, 0.8) << "frame " << frame;
		EXPECT_NEAR(motion.cy, sample->center_y, 0.8) << "frame " << frame;
		EXPECT_NEAR(motion.cx - seed_cx, sample->transform.matrix[2], 1.0)
		    << "frame " << frame;
	}
}
