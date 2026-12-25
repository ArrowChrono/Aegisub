#include <main.h>

#include "../../src/include/aegisub/subtitles_provider.h"
#include "../../src/motion_track/raw_batch_motion_frame_reader.h"
#include "../../src/video/provider_lease.h"
#include "../../src/motion_track/session.h"

#include "../../src/async_video_provider.h"
#include "../../src/include/aegisub/video_provider.h"
#include "../../src/video_frame.h"

#include <libaegisub/make_unique.h>

#include <cstdint>
#include <memory>
#include <vector>

namespace {
using namespace aegisub::motion_track;
using aegisub::VideoProviderLeaseState;

class FakeSubtitlesProvider final : public SubtitlesProvider {
	void LoadSubtitles(const char*, size_t) override {}
	void DrawSubtitles(VideoFrame&, double) override {}
};

class PatternVideoProvider final : public VideoProvider {
public:
	void GetFrame(int n, VideoFrame& frame) override {
		reads.push_back(n);
		if (on_read) {
			on_read(n);
		}
		if (n == unavailable) {
			frame.data.clear();
			return;
		}
		frame.width = 4;
		frame.height = 3;
		frame.pitch = 4 * 4;
		frame.flipped = flipped;
		frame.data.assign(frame.pitch * frame.height, 0);
		for (int y = 0; y < 3; ++y)
			for (int x = 0; x < 4; ++x)
				SetBgra(x, y, frame, n);
	}
	void SetColorSpace(std::string const&) override {}
	int GetFrameCount() const override { return frame_count; }
	int GetWidth() const override { return 4; }
	int GetHeight() const override { return 3; }
	double GetDAR() const override { return 1.0; }
	agi::vfr::Framerate GetFPS() const override { return agi::vfr::Framerate(24.0); }
	std::string GetColorSpace() const override { return "BT.709"; }
	std::string GetRealColorSpace() const override { return "BT.709"; }
	SourceFrameGeometry GetFrameGeometry() const override {
		return MakeDefaultSourceFrameGeometry(4, 3);
	}
	SourceFrameNativeFormatIdentity GetNativeFormatIdentity() const override { return {}; }
	bool GetNativeFrame(int, SourceFrame&, std::shared_ptr<void>&) override { return false; }
	std::vector<SourceFrameOutputMode> GetAvailableSourceModes() const override {
		return {SourceFrameOutputMode::Bgra8};
	}
	bool SetOutputMode(SourceFrameOutputMode) override { return true; }
	std::string GetDecoderName() const override { return "pattern"; }

	std::vector<int> reads;
	std::function<void(int)> on_read;
	int unavailable = -1;
	int frame_count = 50;
	bool flipped = false;

private:
	static void SetBgra(int x, int y, VideoFrame& frame, int n) {
		size_t const base = size_t(y) * frame.pitch + size_t(x) * 4;
		frame.data[base + 0] = static_cast<std::uint8_t>(x * 10 + n);     // B
		frame.data[base + 1] = static_cast<std::uint8_t>(y * 20 + n);     // G
		frame.data[base + 2] = static_cast<std::uint8_t>(x + y + n);      // R
		frame.data[base + 3] = 255;
	}
};
}

namespace {
struct InspectSteps final : TrackerBackend {
	std::vector<int> frames;
	std::vector<int> pixels;
	std::vector<int> origins;
	[[nodiscard]] TrackModel Model() const override { return TrackModel::Translation; }
	[[nodiscard]] std::string_view Name() const noexcept override { return "inspect"; }
	TrackStatus Reset(TrackerSeed const&) override { return TrackStatus::Ok; }
	TrackStepResult Step(TrackStepRequest const& request) override {
		frames.push_back(request.frame);
		origins.push_back(request.image_origin_x);
		auto const x = 2 - request.image_origin_x;
		auto const y = 1 - request.image_origin_y;
		pixels.push_back(x >= 0 && y >= 0 && x < request.image.width && y < request.image.height
			? request.image.data[(y * request.image.stride) + x] : -1);
		return {.frame = request.frame, .status = TrackStatus::Ok,
			.candidate_center_x = static_cast<double>(request.frame % 3), .candidate_center_y = 1};
	}
};

class ReverseRead : public ::testing::Test {
protected:
	PatternVideoProvider *source;
	AsyncVideoProvider provider;
	ReverseRead() : ReverseRead(std::make_unique<PatternVideoProvider>()) {}
	explicit ReverseRead(std::unique_ptr<PatternVideoProvider> video)
	: source(video.get()), provider(std::move(video), std::make_unique<FakeSubtitlesProvider>(), AsyncVideoProviderEventSink{}) {}
	RawBatchMotionFrameReader reader{provider, provider.GetRawVideoIdentity()};
	InspectSteps backend;
	aegisub::motion_track::MotionTrackSession session{
		{.decode_interval = {.first = 0, .last = 49}, .direction_domain = {.first = 1, .last = 49},
			.video_frame_count = 50, .storage_width = 4, .storage_height = 3, .search_radius_override = 4},
		{.w = 2, .h = 2}, TrackDirection::Backward, TrackModel::Translation};
	std::shared_ptr<VideoProviderLeaseState> lease = VideoProviderLeaseState::Create();
	AnalyzeStopReason Run(AnalyzeRunHooks hooks = {}, int seed = 8) {
		session.SetBackendSeed(seed, {.w = 2, .h = 2}, 0.5, 0.5);
		auto handle = lease->Acquire();
		auto const stop = session.RunAnalyze(reader, backend, handle, std::move(hooks));
		EXPECT_FALSE(handle);
		return stop;
	}
};
}

TEST_F(ReverseRead, decodes_forward_and_crops_owned_pixels_in_tracking_order) {
	ASSERT_EQ(AnalyzeStopReason::Completed, Run());
	EXPECT_EQ((std::vector<int>{8, 1, 2, 3, 4, 5, 6, 7}), source->reads);
	EXPECT_EQ((std::vector<int>{7, 6, 5, 4, 3, 2, 1}), backend.frames);
	// BT.601 at (2,1) for the patterned frame is 14 plus its index.
	EXPECT_EQ((std::vector<int>{21, 20, 19, 18, 17, 16, 15}), backend.pixels);
	ASSERT_EQ(7U, backend.origins.size());
	EXPECT_NE(backend.origins[0], backend.origins[1]);
}

TEST_F(ReverseRead, reserves_the_tracking_workspace_before_decoding) {
	constexpr auto budget = 64U * 1024 * 1024;
	// Each 4 by 3 frame requires 12 tightly packed gray bytes.
	EXPECT_TRUE(reader.ReadReverseWindow({.first = 1, .last = 4}, {}, budget - 23).empty());
	EXPECT_TRUE(reader.ReadReverseWindow({.first = 1, .last = 4}, {}, budget + 1).empty());
	EXPECT_TRUE(source->reads.empty());
	auto const window = reader.ReadReverseWindow({.first = 1, .last = 4}, {}, budget - 24);
	ASSERT_EQ(2U, window.size());
	EXPECT_EQ((std::vector<int>{3, 4}), source->reads);
}

TEST_F(ReverseRead, stopped_reader_discards_the_partial_window) {
	auto const window = reader.ReadReverseWindow({.first = 1, .last = 4}, [&] { return source->reads.size() == 2; }, 0);
	EXPECT_EQ((std::vector<int>{1, 2}), source->reads);
	EXPECT_TRUE(window.empty());
}

TEST_F(ReverseRead, empty_stop_callback_allows_the_full_window) {
	auto const window = reader.ReadReverseWindow({.first = 1, .last = 2}, {}, 0);
	ASSERT_EQ(2U, window.size());
	EXPECT_EQ(1, window.front().image.frame);
	EXPECT_EQ(2, window.back().image.frame);
}

TEST_F(ReverseRead, missing_frame_keeps_only_the_reverse_prefix) {
	source->unavailable = 4;
	EXPECT_EQ(AnalyzeStopReason::FrameUnavailable, Run());
	EXPECT_EQ((std::vector<int>{7, 6, 5}), backend.frames);
	EXPECT_EQ(4U, session.Capture()->samples.size());
}

TEST_F(ReverseRead, failure_in_the_next_window_retains_every_newer_frame) {
	source->unavailable = 8;
	ASSERT_EQ(AnalyzeStopReason::FrameUnavailable, Run({}, 41));
	ASSERT_EQ(32U, backend.frames.size());
	EXPECT_EQ(40, backend.frames.front());
	EXPECT_EQ(9, backend.frames.back());
	EXPECT_EQ(33U, session.Capture()->samples.size());
}

TEST_F(ReverseRead, cancel_after_last_decode_prevents_registration) {
	bool cancel = false;
	source->on_read = [&](int frame) { cancel = frame == 1; };
	EXPECT_EQ(AnalyzeStopReason::UserCanceled, Run({.user_cancelled = [&] { return cancel; }}, 2));
	EXPECT_TRUE(backend.frames.empty());
}

TEST_F(ReverseRead, cancel_during_decode_stops_before_the_next_fetch) {
	bool cancel = false;
	source->on_read = [&](int frame) { cancel = frame == 2; };
	EXPECT_EQ(AnalyzeStopReason::UserCanceled, Run({.user_cancelled = [&] { return cancel; }}));
	EXPECT_EQ((std::vector<int>{8, 1, 2}), source->reads);
	EXPECT_TRUE(backend.frames.empty());
	EXPECT_EQ(1U, session.Capture()->samples.size());
}

TEST_F(ReverseRead, retirement_during_decode_discards_the_seed_and_window) {
	source->on_read = [&](int frame) {
		if (frame == 2) {
			lease->Begin();
		}
	};
	EXPECT_EQ(AnalyzeStopReason::ProviderChanged, Run());
	EXPECT_EQ((std::vector<int>{8, 1, 2}), source->reads);
	EXPECT_TRUE(backend.frames.empty());
	EXPECT_TRUE(session.Capture()->samples.empty());
}

TEST(motion_track_raw_batch_reader, converts_inbounds_pixels_with_bt601) {
	auto provider = agi::make_unique<AsyncVideoProvider>(
		agi::make_unique<PatternVideoProvider>(),
		agi::make_unique<FakeSubtitlesProvider>(),
		AsyncVideoProviderEventSink{});

	RawBatchMotionFrameReader reader(*provider, provider->GetRawVideoIdentity());
	GrayPatch patch;
	ASSERT_EQ(FrameReadStatus::Ok, reader.FetchGray(2, {.w = 4, .h = 3}, patch).status);
	ASSERT_EQ(12u, patch.gray.size());
	EXPECT_EQ(2, patch.frame);
	for (int y = 0; y < 3; ++y)
		for (int x = 0; x < 4; ++x) {
			int const b = x * 10 + 2;
			int const g = y * 20 + 2;
			int const r = x + y + 2;
			EXPECT_EQ((77 * r + 150 * g + 29 * b) >> 8, patch.gray[size_t(y) * 4 + x]);
		}
}

TEST(motion_track_raw_batch_reader, out_of_bounds_roi_uses_intersection_mean_fill) {
	auto provider = agi::make_unique<AsyncVideoProvider>(
		agi::make_unique<PatternVideoProvider>(),
		agi::make_unique<FakeSubtitlesProvider>(),
		AsyncVideoProviderEventSink{});

	RawBatchMotionFrameReader reader(*provider, provider->GetRawVideoIdentity());
	GrayPatch patch;
	ASSERT_EQ(FrameReadStatus::Ok, reader.FetchGray(1, {.x = 2, .y = 0, .w = 4, .h = 3}, patch).status);
	ASSERT_EQ(12u, patch.gray.size());
	auto const gray_at = [](int x, int y) {
		return (77 * (x + y + 1) + 150 * (y * 20 + 1) + 29 * (x * 10 + 1)) >> 8;
	};
	int sum = 0;
	for (int y = 0; y < 3; ++y)
		sum += gray_at(2, y) + gray_at(3, y);
	int const fill = (sum + 3) / 6;
	for (int y = 0; y < 3; ++y)
		for (int x = 0; x < 4; ++x)
			EXPECT_EQ(x < 2 ? gray_at(2 + x, y) : fill, patch.gray[size_t(y) * 4 + x]);
}

TEST(motion_track_raw_batch_reader, stale_identity_and_missing_frame_are_distinct) {
	auto provider = agi::make_unique<AsyncVideoProvider>(
		agi::make_unique<PatternVideoProvider>(),
		agi::make_unique<FakeSubtitlesProvider>(),
		AsyncVideoProviderEventSink{});

	auto identity = provider->GetRawVideoIdentity();
	GrayPatch patch;
	RawBatchMotionFrameReader reader(*provider, identity);
	RoiRect const roi{.w = 4, .h = 3};
	EXPECT_EQ(FrameReadStatus::FrameUnavailable, reader.FetchGray(identity.frame_count, roi, patch).status);
	++identity.generation;
	RawBatchMotionFrameReader stale(*provider, identity);
	EXPECT_EQ(FrameReadStatus::ProviderChanged, stale.FetchGray(0, roi, patch).status);
	EXPECT_TRUE(patch.gray.empty());
	auto const window = stale.ReadReverseWindow({.first = 0, .last = 4}, [] { return false; }, 0);
	ASSERT_FALSE(window.empty());
	EXPECT_EQ(FrameReadStatus::ProviderChanged, window.back().read.status);
}

TEST(motion_track_provider_lease, acquire_release_and_drain) {
	auto state = VideoProviderLeaseState::Create();
	{
		auto handle = state->Acquire();
		ASSERT_TRUE(handle);
		EXPECT_FALSE(handle.ChangeRequested());
		state->Begin();
		EXPECT_TRUE(handle.ChangeRequested());
		// Retirement denies new leases.
		EXPECT_FALSE(state->Acquire());
	}
	// Handle released: drain completes immediately.
	state->Drain();
	state->Complete();

	auto again = state->Acquire();
	ASSERT_TRUE(again);
	EXPECT_FALSE(again.ChangeRequested());
}

TEST(motion_track_provider_lease, generation_bump_is_visible_to_outstanding_handles) {
	auto state = VideoProviderLeaseState::Create();
	auto handle = state->Acquire();
	ASSERT_TRUE(handle);
	state->Begin(); // bumps the generation
	EXPECT_TRUE(handle.ChangeRequested());
	state->Complete();
}

TEST(motion_track_provider_lease, drain_for_times_out_while_lease_held) {
	auto state = VideoProviderLeaseState::Create();
	auto handle = state->Acquire();
	EXPECT_FALSE(state->DrainFor(std::chrono::milliseconds(50)));
	handle.Release();
	EXPECT_TRUE(state->DrainFor(std::chrono::milliseconds(50)));
}
