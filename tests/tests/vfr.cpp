// Copyright (c) 2010, Thomas Goyne <plorkyeran@aegisub.org>
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
// ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
//
// Aegisub Project http://www.aegisub.org/

#include <libaegisub/fs.h>
#include <libaegisub/vfr.h>

#include <algorithm>
#include <climits>
#include <fstream>
#include <iterator>
#include <limits>
#include <random>
#include <stdexcept>
#include <utility>

#include <main.h>
#include <util.h>

using namespace agi::vfr;
using namespace util;

#define EXPECT_RANGE(low, high, test) \
	EXPECT_LE(low, test); \
	EXPECT_GE(high, test)

TEST(lagi_vfr, constructors_good) {
	EXPECT_NO_THROW(Framerate(1.));
	EXPECT_NO_THROW(Framerate(Framerate(1.)));
	EXPECT_NO_THROW(Framerate({ 0, 10 }));

	EXPECT_NO_THROW(Framerate("data/vfr/in/v1_start_equals_end.txt"));
	EXPECT_NO_THROW(Framerate("data/vfr/in/v1_whitespace.txt"));
	EXPECT_NO_THROW(Framerate("data/vfr/in/v1_assume_int.txt"));
	EXPECT_NO_THROW(Framerate("data/vfr/in/v1_out_of_order.txt"));
}

TEST(lagi_vfr, fps_description_rational_vs_double) {
	auto const ntsc = Framerate(24000, 1001);
	EXPECT_EQ(std::make_pair(int64_t(24000), int64_t(1001)), ntsc.FPSFraction());
	EXPECT_EQ("24000/1001 (23.976 fps)", ntsc.FPSDescription());

	// Literal doubles stay decimal; do not rewrite as 2997/125.
	auto const rounded = Framerate(23.976);
	EXPECT_EQ("23.976 fps", rounded.FPSDescription());

	auto const via_double = Framerate(24000.0 / 1001.0);
	EXPECT_EQ("23.976 fps", via_double.FPSDescription());

	// 1000 ms/frame average → 1 fps
	auto const vfr = Framerate({0, 1000, 2000, 3000});
	EXPECT_TRUE(vfr.IsVFR());
	EXPECT_EQ("VFR, avg 1.000 fps", vfr.FPSDescription());
}

TEST(lagi_vfr, constructors_bad_cfr) {
	EXPECT_THROW(Framerate(-1.), InvalidFramerate);
	EXPECT_THROW(Framerate(1000.1), InvalidFramerate);
}

TEST(lagi_vfr, checked_conversions_preserve_rounding_and_v1_phase) {
	for (auto const& fps : {Framerate(25.), Framerate(30000, 1001),
							Framerate({0, 40, 100, 160, 240}), Framerate({0, 0, 1}),
							Framerate("data/vfr/in/v1_assume_int.txt")}) {
		for (auto mode : {EXACT, START, END}) {
			for (int frame : {-100, -1, 0, 1, 2, 10, 11, 12, 10000})
				EXPECT_EQ(fps.TimeAtFrame(frame, mode), fps.CheckedTimeAtFrame(frame, mode));
			for (int ms : {-100001, -1000, -1, 0, 1, 39, 40, 41, 100, 240, 367, 407, 100000})
				EXPECT_EQ(fps.FrameAtTime(ms, mode), fps.CheckedFrameAtTime(ms, mode));
		}
	}
	auto const v1 = Framerate("data/vfr/in/v1_assume_int.txt");
	EXPECT_EQ(367, v1.CheckedTimeAtFrame(11));
	EXPECT_EQ(407, v1.CheckedTimeAtFrame(12));
	EXPECT_EQ(387, v1.CheckedTimeAtFrame(12, START));
	EXPECT_EQ(427, v1.CheckedTimeAtFrame(12, END));
	EXPECT_EQ(-20, v1.CheckedTimeAtFrame(0, START));
}

TEST(lagi_vfr, seeded_conversions_match_an_independent_frame_schedule) {
	// Enumerate the frame starts first, then look up visibility intervals.
	// The small domain keeps the independent schedule in range.
	std::mt19937 rng(0x51de);
	for (auto const& [num, den] : {std::pair{25, 1}, {60, 1}, {120, 1}, {24000, 1001}, {30000, 1001}}) {
		Framerate const rate(num, den);
		std::vector<int> schedule;
		for (int64_t i = 0; i <= 5000; ++i)
			schedule.push_back(static_cast<int>((i * den * 1000 + num / 2) / num));
		for (int i = 0; i < 512; ++i) {
			int const frame = 1 + static_cast<int>(rng() % 4999);
			int const ms = 1 + static_cast<int>(rng() % (schedule.back() - 1));
			for (auto mode : {EXACT, START, END}) {
				SCOPED_TRACE(::testing::Message() << num << '/' << den << " mode " << mode << " frame " << frame << " ms " << ms);
				auto const end = mode == EXACT ? std::ranges::upper_bound(schedule, ms) : std::ranges::lower_bound(schedule, ms);
				int const visible = static_cast<int>(end - schedule.begin()) - (mode == START ? 0 : 1);
				int const adjacent = frame + (mode == END) - (mode == START);
				int const midpoint = (schedule[frame] + schedule[adjacent] + 1) / 2;
				EXPECT_EQ(visible, rate.FrameAtTime(ms, mode));
				EXPECT_EQ(visible, rate.CheckedFrameAtTime(ms, mode));
				EXPECT_EQ(midpoint, rate.TimeAtFrame(frame, mode));
				EXPECT_EQ(midpoint, rate.CheckedTimeAtFrame(frame, mode));
			}
		}
	}
}

TEST(lagi_vfr, table_lookup_keeps_the_last_duplicate_across_window_sizes) {
	std::vector<int> times{0, 0, 3};
	for (int size = 3; size <= 65; ++size) {
		Framerate const rate(times);
		for (int ms = 0; ms <= times.back(); ++ms) {
			int const visible = static_cast<int>(std::ranges::upper_bound(times, ms) - times.begin()) - 1;
			EXPECT_EQ(visible, rate.FrameAtTime(ms));
			EXPECT_EQ(visible, rate.CheckedFrameAtTime(ms + 1, END));
			EXPECT_EQ(visible + 1, rate.FrameAtTime(ms + 1, START));
		}
		times.push_back(times.back() + size % 3);
	}
}

TEST(lagi_vfr, signed_rounding_duplicate_lookup_and_final_midpoint) {
	Framerate const ntsc(24000, 1001);
	EXPECT_EQ(-41, ntsc.TimeAtFrame(-1));
	EXPECT_EQ(-62, ntsc.TimeAtFrame(-1, START));
	EXPECT_EQ(-20, ntsc.TimeAtFrame(-1, END));
	EXPECT_EQ(-2, ntsc.FrameAtTime(-42));
	EXPECT_EQ(-1, ntsc.FrameAtTime(-41));
	Framerate const table({0, 40, 40, 91});
	EXPECT_EQ(2, table.CheckedFrameAtTime(40));
	EXPECT_EQ(1, table.CheckedFrameAtTime(40, START));
	EXPECT_EQ(2, table.CheckedFrameAtTime(41, END));
	// Adjacent starts at 2147483600 and 2147483700 straddle INT_MAX.
	Framerate const slow(10.0);
	EXPECT_THROW(static_cast<void>(slow.CheckedTimeAtFrame(21474837)), std::overflow_error);
	EXPECT_EQ(2147483550, slow.CheckedTimeAtFrame(21474836, START));
	EXPECT_THROW(static_cast<void>(slow.CheckedTimeAtFrame(21474836, END)), std::overflow_error);
}

TEST(lagi_vfr, checked_conversions_allow_large_intermediate_products) {
	auto const fps = Framerate(25.);
	EXPECT_EQ(400000000, fps.CheckedTimeAtFrame(10000000));
	EXPECT_EQ(-400000000, fps.CheckedTimeAtFrame(-10000000));
	EXPECT_EQ(10000000, fps.CheckedFrameAtTime(400000000));
	EXPECT_EQ(-10000000, fps.CheckedFrameAtTime(-400000000));
	EXPECT_EQ(53687091, fps.CheckedFrameAtTime(INT_MAX));
	EXPECT_EQ(-53687092, fps.CheckedFrameAtTime(INT_MIN));
	EXPECT_EQ(2147483640, fps.CheckedTimeAtFrame(53687091));
	EXPECT_EQ(2147483620, fps.CheckedTimeAtFrame(53687091, START));
	EXPECT_THROW(static_cast<void>(fps.CheckedTimeAtFrame(53687091, END)), std::overflow_error);
	EXPECT_THROW(static_cast<void>(fps.CheckedTimeAtFrame(-53687092)), std::overflow_error);
}

TEST(lagi_vfr, checked_midpoints_only_require_final_result_to_fit) {
	auto const fps = Framerate(1000.);
	EXPECT_EQ(INT_MIN, fps.CheckedFrameAtTime(INT_MIN, START));
	EXPECT_THROW(static_cast<void>(fps.CheckedFrameAtTime(INT_MIN, END)), std::overflow_error);
	EXPECT_EQ(INT_MAX, fps.CheckedFrameAtTime(INT_MAX));
	EXPECT_EQ(INT_MIN, fps.CheckedTimeAtFrame(INT_MIN, START));
	EXPECT_EQ(INT_MIN, fps.CheckedTimeAtFrame(int64_t{INT_MIN} - 1, END));
	EXPECT_EQ(INT_MAX, fps.CheckedTimeAtFrame(INT_MAX, START));
	EXPECT_THROW(static_cast<void>(fps.CheckedTimeAtFrame(INT_MAX, END)), std::overflow_error);
	EXPECT_THROW(static_cast<void>(fps.CheckedFrameAtTime(int64_t{INT_MAX} + 1)), std::overflow_error);
	EXPECT_THROW(static_cast<void>(fps.CheckedTimeAtFrame(int64_t{INT_MAX} + 1)), std::overflow_error);
}

TEST(lagi_vfr, checked_conversions_validate_before_narrowing_small_inputs) {
	// At three billion ms per frame, only the midpoint fits in int.
	Framerate const slow(1, 3'000'000);
	EXPECT_EQ(1'500'000'000, slow.CheckedTimeAtFrame(0, END));
	EXPECT_EQ(-1'500'000'000, slow.CheckedTimeAtFrame(0, START));
	EXPECT_THROW(static_cast<void>(slow.CheckedTimeAtFrame(1)), std::overflow_error);
	EXPECT_THROW(static_cast<void>(slow.CheckedTimeAtFrame(-1)), std::overflow_error);

	// Replay rates can exceed 1000 fps. Even a small time can overflow the frame index.
	auto const fast = Framerate::FromState({.numerator = 100'000'000'000, .denominator = 1});
	EXPECT_EQ(2'049'999'999, fast.CheckedFrameAtTime(20));
	EXPECT_THROW(static_cast<void>(fast.CheckedFrameAtTime(21)), std::overflow_error);
	EXPECT_THROW(static_cast<void>(fast.CheckedFrameAtTime(-22)), std::overflow_error);
}

TEST(lagi_vfr, checked_conversions_cover_full_int64_inputs_and_rational_rates) {
	auto const max = std::numeric_limits<int64_t>::max();
	auto const min = std::numeric_limits<int64_t>::min();
	auto const fps = Framerate(max, max);
	EXPECT_EQ(1000, fps.CheckedTimeAtFrame(1));
	EXPECT_EQ(-1000, fps.CheckedTimeAtFrame(-1));
	for (auto mode : {EXACT, START, END}) {
		EXPECT_THROW(static_cast<void>(fps.CheckedTimeAtFrame(max, mode)), std::overflow_error);
		EXPECT_THROW(static_cast<void>(fps.CheckedTimeAtFrame(min, mode)), std::overflow_error);
		EXPECT_THROW(static_cast<void>(fps.CheckedFrameAtTime(max, mode)), std::overflow_error);
		EXPECT_THROW(static_cast<void>(fps.CheckedFrameAtTime(min, mode)), std::overflow_error);
		EXPECT_EQ(0, Framerate().CheckedTimeAtFrame(min, mode));
		EXPECT_EQ(0, Framerate().CheckedTimeAtFrame(max, mode));
	}
	auto const slow = Framerate(1, max);
	EXPECT_EQ(0, slow.CheckedFrameAtTime(max));
	EXPECT_EQ(-1, slow.CheckedFrameAtTime(min));
	EXPECT_THROW(static_cast<void>(slow.CheckedTimeAtFrame(1)), std::overflow_error);
}

TEST(lagi_vfr, ordinary_conversions_narrow_only_the_final_result) {
	Framerate const fps(25.);
	EXPECT_EQ(53687091, fps.FrameAtTime(INT_MAX));
	EXPECT_EQ(-53687092, fps.FrameAtTime(INT_MIN));
	EXPECT_EQ(-53687091, fps.FrameAtTime(INT_MIN, START));
	EXPECT_EQ(2147483640, fps.TimeAtFrame(53687091));
	EXPECT_EQ(2147483620, fps.TimeAtFrame(53687091, START));
	EXPECT_EQ(static_cast<int>(2147483660LL), fps.TimeAtFrame(53687091, END));
	EXPECT_EQ(static_cast<int>(-2147483680LL), fps.TimeAtFrame(-53687092));
	for (int frame : {4194303, 4194304, 9223371, 9223372, 9223373, 10000000}) {
		EXPECT_EQ(40 * frame, fps.TimeAtFrame(frame));
		EXPECT_EQ(-40 * frame, fps.TimeAtFrame(-frame));
	}
	for (int ms : {16777215, 16777216, 33554431, 33554432, 368934881, 368934882, 400000000}) {
		EXPECT_EQ(ms / 40, fps.FrameAtTime(ms));
		EXPECT_EQ(-(ms + 39) / 40, fps.FrameAtTime(-ms));
	}
	Framerate const fast(1000.);
	EXPECT_EQ(INT_MIN, fast.FrameAtTime(INT_MIN, START));
	EXPECT_EQ(INT_MIN, fast.TimeAtFrame(INT_MIN, START));
	EXPECT_EQ(INT_MIN, fast.TimeAtFrame(INT_MAX, END));
	Framerate const unit(INT64_MAX, INT64_MAX);
	EXPECT_EQ(1, unit.FrameAtTime(1000));
	EXPECT_EQ(-1, unit.FrameAtTime(-1000));
	EXPECT_EQ(1500, unit.TimeAtFrame(1, END));
	EXPECT_EQ(-1500, unit.TimeAtFrame(-1, START));
	EXPECT_EQ(-1000, unit.TimeAtFrame(INT_MAX));
	// The high bits of this timestamp exceed even int64_t. Keep its low 32 bits.
	Framerate const slow(1, INT64_MAX);
	EXPECT_EQ(1000, slow.TimeAtFrame(INT_MAX));
	EXPECT_EQ(-1000, slow.TimeAtFrame(-INT_MAX));
}

TEST(lagi_vfr, wide_vfr_extrapolation_keeps_phase_and_neighbor_rounding) {
	// A 32 fps tail at 62.5 ms. Its next two starts round to 94 and 125.
	constexpr int64_t den = int64_t{1} << 33;
	auto const rate = Framerate::FromState({.numerator = 32 * den, .denominator = den, .last = 2000 * den, .timecodes = {0, 31, 63}});
	EXPECT_EQ(94, rate.TimeAtFrame(3));
	EXPECT_EQ(79, rate.TimeAtFrame(3, START));
	EXPECT_EQ(110, rate.TimeAtFrame(3, END));
	EXPECT_EQ(2, rate.FrameAtTime(93));
	EXPECT_EQ(3, rate.FrameAtTime(94));
	EXPECT_EQ(3, rate.FrameAtTime(94, START));
	EXPECT_EQ(2, rate.FrameAtTime(94, END));
	EXPECT_EQ(312500000, rate.TimeAtFrame(10000000));
	EXPECT_EQ(10000000, rate.FrameAtTime(312500000));
}

TEST(lagi_vfr, constructors_zero_denominator) {
	EXPECT_THROW(Framerate(30, 0, true), InvalidFramerate);
	EXPECT_THROW(Framerate(30, 0, false), InvalidFramerate);
}

TEST(lagi_vfr, constructors_phase_limit) {
	// Each interval contributes 10^12 units to the stored phase.
	constexpr int max_intervals = 9'223'372;
	std::vector<int> timecodes(max_intervals + 2);
	timecodes.back() = max_intervals + 1;
	EXPECT_THROW(Framerate(std::move(timecodes)), InvalidFramerate);

	timecodes.assign(max_intervals + 1, 0);
	timecodes.back() = max_intervals;
	EXPECT_EQ(9'223'372'000'000'000'000LL, Framerate(std::move(timecodes)).GetState().last);
}

TEST(lagi_vfr, constructors_normalized_timecode_limit) {
	EXPECT_THROW(Framerate({INT_MIN, 0}), InvalidFramerate);
	EXPECT_EQ(INT_MAX, Framerate({INT_MIN, -1}).TimeAtFrame(1));
}

TEST(lagi_vfr, constructors_bad_timecodes) {
	EXPECT_THROW(Framerate(std::initializer_list<int>{}), InvalidFramerate);
	EXPECT_THROW(Framerate({0}), InvalidFramerate);
	EXPECT_THROW(Framerate({10, 0}), InvalidFramerate);
	EXPECT_THROW(Framerate({0, 0}), InvalidFramerate);
}

TEST(lagi_vfr, unloaded_time_at_frame_is_zero_for_all_time_modes) {
	Framerate fps;
	ASSERT_FALSE(fps.IsLoaded());

	for (int frame : {std::numeric_limits<int>::min(), -1, 0, 1, std::numeric_limits<int>::max()}) {
		EXPECT_EQ(0, fps.TimeAtFrame(frame, EXACT));
		EXPECT_EQ(0, fps.TimeAtFrame(frame, START));
		EXPECT_EQ(0, fps.TimeAtFrame(frame, END));
	}
}

TEST(lagi_vfr, diagnostic_state_preserves_cfr_vfr_and_v1_extrapolation) {
	for (auto const& original : {
			 Framerate(), Framerate(23.976), Framerate(30000, 1001),
			 Framerate({0, 41, 83, 130, 165, 208}), Framerate({0, 0, 1}),
			 Framerate("data/vfr/in/v1_out_of_order.txt"),
			 Framerate("data/vfr/in/v1_assume_int.txt")}) {
		auto restored = Framerate::FromState(original.GetState());
		EXPECT_EQ(original.IsLoaded(), restored.IsLoaded());
		EXPECT_EQ(original.IsVFR(), restored.IsVFR());
		EXPECT_EQ(original.FPSFraction(), restored.FPSFraction());
		EXPECT_EQ(original.NeedsDropFrames(), restored.NeedsDropFrames());
		EXPECT_EQ(original.GetState().timecodes, restored.GetState().timecodes);
		for (int frame : {-100, -1, 0, 1, 5, 99, 3000, 10000}) {
			for (auto mode : {EXACT, START, END}) {
				int const time = original.TimeAtFrame(frame, mode);
				EXPECT_EQ(time, restored.TimeAtFrame(frame, mode));
				if (original.IsLoaded())
					EXPECT_EQ(original.FrameAtTime(time, mode), restored.FrameAtTime(time, mode));
			}
		}
	}
}

TEST(lagi_vfr, diagnostic_state_rejects_invalid_rate_and_timecode_table) {
	auto state = Framerate({0, 41, 83}).GetState();
	state.denominator = 0;
	EXPECT_THROW(Framerate::FromState(state), InvalidFramerate);
	state.denominator = int64_t{1} << 61;
	EXPECT_THROW(Framerate::FromState(state), InvalidFramerate);
	state = Framerate({0, 41, 83}).GetState();
	state.numerator = -1;
	EXPECT_THROW(Framerate::FromState(state), InvalidFramerate);
	state = Framerate({0, 41, 83}).GetState();
	state.timecodes.clear();
	EXPECT_THROW(Framerate::FromState(state), InvalidFramerate);
	state.timecodes = {0, 83, 41};
	EXPECT_THROW(Framerate::FromState(state), InvalidFramerate);
	state.timecodes = {1, 41, 83};
	EXPECT_THROW(Framerate::FromState(state), InvalidFramerate);
	state.timecodes = {0, 0};
	EXPECT_THROW(Framerate::FromState(state), InvalidFramerate);
	state = Framerate().GetState();
	state.last = 1;
	EXPECT_THROW(Framerate::FromState(state), InvalidFramerate);
}

TEST(lagi_vfr, constructors_bad_v1) {
	EXPECT_THROW(Framerate("data/vfr/in/v1_bad_seperators.txt"), MalformedLine);
	EXPECT_THROW(Framerate("data/vfr/in/v1_too_few_parts.txt"), MalformedLine);
	EXPECT_THROW(Framerate("data/vfr/in/v1_too_many_parts.txt"), MalformedLine);
	EXPECT_THROW(Framerate("data/vfr/in/v1_float_frame_number.txt"), MalformedLine);
	EXPECT_THROW(Framerate("data/vfr/in/v1_start_end_overlap.txt"), InvalidFramerate);
	EXPECT_THROW(Framerate("data/vfr/in/v1_fully_contained.txt"), InvalidFramerate);
	EXPECT_THROW(Framerate("data/vfr/in/v1_assume_over_1000.txt"), InvalidFramerate);
	EXPECT_THROW(Framerate("data/vfr/in/v1_override_over_1000.txt"), InvalidFramerate);
	EXPECT_THROW(Framerate("data/vfr/in/v1_override_zero.txt"), InvalidFramerate);
	EXPECT_THROW(Framerate("data/vfr/in/v1_negative_start_of_range.txt"), InvalidFramerate);
	EXPECT_THROW(Framerate("data/vfr/in/v1_end_less_than_start.txt"), InvalidFramerate);
}

TEST(lagi_vfr, v1_range_limits) {
	EXPECT_THROW(Framerate("data/vfr/in/v1_assume_underflow.txt"), InvalidFramerate);
	EXPECT_THROW(Framerate("data/vfr/in/v1_duration_overflow.txt"), InvalidFramerate);
	EXPECT_THROW(Framerate("data/vfr/in/v1_end_overflow.txt"), InvalidFramerate);
	EXPECT_THROW(Framerate("data/vfr/in/v1_time_overflow.txt"), InvalidFramerate);
	EXPECT_THROW(Framerate("data/vfr/in/v1_large_phase_overflow.txt"), InvalidFramerate);
	// The timestamp fits in int, but its unrounded phase reaches 2^63.
	EXPECT_THROW(Framerate("data/vfr/in/v1_phase_overflow.txt"), InvalidFramerate);
	// The unrounded timestamp is INT_MAX + 0.25 ms and still rounds to INT_MAX.
	EXPECT_EQ(INT_MAX, Framerate("data/vfr/in/v1_time_limit.txt").TimeAtFrame(1));
}

TEST(lagi_vfr, constructors_bad_v2) {
	EXPECT_THROW(Framerate("data/vfr/in/v2_empty.txt"), InvalidFramerate);
	EXPECT_THROW(Framerate("data/vfr/in/v2_out_of_order.txt"), InvalidFramerate);

	EXPECT_THROW(Framerate("data/vfr/in/empty.txt"), UnknownFormat);
}

TEST(lagi_vfr, cfr_frame_at_time_exact) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(1.));
	EXPECT_EQ(0, fps.FrameAtTime(0));
	EXPECT_EQ(0, fps.FrameAtTime(999));
	EXPECT_EQ(1, fps.FrameAtTime(1000));
	EXPECT_EQ(1, fps.FrameAtTime(1999));
	EXPECT_EQ(100, fps.FrameAtTime(100000));
	EXPECT_EQ(-1, fps.FrameAtTime(-1));
	EXPECT_EQ(-1, fps.FrameAtTime(-1000));
	EXPECT_EQ(-2, fps.FrameAtTime(-1001));
}

TEST(lagi_vfr, cfr_frame_at_time_start) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(1.));
	EXPECT_EQ(0, fps.FrameAtTime(0, START));
	EXPECT_EQ(1, fps.FrameAtTime(1, START));
	EXPECT_EQ(1, fps.FrameAtTime(1000, START));
	EXPECT_EQ(2, fps.FrameAtTime(1001, START));
	EXPECT_EQ(100, fps.FrameAtTime(100000, START));
	EXPECT_EQ(0, fps.FrameAtTime(-1, START));
	EXPECT_EQ(0, fps.FrameAtTime(-999, START));
	EXPECT_EQ(-1, fps.FrameAtTime(-1000, START));
	EXPECT_EQ(-1, fps.FrameAtTime(-1999, START));
}

TEST(lagi_vfr, cfr_frame_at_time_end) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(1.));
	EXPECT_EQ(-1, fps.FrameAtTime(0, END));
	EXPECT_EQ(0, fps.FrameAtTime(1, END));
	EXPECT_EQ(0, fps.FrameAtTime(1000, END));
	EXPECT_EQ(1, fps.FrameAtTime(1001, END));
	EXPECT_EQ(99, fps.FrameAtTime(100000, END));
	EXPECT_EQ(-1, fps.FrameAtTime(-1, END));
	EXPECT_EQ(-1, fps.FrameAtTime(-999, END));
	EXPECT_EQ(-2, fps.FrameAtTime(-1000, END));
	EXPECT_EQ(-2, fps.FrameAtTime(-1999, END));
}

TEST(lagi_vfr, cfr_time_at_frame_exact) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(1.));
	EXPECT_EQ(    0, fps.TimeAtFrame(0));
	EXPECT_EQ( 1000, fps.TimeAtFrame(1));
	EXPECT_EQ( 2000, fps.TimeAtFrame(2));
	EXPECT_EQ(-1000, fps.TimeAtFrame(-1));
}

TEST(lagi_vfr, cfr_time_at_frame_start) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(1.));
	EXPECT_RANGE( -999,     0, fps.TimeAtFrame( 0, START));
	EXPECT_RANGE(    1,  1000, fps.TimeAtFrame( 1, START));
	EXPECT_RANGE( 1001,  2000, fps.TimeAtFrame( 2, START));
	EXPECT_RANGE(-1999, -1000, fps.TimeAtFrame(-1, START));
}

TEST(lagi_vfr, cfr_time_at_frame_end) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(1.));
	EXPECT_RANGE(   1, 1000, fps.TimeAtFrame( 0, END));
	EXPECT_RANGE(1001, 2000, fps.TimeAtFrame( 1, END));
	EXPECT_RANGE(2001, 3000, fps.TimeAtFrame( 2, END));
	EXPECT_RANGE(-999,    0, fps.TimeAtFrame(-1, END));
}

TEST(lagi_vfr, cfr_round_trip_exact) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(1.));
	for (int i = -10; i < 11; i++) {
		EXPECT_EQ(i, fps.FrameAtTime(fps.TimeAtFrame(i)));
	}

	ASSERT_NO_THROW(fps = Framerate(24000, 1001));
	int frames[] = {-100, -10, -1, 0, 1, 10, 100, 6820};
	for (int i : frames) {
		EXPECT_EQ(i, fps.FrameAtTime(fps.TimeAtFrame(i)));
	}
}

TEST(lagi_vfr, cfr_round_trip_start) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(1.));
	for (int i = -10; i < 11; i++) {
		EXPECT_EQ(i, fps.FrameAtTime(fps.TimeAtFrame(i, START), START));
	}

	ASSERT_NO_THROW(fps = Framerate(24000, 1001));
	int frames[] = {-100, -10, -1, 0, 1, 10, 100, 6820};
	for (int i : frames) {
		EXPECT_EQ(i, fps.FrameAtTime(fps.TimeAtFrame(i, START), START));
	}
}

TEST(lagi_vfr, cfr_round_trip_end) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(1.));
	for (int i = -10; i < 11; i++) {
		EXPECT_EQ(i, fps.FrameAtTime(fps.TimeAtFrame(i, END), END));
	}

	ASSERT_NO_THROW(fps = Framerate(24000, 1001));
	int frames[] = {-100, -10, -1, 0, 1, 10, 100, 6820};
	for (int i : frames) {
		EXPECT_EQ(i, fps.FrameAtTime(fps.TimeAtFrame(i, END), END));
	}
}

TEST(lagi_vfr, vfr_round_trip_exact) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate({ 0, 1000, 1500, 2000, 2001, 2002, 2003 }));
	for (int i = -10; i < 11; i++) {
		EXPECT_EQ(i, fps.FrameAtTime(fps.TimeAtFrame(i)));
	}
}

TEST(lagi_vfr, vfr_round_trip_start) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate({ 0, 1000, 1500, 2000, 2001, 2002, 2003 }));
	for (int i = -10; i < 11; i++) {
		EXPECT_EQ(i, fps.FrameAtTime(fps.TimeAtFrame(i, START), START));
	}
}

TEST(lagi_vfr, vfr_round_trip_end) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate({ 0, 1000, 1500, 2000, 2001, 2002, 2003 }));
	for (int i = -10; i < 11; i++) {
		EXPECT_EQ(i, fps.FrameAtTime(fps.TimeAtFrame(i, END), END));
	}
}

TEST(lagi_vfr, vfr_time_at_frame_exact) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate({ 0, 1000, 1500, 2000, 2001 }));
	EXPECT_EQ(0, fps.TimeAtFrame(0));
	EXPECT_EQ(1000, fps.TimeAtFrame(1));
	EXPECT_EQ(1500, fps.TimeAtFrame(2));
	EXPECT_EQ(2000, fps.TimeAtFrame(3));
	EXPECT_EQ(2001, fps.TimeAtFrame(4));
}

TEST(lagi_vfr, vfr_time_at_frame_start) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate({ 0, 1000, 1500, 2000, 2001, 2002, 2003 }));
	EXPECT_GE(0, fps.TimeAtFrame(0, START));
	EXPECT_RANGE(1, 1000, fps.TimeAtFrame(1, START));
	EXPECT_RANGE(1001, 1500, fps.TimeAtFrame(2, START));
	EXPECT_RANGE(1501, 2000, fps.TimeAtFrame(3, START));
	EXPECT_EQ(2001, fps.TimeAtFrame(4, START));
	EXPECT_EQ(2002, fps.TimeAtFrame(5, START));
	EXPECT_LE(2003, fps.TimeAtFrame(6, START));
}

TEST(lagi_vfr, vfr_time_at_frame_end) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate({ 0, 1000, 1500, 2000, 2001, 2002, 2003 }));
	EXPECT_RANGE(1, 1000, fps.TimeAtFrame(0, END));
	EXPECT_RANGE(1001, 1500, fps.TimeAtFrame(1, END));
	EXPECT_RANGE(1501, 2000, fps.TimeAtFrame(2, END));
	EXPECT_EQ(2001, fps.TimeAtFrame(3, END));
	EXPECT_EQ(2002, fps.TimeAtFrame(4, END));
	EXPECT_EQ(2003, fps.TimeAtFrame(5, END));
	EXPECT_LE(2004, fps.TimeAtFrame(6, END));
}

TEST(lagi_vfr, vfr_time_at_frame_outside_range) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate({ 0, 100, 200 }));
	EXPECT_GT(0, fps.TimeAtFrame(-1));
	EXPECT_EQ(0, fps.TimeAtFrame(0));
	EXPECT_EQ(100, fps.TimeAtFrame(1));
	EXPECT_EQ(200, fps.TimeAtFrame(2));
	EXPECT_LT(200, fps.TimeAtFrame(3));

	int prev = fps.TimeAtFrame(3);
	for (int i = 4; i < 10; i++) {
		EXPECT_LT(prev, fps.TimeAtFrame(i));
		prev = fps.TimeAtFrame(i);
	}
}

TEST(lagi_vfr, vfr_frame_at_time_exact) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate({ 0, 1000, 1500, 2000, 2001, 2002, 2003 }));
	EXPECT_GT(0, fps.FrameAtTime(-1));
	EXPECT_EQ(0, fps.FrameAtTime(0));
	EXPECT_EQ(0, fps.FrameAtTime(999));
	EXPECT_EQ(1, fps.FrameAtTime(1000));
	EXPECT_EQ(1, fps.FrameAtTime(1499));
	EXPECT_EQ(2, fps.FrameAtTime(1500));
	EXPECT_EQ(2, fps.FrameAtTime(1999));
	EXPECT_EQ(3, fps.FrameAtTime(2000));
	EXPECT_EQ(4, fps.FrameAtTime(2001));
	EXPECT_EQ(5, fps.FrameAtTime(2002));
	EXPECT_EQ(6, fps.FrameAtTime(2003));
	EXPECT_LE(6, fps.FrameAtTime(2004));
}
TEST(lagi_vfr, vfr_frame_at_time_start) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate({ 0, 1000, 1500, 2000, 2001, 2002, 2003 }));
	EXPECT_GE(0, fps.FrameAtTime(-1, START));
	EXPECT_EQ(0, fps.FrameAtTime(0, START));
	EXPECT_EQ(1, fps.FrameAtTime(1, START));
	EXPECT_EQ(1, fps.FrameAtTime(1000, START));
	EXPECT_EQ(2, fps.FrameAtTime(1001, START));
	EXPECT_EQ(2, fps.FrameAtTime(1500, START));
	EXPECT_EQ(3, fps.FrameAtTime(1501, START));
	EXPECT_EQ(3, fps.FrameAtTime(2000, START));
	EXPECT_EQ(4, fps.FrameAtTime(2001, START));
	EXPECT_EQ(5, fps.FrameAtTime(2002, START));
	EXPECT_EQ(6, fps.FrameAtTime(2003, START));
	EXPECT_LE(6, fps.FrameAtTime(2004, START));
}

bool validate_save(std::string const& goodFilename, std::string const& checkFilename, int v2Lines = -1, bool allowLonger = false) {
	std::ifstream good(goodFilename.c_str());
	std::ifstream check(checkFilename.c_str());

	EXPECT_TRUE(good.good());
	EXPECT_TRUE(check.good());

	std::string good_header;
	std::string check_header;

	std::getline(good, good_header);
	std::getline(check, check_header);

	// istream_iterator rather than line_reader because we never write comments
	// or empty lines in timecode files
	std::istream_iterator<double> good_iter(good);
	std::istream_iterator<double> check_iter(check);
	std::istream_iterator<double> end;

	int line = 0;
	for (; good_iter != end; ++good_iter, ++check_iter, ++line) {
		if (check_iter == end) return false;
		if (v2Lines < 0 || line < v2Lines) {
			if (*good_iter != *check_iter) return false;
		}
	}
	// v1 timecodes with the end of a range past the end of the video are valid,
	// and when saving those there will be too many timecodes in the v2 file
	if (!allowLonger && check_iter != end) return false;
	return true;
}

TEST(lagi_vfr, validate_save) {
	EXPECT_TRUE(validate_save("data/vfr/in/validate_base.txt", "data/vfr/in/validate_base.txt"));
	EXPECT_FALSE(validate_save("data/vfr/in/validate_base.txt", "data/vfr/in/validate_different.txt"));
	EXPECT_FALSE(validate_save("data/vfr/in/validate_base.txt", "data/vfr/in/validate_shorter.txt"));
	EXPECT_FALSE(validate_save("data/vfr/in/validate_base.txt", "data/vfr/in/validate_longer.txt"));
	EXPECT_TRUE(validate_save("data/vfr/in/validate_base.txt", "data/vfr/in/validate_longer.txt", -1, true));
}

TEST(lagi_vfr, save_vfr_nolen) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate({ 0, 100, 200 }));
	ASSERT_NO_THROW(fps.Save("data/vfr/out/v2_nolen.txt"));

	EXPECT_TRUE(validate_save("data/vfr/in/v2_nolen.txt", "data/vfr/out/v2_nolen.txt"));
}

TEST(lagi_vfr, save_vfr_len) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate({ 0, 100, 200 }));
	ASSERT_NO_THROW(fps.Save("data/vfr/out/v2_len_3_10.txt", 10));

	EXPECT_TRUE(validate_save("data/vfr/in/v2_len_3_10.txt", "data/vfr/out/v2_len_3_10.txt", 3));
}

TEST(lagi_vfr, load_v2) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate("data/vfr/in/v2_1fps.txt"));
	for (int i = 0; i < 30; i++) {
		EXPECT_EQ(i * 1000, fps.TimeAtFrame(i));
	}
}

TEST(lagi_vfr, load_v2_comments) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate("data/vfr/in/v2_comments.txt"));
	for (int i = 0; i < 30; i++) {
		EXPECT_EQ(i * 1000, fps.TimeAtFrame(i));
	}
}

TEST(lagi_vfr, load_v2_number_in_comment) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate("data/vfr/in/v2_number_in_comment.txt"));
	for (int i = 0; i < 30; i++) {
		EXPECT_EQ(i * 1000, fps.TimeAtFrame(i));
	}
}

TEST(lagi_vfr, load_v1_save_v2) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate("data/vfr/in/v1_mode5.txt"));
	EXPECT_NO_THROW(fps.Save("data/vfr/out/v2_mode5.txt"));

	EXPECT_TRUE(validate_save("data/vfr/in/v2_mode5.txt", "data/vfr/out/v2_mode5.txt", -1, true));
}

TEST(lagi_vfr, load_v1_save_v2_len) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate("data/vfr/in/v1_assume_30.txt"));
	ASSERT_NO_THROW(fps.Save("data/vfr/out/v2_100_frames_30_fps.txt", 100));
	EXPECT_TRUE(validate_save("data/vfr/in/v2_100_frames_30_fps.txt", "data/vfr/out/v2_100_frames_30_fps.txt"));
}

TEST(lagi_vfr, load_v1_save_v2_ovr) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate("data/vfr/in/v1_assume_30_with_override.txt"));
	ASSERT_NO_THROW(fps.Save("data/vfr/out/v2_100_frames_30_with_override.txt", 100));
	EXPECT_TRUE(validate_save("data/vfr/in/v2_100_frames_30_with_override.txt", "data/vfr/out/v2_100_frames_30_with_override.txt"));
}

TEST(lagi_vfr, nonzero_start_time) {
	Framerate fps;

	ASSERT_NO_THROW(fps = Framerate({ 10, 20, 30, 40, 50 }));
	EXPECT_EQ(0, fps.TimeAtFrame(0, EXACT));
	EXPECT_EQ(10, fps.TimeAtFrame(1, EXACT));
	EXPECT_EQ(20, fps.TimeAtFrame(2, EXACT));
	EXPECT_EQ(30, fps.TimeAtFrame(3, EXACT));
	EXPECT_EQ(40, fps.TimeAtFrame(4, EXACT));

	ASSERT_NO_THROW(fps = Framerate({ -10, 20, 30, 40, 50 }));
	EXPECT_EQ(0, fps.TimeAtFrame(0, EXACT));
	EXPECT_EQ(30, fps.TimeAtFrame(1, EXACT));
	EXPECT_EQ(40, fps.TimeAtFrame(2, EXACT));
	EXPECT_EQ(50, fps.TimeAtFrame(3, EXACT));
	EXPECT_EQ(60, fps.TimeAtFrame(4, EXACT));
}

TEST(lagi_vfr, rational_timebase) {
	Framerate fps;

	ASSERT_NO_THROW(fps = Framerate(30000, 1001));
	for (int i = 0; i < 100000; ++i) {
		EXPECT_EQ(i * 1001, fps.TimeAtFrame(i * 30, EXACT));
		EXPECT_EQ(i * 30, fps.FrameAtTime(i * 1001, EXACT));
	}

	ASSERT_NO_THROW(fps = Framerate(24000, 1001));
	for (int i = 0; i < 100000; ++i) {
		EXPECT_EQ(i * 1001, fps.TimeAtFrame(i * 24, EXACT));
		EXPECT_EQ(i * 24, fps.FrameAtTime(i * 1001, EXACT));
	}
}

TEST(lagi_vfr, no_intermediate_overflow) {
	Framerate fps;

	ASSERT_NO_THROW(fps = Framerate(1.0));
	int last_frame = INT_MAX / 1000;
	EXPECT_EQ(last_frame * 1000, fps.TimeAtFrame(last_frame, EXACT));
	EXPECT_EQ(last_frame, fps.FrameAtTime(last_frame * 1000, EXACT));
}

TEST(lagi_vfr, duplicate_timestamps) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate({ 0, 0, 1, 2, 2, 3 }));

	EXPECT_EQ(1, fps.FrameAtTime(0, EXACT));
	EXPECT_EQ(2, fps.FrameAtTime(1, EXACT));
	EXPECT_EQ(4, fps.FrameAtTime(2, EXACT));
	EXPECT_EQ(5, fps.FrameAtTime(3, EXACT));

	EXPECT_EQ(0, fps.TimeAtFrame(0, EXACT));
	EXPECT_EQ(0, fps.TimeAtFrame(1, EXACT));
	EXPECT_EQ(1, fps.TimeAtFrame(2, EXACT));
	EXPECT_EQ(2, fps.TimeAtFrame(3, EXACT));
	EXPECT_EQ(2, fps.TimeAtFrame(4, EXACT));
	EXPECT_EQ(3, fps.TimeAtFrame(5, EXACT));

	ASSERT_NO_THROW(fps = Framerate({ 0, 100, 100, 200, 300 }));

	EXPECT_EQ(0, fps.FrameAtTime(0, EXACT));
	EXPECT_EQ(0, fps.FrameAtTime(99, EXACT));
	EXPECT_EQ(2, fps.FrameAtTime(100, EXACT));
	EXPECT_EQ(2, fps.FrameAtTime(199, EXACT));
	EXPECT_EQ(3, fps.FrameAtTime(200, EXACT));
}

#define EXPECT_SMPTE(eh, em, es, ef) \
	EXPECT_EQ(eh, h); \
	EXPECT_EQ(em, m); \
	EXPECT_EQ(es, s); \
	EXPECT_EQ(ef, f)

TEST(lagi_vfr, to_smpte_ntsc) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(30000, 1001));

	EXPECT_TRUE(fps.NeedsDropFrames());

	int h = -1, m = -1, s = -1, f = -1;

	ASSERT_NO_THROW(fps.SmpteAtFrame(0, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 0, 0, 0);

	ASSERT_NO_THROW(fps.SmpteAtFrame(1, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 0, 0, 1);

	ASSERT_NO_THROW(fps.SmpteAtFrame(29, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 0, 0, 29);

	ASSERT_NO_THROW(fps.SmpteAtFrame(30, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 0, 1, 0);

	ASSERT_NO_THROW(fps.SmpteAtFrame(1799, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 0, 59, 29);

	ASSERT_NO_THROW(fps.SmpteAtFrame(1800, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 1, 0, 2);

	ASSERT_NO_THROW(fps.SmpteAtFrame(3597, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 1, 59, 29);

	ASSERT_NO_THROW(fps.SmpteAtFrame(3598, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 2, 0, 2);

	ASSERT_NO_THROW(fps.SmpteAtFrame(5396, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 3, 0, 2);

	ASSERT_NO_THROW(fps.SmpteAtFrame(7194, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 4, 0, 2);

	ASSERT_NO_THROW(fps.SmpteAtFrame(107892, &h, &m, &s, &f));
	EXPECT_SMPTE(1, 0, 0, 0);

	for (int i = 0; i < 60 * 60 * 10; ++i) {
		ASSERT_NO_THROW(fps.SmpteAtTime(i * 1000, &h, &m, &s, &f));
		ASSERT_NEAR(i, h * 3600 + m * 60 + s, 1);
	}
}

TEST(lagi_vfr, to_smpte_double_ntsc) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(60000, 1001));

	EXPECT_TRUE(fps.NeedsDropFrames());

	int h = -1, m = -1, s = -1, f = -1;

	ASSERT_NO_THROW(fps.SmpteAtFrame(0, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 0, 0, 0);

	ASSERT_NO_THROW(fps.SmpteAtFrame(1, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 0, 0, 1);

	ASSERT_NO_THROW(fps.SmpteAtFrame(59, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 0, 0, 59);

	ASSERT_NO_THROW(fps.SmpteAtFrame(60, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 0, 1, 0);

	ASSERT_NO_THROW(fps.SmpteAtFrame(3599, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 0, 59, 59);

	ASSERT_NO_THROW(fps.SmpteAtFrame(3600, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 1, 0, 4);

	ASSERT_NO_THROW(fps.SmpteAtFrame(7195, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 1, 59, 59);

	ASSERT_NO_THROW(fps.SmpteAtFrame(7196, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 2, 0, 4);

	ASSERT_NO_THROW(fps.SmpteAtFrame(215784, &h, &m, &s, &f));
	EXPECT_SMPTE(1, 0, 0, 0);

	for (int i = 0; i < 60 * 60 * 10; ++i) {
		ASSERT_NO_THROW(fps.SmpteAtTime(i * 1000, &h, &m, &s, &f));
		ASSERT_NEAR(i, h * 3600 + m * 60 + s, 1);
	}
}

TEST(lagi_vfr, to_smpte_pal) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(25, 1));

	EXPECT_FALSE(fps.NeedsDropFrames());

	int h = -1, m = -1, s = -1, f = -1;

	ASSERT_NO_THROW(fps.SmpteAtFrame(0, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 0, 0, 0);

	ASSERT_NO_THROW(fps.SmpteAtFrame(1, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 0, 0, 1);

	ASSERT_NO_THROW(fps.SmpteAtFrame(24, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 0, 0, 24);

	ASSERT_NO_THROW(fps.SmpteAtFrame(25, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 0, 1, 0);

	ASSERT_NO_THROW(fps.SmpteAtFrame(1499, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 0, 59, 24);

	ASSERT_NO_THROW(fps.SmpteAtFrame(1500, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 1, 0, 0);

	ASSERT_NO_THROW(fps.SmpteAtFrame(25 * 60 * 60, &h, &m, &s, &f));
	EXPECT_SMPTE(1, 0, 0, 0);

	for (int i = 0; i < 60 * 60 * 10; ++i) {
		ASSERT_NO_THROW(fps.SmpteAtTime(i * 1000, &h, &m, &s, &f));
		ASSERT_EQ(i, h * 3600 + m * 60 + s);
	}
}

// this test is different from the above due to that the exact frames which are
// skipped are undefined, so instead it tests that the error never exceeds the
// limit
TEST(lagi_vfr, to_smpte_decimated) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(24000, 1001));

	EXPECT_TRUE(fps.NeedsDropFrames());

	int h = -1, m = -1, s = -1, f = -1;

	ASSERT_NO_THROW(fps.SmpteAtFrame(0, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 0, 0, 0);

	ASSERT_NO_THROW(fps.SmpteAtFrame(1, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 0, 0, 1);

	for (int frame = 0; frame < 100000; ++frame) {
		ASSERT_NO_THROW(fps.SmpteAtFrame(frame, &h, &m, &s, &f));
		int expected_time = fps.TimeAtFrame(frame);
		int real_time = int((h * 3600 + m * 60 + s + f / 24.0) * 1000.0);
		ASSERT_NEAR(expected_time, real_time, 600.0 / fps.FPS());
	}
}

TEST(lagi_vfr, to_smpte_manydrop) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(24, 11));

	EXPECT_TRUE(fps.NeedsDropFrames());

	int h = -1, m = -1, s = -1, f = -1;

	ASSERT_NO_THROW(fps.SmpteAtFrame(0, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 0, 0, 0);

	ASSERT_NO_THROW(fps.SmpteAtFrame(1, &h, &m, &s, &f));
	EXPECT_SMPTE(0, 0, 0, 1);

	for (int frame = 0; frame < 1000; ++frame) {
		ASSERT_NO_THROW(fps.SmpteAtFrame(frame, &h, &m, &s, &f));
		int expected_time = fps.TimeAtFrame(frame);
		int real_time = int((h * 3600 + m * 60 + s + f / 3.0) * 1000.0);
		ASSERT_NEAR(expected_time, real_time, 600.0 / fps.FPS());
	}
}

TEST(lagi_vfr, from_smpte_ntsc) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(30000, 1001));

	EXPECT_EQ(0, fps.FrameAtSmpte(0, 0, 0, 0));
	EXPECT_EQ(1, fps.FrameAtSmpte(0, 0, 0, 1));
	EXPECT_EQ(29, fps.FrameAtSmpte(0, 0, 0, 29));
	EXPECT_EQ(30, fps.FrameAtSmpte(0, 0, 1, 0));
	EXPECT_EQ(1799, fps.FrameAtSmpte(0, 0, 59, 29));
	EXPECT_EQ(1800, fps.FrameAtSmpte(0, 1, 0, 0));
	EXPECT_EQ(1800, fps.FrameAtSmpte(0, 1, 0, 1));
	EXPECT_EQ(1800, fps.FrameAtSmpte(0, 1, 0, 2));
	EXPECT_EQ(3597, fps.FrameAtSmpte(0, 1, 59, 29));
	EXPECT_EQ(3598, fps.FrameAtSmpte(0, 2, 0, 0));
	EXPECT_EQ(3598, fps.FrameAtSmpte(0, 2, 0, 1));
	EXPECT_EQ(3598, fps.FrameAtSmpte(0, 2, 0, 2));
	EXPECT_EQ(5396, fps.FrameAtSmpte(0, 3, 0, 2));
	EXPECT_EQ(7194, fps.FrameAtSmpte(0, 4, 0, 2));
	EXPECT_EQ(107892, fps.FrameAtSmpte(1, 0, 0, 0));
}

TEST(lagi_vfr, from_smpte_double_ntsc) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(60000, 1001));

	EXPECT_TRUE(fps.NeedsDropFrames());

	EXPECT_EQ(0, fps.FrameAtSmpte(0, 0, 0, 0));
	EXPECT_EQ(1, fps.FrameAtSmpte(0, 0, 0, 1));
	EXPECT_EQ(59, fps.FrameAtSmpte(0, 0, 0, 59));
	EXPECT_EQ(60, fps.FrameAtSmpte(0, 0, 1, 0));
	EXPECT_EQ(3599, fps.FrameAtSmpte(0, 0, 59, 59));
	EXPECT_EQ(3600, fps.FrameAtSmpte(0, 1, 0, 4));
	EXPECT_EQ(7195, fps.FrameAtSmpte(0, 1, 59, 59));
	EXPECT_EQ(7196, fps.FrameAtSmpte(0, 2, 0, 4));
	EXPECT_EQ(10792, fps.FrameAtSmpte(0, 3, 0, 0));
	EXPECT_EQ(10792, fps.FrameAtSmpte(0, 3, 0, 1));
	EXPECT_EQ(10792, fps.FrameAtSmpte(0, 3, 0, 2));
	EXPECT_EQ(10792, fps.FrameAtSmpte(0, 3, 0, 3));
	EXPECT_EQ(10792, fps.FrameAtSmpte(0, 3, 0, 4));
	EXPECT_EQ(10793, fps.FrameAtSmpte(0, 3, 0, 5));
	EXPECT_EQ(215784, fps.FrameAtSmpte(1, 0, 0, 0));
}

TEST(lagi_vfr, from_smpte_pal) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(25, 1));

	EXPECT_FALSE(fps.NeedsDropFrames());

	EXPECT_EQ(0, fps.FrameAtSmpte(0, 0, 0, 0));
	EXPECT_EQ(1, fps.FrameAtSmpte(0, 0, 0, 1));
	EXPECT_EQ(24, fps.FrameAtSmpte(0, 0, 0, 24));
	EXPECT_EQ(25, fps.FrameAtSmpte(0, 0, 1, 0));
	EXPECT_EQ(1499, fps.FrameAtSmpte(0, 0, 59, 24));
	EXPECT_EQ(1500, fps.FrameAtSmpte(0, 1, 0, 0));
	EXPECT_EQ(25 * 60 * 60, fps.FrameAtSmpte(1, 0, 0, 0));
}

TEST(lagi_vfr, roundtrip_smpte_ntsc) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(30000, 1001));

	int h = -1, m = -1, s = -1, f = -1;

	for (int i = 0; i < 100000; ++i) {
		ASSERT_NO_THROW(fps.SmpteAtFrame(i, &h, &m, &s, &f));
		ASSERT_EQ(i, fps.FrameAtSmpte(h, m, s, f));
	}
}

TEST(lagi_vfr, roundtrip_smpte_pal) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(25, 1));

	int h = -1, m = -1, s = -1, f = -1;

	for (int i = 0; i < 100000; ++i) {
		ASSERT_NO_THROW(fps.SmpteAtFrame(i, &h, &m, &s, &f));
		ASSERT_EQ(i, fps.FrameAtSmpte(h, m, s, f));
	}
}

TEST(lagi_vfr, roundtrip_smpte_manydrop) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(20, 11));

	int h = -1, m = -1, s = -1, f = -1;

	for (int i = 0; i < 10000; ++i) {
		ASSERT_NO_THROW(fps.SmpteAtFrame(i, &h, &m, &s, &f));
		ASSERT_EQ(i, fps.FrameAtSmpte(h, m, s, f));
	}
}

TEST(lagi_vfr, roundtrip_smpte_decimated) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(24000, 1001));

	int h = -1, m = -1, s = -1, f = -1;

	for (int i = 0; i < 100000; ++i) {
		ASSERT_NO_THROW(fps.SmpteAtFrame(i, &h, &m, &s, &f));
		ASSERT_EQ(i, fps.FrameAtSmpte(h, m, s, f));
	}
}

TEST(lagi_vfr, to_smpte_ntsc_nodrop) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(30000, 1001, false));

	int h = -1, m = -1, s = -1, f = -1;

	for (int i = 0; i < 100000; ++i) {
		ASSERT_NO_THROW(fps.SmpteAtFrame(i, &h, &m, &s, &f));
		ASSERT_EQ(i, h * 60 * 60 * 30 + m * 60 * 30 + s * 30 + f);
	}
}

TEST(lagi_vfr, from_smpte_ntsc_nodrop) {
	Framerate fps;
	ASSERT_NO_THROW(fps = Framerate(30000, 1001, false));

	int h = 0, m = 0, s = 0, f = 0;

	int i = 0;
	while (h < 10) {
		if (f >= 30) {
			f = 0;
			++s;
		}

		if (s >= 60) {
			s = 0;
			++m;
		}

		if (m >= 60) {
			m = 0;
			++h;
		}

		ASSERT_EQ(i, fps.FrameAtSmpte(h, m, s, f));
		++i;
		++f;
	}
}
