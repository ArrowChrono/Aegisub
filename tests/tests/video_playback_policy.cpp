#include <main.h>

#include "../../src/video_playback_policy.h"

#include <libaegisub/vfr.h>

#include <array>

namespace policy = aegisub::video_playback_policy;

TEST(video_playback_policy, unrestricted_end_is_source_frame_count) {
	agi::vfr::Framerate const cfr(25.0);
	agi::vfr::Framerate const vfr({0, 30, 90, 125, 210});
	EXPECT_EQ(250, policy::CalculatePlaybackEndFrame(cfr, 250));
	EXPECT_EQ(5, policy::CalculatePlaybackEndFrame(vfr, 5));
	EXPECT_EQ(0, policy::CalculatePlaybackEndFrame(cfr, 0));
}

TEST(video_playback_policy, cfr_line_end_preserves_end_plus_one_boundary) {
	agi::vfr::Framerate const fps(25.0);
	EXPECT_EQ(0, policy::CalculatePlaybackEndFrame(fps, 100, 0));
	EXPECT_EQ(1, policy::CalculatePlaybackEndFrame(fps, 100, 1));
	EXPECT_EQ(1, policy::CalculatePlaybackEndFrame(fps, 100, 39));
	EXPECT_EQ(1, policy::CalculatePlaybackEndFrame(fps, 100, 40));
	EXPECT_EQ(2, policy::CalculatePlaybackEndFrame(fps, 100, 41));
	// The host, not this compatibility policy, chooses whether to clip a line.
	EXPECT_EQ(10, policy::CalculatePlaybackEndFrame(fps, 5, 400));
}

TEST(video_playback_policy, vfr_line_end_uses_the_timecode_boundaries) {
	agi::vfr::Framerate const fps({0, 30, 90, 125, 210});
	EXPECT_EQ(1, policy::CalculatePlaybackEndFrame(fps, 5, 29));
	EXPECT_EQ(1, policy::CalculatePlaybackEndFrame(fps, 5, 30));
	EXPECT_EQ(2, policy::CalculatePlaybackEndFrame(fps, 5, 31));
	EXPECT_EQ(2, policy::CalculatePlaybackEndFrame(fps, 5, 90));
	EXPECT_EQ(3, policy::CalculatePlaybackEndFrame(fps, 5, 91));
	EXPECT_EQ(3, policy::CalculatePlaybackEndFrame(fps, 2, 125));
}

TEST(video_playback_policy, cfr_clock_uses_exact_mapping_and_exclusive_end) {
	agi::vfr::Framerate const fps(25.0);
	struct Example {
		int time;
		int frame;
		int authority_frame;
		bool reached_end;
	};
	for (auto const& example : std::array{
			 Example{.time = 0, .frame = 0, .authority_frame = 0, .reached_end = false},
			 Example{.time = 39, .frame = 0, .authority_frame = 0, .reached_end = false},
			 Example{.time = 40, .frame = 1, .authority_frame = 1, .reached_end = false},
			 Example{.time = 199, .frame = 4, .authority_frame = 4, .reached_end = false},
			 Example{.time = 200, .frame = 4, .authority_frame = 5, .reached_end = true},
			 Example{.time = 600, .frame = 4, .authority_frame = 15, .reached_end = true}}) {
		SCOPED_TRACE(example.time);
		auto const next = policy::AdvancePlaybackFrame(fps, example.time, 5);
		EXPECT_EQ(example.frame, next.frame);
		EXPECT_EQ(example.authority_frame, next.authority_frame);
		EXPECT_EQ(example.reached_end, next.reached_end);
	}
}

TEST(video_playback_policy, vfr_clock_switches_on_exact_frame_start) {
	agi::vfr::Framerate const fps({0, 30, 90, 125, 210});
	auto before = policy::AdvancePlaybackFrame(fps, 89, 4);
	EXPECT_EQ(1, before.frame);
	EXPECT_FALSE(before.reached_end);
	auto at = policy::AdvancePlaybackFrame(fps, 90, 4);
	EXPECT_EQ(2, at.frame);
	EXPECT_FALSE(at.reached_end);
	auto last = policy::AdvancePlaybackFrame(fps, 209, 4);
	EXPECT_EQ(3, last.frame);
	EXPECT_FALSE(last.reached_end);
	auto end = policy::AdvancePlaybackFrame(fps, 210, 4);
	EXPECT_EQ(3, end.frame);
	EXPECT_EQ(4, end.authority_frame);
	EXPECT_TRUE(end.reached_end);
}

TEST(video_playback_policy, single_frame_range_displays_its_last_frame_at_end) {
	agi::vfr::Framerate const fps(25.0);
	auto const before = policy::AdvancePlaybackFrame(fps, 39, 1);
	EXPECT_EQ(0, before.frame);
	EXPECT_FALSE(before.reached_end);
	auto const end = policy::AdvancePlaybackFrame(fps, 40, 1);
	EXPECT_EQ(0, end.frame);
	EXPECT_EQ(1, end.authority_frame);
	EXPECT_TRUE(end.reached_end);
}

TEST(video_playback_policy, no_audio_clock_advances_from_absolute_origin_not_tick_count) {
	agi::vfr::Framerate const fps(25.0);
	constexpr int start_ms = 80;
	// Pure elapsed values model a monotonic host clock without a player or timer.
	auto const initial = policy::AdvancePlaybackFrame(fps, start_ms, 8);
	EXPECT_EQ(2, initial.frame);
	EXPECT_FALSE(initial.reached_end);
	auto const delayed_tick = policy::AdvancePlaybackFrame(fps, start_ms + 120, 8);
	EXPECT_EQ(5, delayed_tick.frame);
	EXPECT_FALSE(delayed_tick.reached_end);
	auto const expired = policy::AdvancePlaybackFrame(fps, start_ms + 1000, 8);
	EXPECT_EQ(7, expired.frame);
	EXPECT_EQ(27, expired.authority_frame);
	EXPECT_TRUE(expired.reached_end);
}

TEST(video_playback_policy, does_not_add_a_lower_bound_to_legacy_clock_mapping) {
	agi::vfr::Framerate const fps(25.0);
	auto const before_source = policy::AdvancePlaybackFrame(fps, -1, 5);
	EXPECT_EQ(-1, before_source.frame);
	EXPECT_EQ(-1, before_source.authority_frame);
	EXPECT_FALSE(before_source.reached_end);
}
