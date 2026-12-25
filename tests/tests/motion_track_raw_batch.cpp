#include <main.h>

#include "../../src/include/aegisub/subtitles_provider.h"
#include "../../src/motion_track/raw_batch_motion_frame_reader.h"
#include "../../src/video/provider_lease.h"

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

	int frame_count = 10;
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
