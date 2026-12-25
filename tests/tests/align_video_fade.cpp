#include <main.h>

#include "../../src/align_video_fade.h"
#include "../../src/video_analysis/visibility.h"
#include "../../src/ass/structured_edit.h"

#include <libaegisub/option.h>
#include <libaegisub/option_value.h>
#include <libaegisub/vfr.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

TEST(align_video_fade, reject_mixed_cut_in_both_directions) {
	using namespace aegisub::video_analysis;
	for (int absent : {5, 8}) {
		for (int direction : {-1, 1}) {
			std::vector<FadeObservation> samples;
			for (int i = 0; i < 2 * absent; ++i) {
				int frame = 20 + direction * i;
				samples.push_back({.ms = static_cast<double>(direction * (frame - 20) * 40), .level = i < absent ? 0. : i == absent ? .5 : 1.});
			}
			EXPECT_EQ(-1, FitRamp(samples, 4).visible);
			std::vector<double> visibility;
			visibility.reserve(samples.size());
			for (auto const& sample : samples) visibility.push_back(sample.level);
			EXPECT_FALSE(aegisub::video_analysis::FitVisibilityCurve(visibility, 4).detected);
		}
	}
}

TEST(align_video_fade, short_weighted_ramps_match_direct_huber_search) {
	using namespace aegisub::video_analysis;
	for (int zero = 1; zero <= 5; ++zero) {
		for (int length = 4; length <= 10; ++length) {
			int full = zero + length;
			std::vector<FadeObservation> samples;
			for (int i = 0; i < full + 4; ++i) {
				double level = std::clamp((i - zero) / static_cast<double>(length), 0., 1.);
				samples.push_back({.ms = 40. * i, .level = level + (i % 3 - 1) * .005, .weight = i == zero + 2 ? 0. : 1.});
			}
			double best = std::numeric_limits<double>::infinity();
			int begin = -1, end = -1;
			for (int a = 0; a < full; ++a) {
				for (int b = a + 1; b <= full; ++b) {
					double loss = 0;
					for (auto sample : samples) {
						double y = std::clamp((sample.ms / 40 - a) / (b - a), 0., 1.);
						double error = std::abs(sample.level - y);
						loss += sample.weight * (error <= .1 ? error * error : .2 * error - .01);
					}
					if (loss < best) {
						best = loss;
						begin = a;
						end = b;
					}
				}
			}
			auto fit = FitRamp(samples, 4);
			EXPECT_EQ(begin, fit.zero);
			EXPECT_EQ(end, fit.full);
		}
	}
}

TEST(align_video_fade, recover_vfr_ramp_with_one_missing_observation) {
	using namespace aegisub::video_analysis;
	std::vector<FadeObservation> samples;
	for (int ms : {0, 35, 80, 100, 143, 190, 330, 350, 432, 500, 540, 580, 620})
		samples.push_back({.ms = static_cast<double>(ms), .level = std::clamp((ms - 100) / 400., 0., 1.)});
	for (int gap : {-1, 6}) {
		if (gap >= 0) samples[gap] = {.ms = 330, .level = 0, .weight = 0};
		auto fit = FitRamp(samples, 4);
		EXPECT_EQ(3, fit.zero);
		EXPECT_EQ(4, fit.visible);
		EXPECT_EQ(9, fit.full);
	}
	for (auto& sample : samples) sample.weight = 0;
	EXPECT_EQ(-1, FitRamp(samples, 4).visible);
}

namespace {

bool Contains(std::string const& text, std::string const& value) {
	return text.find(value) != std::string::npos;
}

} // namespace

TEST(align_video_fade, fits_a_gradual_visibility_ramp) {
	std::array<double, 14> samples = {
		0.00, 0.01, 0.00, 0.02,
		0.12, 0.30, 0.52, 0.73, 0.91, 1.00,
		1.00, 0.99, 1.01, 1.00
	};

	auto const fit = aegisub::video_analysis::FitVisibilityCurve(samples, 4);
	ASSERT_TRUE(fit.detected);
	EXPECT_GE(fit.outer_index, 2);
	EXPECT_LE(fit.outer_index, 5);
	EXPECT_GE(fit.inner_index, 7);
	EXPECT_LE(fit.inner_index, 10);
	EXPECT_GT(fit.confidence, 0.2);
}

TEST(align_video_fade, reports_first_visible_frame_and_confirmed_plateau) {
	std::array<double, 27> samples = {
		0.00, 0.00, 0.00, 0.00,
		0.05, 0.10, 0.15, 0.20, 0.25, 0.30, 0.35, 0.40, 0.45,
		0.50, 0.55, 0.60, 0.65, 0.70, 0.75, 0.80, 0.85, 0.90, 0.95,
		1.00, 1.00, 1.00, 1.00
	};

	auto const fit = aegisub::video_analysis::FitVisibilityCurve(samples, 4);
	ASSERT_TRUE(fit.detected);
	EXPECT_EQ(4, fit.outer_index);
	EXPECT_EQ(23, fit.inner_index);
}

TEST(align_video_fade, fits_a_thirty_frame_fade_independently_of_transparent_padding) {
	constexpr int fade_frames = 30;
	constexpr int plateau_samples = 4;
	for (int padding : {4, 24}) {
		SCOPED_TRACE(padding);
		std::vector<double> samples(padding, 0.0);
		for (int frame = 1; frame < fade_frames; ++frame)
			samples.push_back(static_cast<double>(frame) / fade_frames);
		samples.insert(samples.end(), plateau_samples, 1.0);

		// Transparent lead-in length must not change whether the same ramp
		// is recognized or move either boundary relative to its own samples.
		auto const fit = aegisub::video_analysis::FitVisibilityCurve(samples, plateau_samples);
		EXPECT_TRUE(fit.detected);
		EXPECT_EQ(padding, fit.outer_index);
		EXPECT_EQ(padding + fade_frames - 1, fit.inner_index);

		// Keep the same observation count and plateau, but replace the ramp
		// with transparency. A long observation window alone is not a fade.
		std::fill(samples.begin(), samples.end() - plateau_samples, 0.0);
		auto const hard_cut = aegisub::video_analysis::FitVisibilityCurve(samples, plateau_samples);
		EXPECT_FALSE(hard_cut.detected);
	}
}

TEST(align_video_fade, keeps_a_faint_tail_before_the_fitted_onset_without_following_earlier_edges) {
	// Rounded visibility measurements from a compressed fade place the fitted
	// zero point at index 5, although index 4 is already persistently visible.
	std::array<double, 38> const ramp = {
		0.0, 0.0, 0.0, 0.0, 0.0235163, 0.0475992, 0.0724951, 0.108740,
		0.135616, 0.170366, 0.192825, 0.227594, 0.263102, 0.288894,
		0.306876, 0.346978, 0.374082, 0.406510, 0.442202, 0.473199,
		0.505204, 0.537107, 0.567875, 0.600505, 0.638760, 0.674550,
		0.707517, 0.744465, 0.778445, 0.812005, 0.851473, 0.880566,
		0.920157, 0.956269, 0.999215, 0.998403, 0.998504, 0.999228};
	for (int padding : {0, 12}) {
		SCOPED_TRACE(padding);
		std::vector<double> samples(padding, 0.0);
		if (padding) {
			// A short background edge is brighter than the faint tail but
			// separated from the actual fade by transparent frames.
			samples[4] = 0.30;
			samples[5] = 0.35;
		}
		samples.insert(samples.end(), ramp.begin(), ramp.end());

		auto const fit = aegisub::video_analysis::FitVisibilityCurve(samples, 4);
		ASSERT_TRUE(fit.detected);
		EXPECT_EQ(padding + 4, fit.outer_index);
		EXPECT_EQ(padding + 34, fit.inner_index);
	}
}

TEST(align_video_fade, does_not_extend_across_a_gap_to_an_isolated_background_edge) {
	std::vector<double> samples(4, 0.0);
	samples[2] = 0.02;
	for (int frame = 1; frame < 30; ++frame)
		samples.push_back(static_cast<double>(frame) / 30);
	samples.insert(samples.end(), 4, 1.0);

	// The isolated edge and the first ramp sample are two frames apart.
	// Reusing the forward persistence check for lookback would join them.
	auto const fit = aegisub::video_analysis::FitVisibilityCurve(samples, 4);
	ASSERT_TRUE(fit.detected);
	EXPECT_EQ(4, fit.outer_index);
	EXPECT_EQ(33, fit.inner_index);
}

TEST(align_video_fade, bounds_faint_tail_lookback_to_two_samples_before_the_fitted_onset) {
	for (int faint_samples : {3, 4}) {
		SCOPED_TRACE(faint_samples);
		std::vector<double> samples(4, 0.0);
		for (int frame = 0; frame < faint_samples; ++frame)
			samples.push_back(0.012 + 0.005 * frame);
		for (int frame = 1; frame < 30; ++frame)
			samples.push_back(static_cast<double>(frame) / 30);
		samples.insert(samples.end(), 4, 1.0);

		auto const fit = aegisub::video_analysis::FitVisibilityCurve(samples, 4);
		ASSERT_TRUE(fit.detected);
		EXPECT_EQ(faint_samples + 1, fit.outer_index);
		EXPECT_EQ(faint_samples + 33, fit.inner_index);
	}
}

TEST(align_video_fade, preserves_fade_boundaries_across_the_power_cache_limit) {
	for (int fade_frames : {239, 240, 241}) {
		SCOPED_TRACE(fade_frames);
		std::vector<double> samples(4, 0.0);
		for (int frame = 1; frame < fade_frames; ++frame)
			samples.push_back(static_cast<double>(frame) / fade_frames);
		samples.insert(samples.end(), 4, 1.0);

		// The third ramp sample first exceeds 1% visibility. Its position
		// and the confirmed plateau must survive the uncached long-ramp path.
		auto const fit = aegisub::video_analysis::FitVisibilityCurve(samples, 4);
		ASSERT_TRUE(fit.detected);
		EXPECT_EQ(6, fit.outer_index);
		EXPECT_EQ(fade_frames + 3, fit.inner_index);
	}
}

TEST(align_video_fade, confirms_the_first_frame_matching_a_full_platform) {
	std::array<double, 8> samples = {
		0.95, 0.97, 0.98, 0.99, 1.00, 1.00, 1.00, 1.00
	};
	std::array<double, 4> platform = { 1.00, 1.00, 1.00, 1.00 };

	EXPECT_EQ(
		4,
		aegisub::video_analysis::FindConfirmedPlateauStart(samples, platform, 4));
}

TEST(align_video_fade, derives_plateau_tolerance_from_temporal_noise) {
	std::array<double, 8> samples = {
		0.90, 0.94, 0.96, 0.98, 1.01, 0.99, 1.02, 0.98
	};
	std::array<double, 4> platform = { 1.01, 0.99, 1.02, 0.98 };

	EXPECT_EQ(
		2,
		aegisub::video_analysis::FindConfirmedPlateauStart(samples, platform, 4));
}

TEST(align_video_fade, rejects_a_hard_cut) {
	std::array<double, 12> samples = {
		0.00, 0.01, 0.00, 0.01, 0.00, 0.00,
		1.00, 1.00, 1.00, 1.00, 1.00, 1.00
	};

	auto const fit = aegisub::video_analysis::FitVisibilityCurve(samples, 4);
	EXPECT_FALSE(fit.detected);
}

TEST(align_video_fade, projects_fade_controls_to_exact_frame_samples) {
	auto const timecodes = agi::vfr::Framerate(24000, 1001);
	int const first_visible = 6;
	int const first_full = 25;
	int const last_full = 45;
	int const last_visible = 64;

	auto const timing = aegisub::align_video_fade::BuildAssFadeTiming(
		timecodes,
		first_visible,
		last_visible,
		first_full,
		last_full,
		true,
		true);

	int const first_sample_ms = timecodes.TimeAtFrame(first_visible, agi::vfr::EXACT);
	int const first_full_sample_ms = timecodes.TimeAtFrame(first_full, agi::vfr::EXACT);
	int const last_full_sample_ms = timecodes.TimeAtFrame(last_full, agi::vfr::EXACT);
	int const last_sample_ms = timecodes.TimeAtFrame(last_visible, agi::vfr::EXACT);
	int const duration_ms = timing.end_ms - timing.start_ms;

	EXPECT_LT(timing.start_ms, first_sample_ms);
	EXPECT_GT(first_sample_ms - timing.start_ms, 0);
	EXPECT_EQ(first_full_sample_ms - timing.start_ms, timing.fade_in_ms);
	EXPECT_EQ(last_full_sample_ms - timing.start_ms, duration_ms - timing.fade_out_ms);
	EXPECT_LT(last_sample_ms, timing.end_ms);
	EXPECT_GT(timing.end_ms - last_sample_ms, 0);
}

TEST(align_video_fade, rejects_unrepresentable_event_and_sample_times) {
	agi::vfr::Framerate const timecodes(25, 1);
	EXPECT_THROW(aegisub::align_video_fade::BuildAssFadeTiming(
					 timecodes, 53687092, 53687092, 0, 0, false, false),
				 std::overflow_error);
	EXPECT_THROW(aegisub::align_video_fade::BuildAssFadeTiming(
					 timecodes, 53687090, 53687091, 0, 0, false, false),
				 std::overflow_error);
	EXPECT_THROW(aegisub::align_video_fade::BuildAssFadeTiming(
					 timecodes, 0, 10, 53687092, 0, true, false),
				 std::overflow_error);
	EXPECT_THROW(aegisub::align_video_fade::BuildAssFadeTiming(
					 timecodes, 0, 10, 0, -53687092, false, true),
				 std::overflow_error);
}

TEST(align_video_fade, rejects_unrepresentable_duration_with_representable_endpoints) {
	agi::vfr::Framerate const timecodes(1, 1);
	EXPECT_THROW(aegisub::align_video_fade::BuildAssFadeTiming(
					 timecodes, 0, 2147483, 0, 0, false, false),
				 std::overflow_error);
}

TEST(align_video_fade, clamps_fade_differences_before_narrowing) {
	agi::vfr::Framerate const timecodes(1, 1);
	auto const fade_in = aegisub::align_video_fade::BuildAssFadeTiming(
		timecodes, -1, 0, 2147483, 0, true, false);
	EXPECT_EQ(-1500, fade_in.start_ms);
	EXPECT_EQ(500, fade_in.end_ms);
	EXPECT_EQ(2000, fade_in.fade_in_ms);
	EXPECT_EQ(0, fade_in.fade_out_ms);

	auto const fade_out = aegisub::align_video_fade::BuildAssFadeTiming(
		timecodes, 0, 1, 0, -2147483, false, true);
	EXPECT_EQ(-500, fade_out.start_ms);
	EXPECT_EQ(1500, fade_out.end_ms);
	EXPECT_EQ(0, fade_out.fade_in_ms);
	EXPECT_EQ(2000, fade_out.fade_out_ms);
}

TEST(align_video_fade, accepts_end_when_next_exact_time_exceeds_int) {
	agi::vfr::Framerate const timecodes(1, 1);
	auto const timing = aegisub::align_video_fade::BuildAssFadeTiming(
		timecodes, 2147482, 2147483, 2147482, 2147483, true, true);
	EXPECT_EQ(2147481500, timing.start_ms);
	EXPECT_EQ(2147483500, timing.end_ms);
	EXPECT_EQ(500, timing.fade_in_ms);
	EXPECT_EQ(500, timing.fade_out_ms);
}

TEST(align_video_fade, rejects_end_past_last_representable_frame_index) {
	agi::vfr::Framerate const timecodes(1000, 1);
	constexpr int last = std::numeric_limits<int>::max();
	EXPECT_THROW(aegisub::align_video_fade::BuildAssFadeTiming(
					 timecodes, last - 3, last, last - 1, last, true, true),
				 std::overflow_error);
}

TEST(align_video_fade, rounds_absolute_fade_control_points_to_centiseconds) {
	auto const timing = RoundAssFadeTimingToCentiseconds({.start_ms = 101, .end_ms = 202, .fade_in_ms = 24, .fade_out_ms = 26});

	// S/P/Q/E are 101/125/176/202 ms and round to 100/130/180/200 ms.
	EXPECT_EQ(100, timing.start_ms);
	EXPECT_EQ(200, timing.end_ms);
	EXPECT_EQ(30, timing.fade_in_ms);
	EXPECT_EQ(20, timing.fade_out_ms);
}

TEST(align_video_fade, rounds_half_centisecond_ties_toward_later_time) {
	auto const timing = RoundAssFadeTimingToCentiseconds({.start_ms = 105, .end_ms = 205, .fade_in_ms = 20, .fade_out_ms = 20});

	EXPECT_EQ(110, timing.start_ms);
	EXPECT_EQ(210, timing.end_ms);
	EXPECT_EQ(20, timing.fade_in_ms);
	EXPECT_EQ(20, timing.fade_out_ms);
}

TEST(align_video_fade, rounds_values_on_each_side_of_half_centisecond) {
	auto const before = RoundAssFadeTimingToCentiseconds({.start_ms = 0, .end_ms = 1000, .fade_in_ms = 24, .fade_out_ms = 0});
	auto const tie = RoundAssFadeTimingToCentiseconds({.start_ms = 0, .end_ms = 1000, .fade_in_ms = 25, .fade_out_ms = 0});
	auto const after = RoundAssFadeTimingToCentiseconds({.start_ms = 0, .end_ms = 1000, .fade_in_ms = 26, .fade_out_ms = 0});

	EXPECT_EQ(20, before.fade_in_ms);
	EXPECT_EQ(30, tie.fade_in_ms);
	EXPECT_EQ(30, after.fade_in_ms);
}

TEST(align_video_fade, normalizes_invalid_timing_before_rounding) {
	auto const timing = RoundAssFadeTimingToCentiseconds({.start_ms = -7, .end_ms = 34, .fade_in_ms = -3, .fade_out_ms = 100});

	EXPECT_EQ(0, timing.start_ms);
	EXPECT_EQ(30, timing.end_ms);
	EXPECT_EQ(0, timing.fade_in_ms);
	EXPECT_EQ(30, timing.fade_out_ms);
}

TEST(align_video_fade, preserves_order_when_fades_would_overlap) {
	auto const timing = RoundAssFadeTimingToCentiseconds({.start_ms = 100, .end_ms = 149, .fade_in_ms = 40, .fade_out_ms = 40});

	EXPECT_EQ(100, timing.start_ms);
	EXPECT_EQ(150, timing.end_ms);
	EXPECT_EQ(40, timing.fade_in_ms);
	EXPECT_EQ(10, timing.fade_out_ms);
	EXPECT_LE(timing.fade_in_ms + timing.fade_out_ms, timing.end_ms - timing.start_ms);
}

namespace {
namespace ass = aegisub::ass;
ass::AssFadeUpdate ApplyFade(std::string const& text, int duration, int in, int out) {
	auto tree = ass::ParseDialogueText(text);
	return ass::PreviewFullFade({.source = tree, .duration = duration, .leading_alpha = true}, {}, tree, in, out);
}
std::string StripFade(std::string const& text) {
	auto tree = ass::ParseDialogueText(text);
	return ass::PreviewRemoveFade({.source = tree, .duration = 1000, .leading_alpha = true}, {}, tree)->Source();
}
}

TEST(align_video_fade, alpha_animation_uses_the_rendered_hex_prefix) {
	auto const update = ApplyFade(
		R"({\alpha&HFF&\t(0,400,\alpha&h80&)}X)", 1000, 200, 0);
	EXPECT_EQ(R"({\alpha&HFF&\t(0,200,\alpha&H00&)}X)", update.text);
}

TEST(align_video_fade, preserves_leading_comment_and_empty_block) {
	auto update = ApplyFade(R"({note}{}{\fad(1,2)\fad(1,2)\i1}X)", 1000, 200, 300);
	EXPECT_EQ(R"({\fad(200,300)}{note}{}{\i1}X)", update.text);
}

TEST(align_video_fade, removal_preserves_comment_after_closed_argument_list) {
	EXPECT_EQ(R"({ note\i1}X)", StripFade(R"({\fad(10,20) note\i1}X)"));
	EXPECT_EQ(R"({  \i1}X)", StripFade(R"({\t(0,100,\alpha&H40&)  \i1}X)"));
}

TEST(align_video_fade, replaces_only_fade_source_ranges) {
	auto const *const text = R"({\fn Test \fad(10,20)\move(1, 2,3,4)}X{\i1\fad(2,3)}Y{}Z)";
	auto const update = ApplyFade(text, 1000, 200, 300);
	EXPECT_EQ(R"({\fad(200,300)\fn Test \move(1, 2,3,4)}X{\i1}Y{}Z)", update.text);
	EXPECT_EQ(R"({\fn Test \move(1, 2,3,4)}X{\i1}Y{}Z)", StripFade(text));
}

TEST(align_video_fade, strips_only_overall_alpha_from_a_mixed_transform) {
	auto const *const text = R"({\alpha&HFF&\t(0, 400,\alpha&H40&\bord02)\t(500, 900,\alpha&HFF&)}X{\1a&H80&}Y)";
	EXPECT_EQ(R"({\t(0, 400,\bord02)}X{\1a&H80&}Y)", StripFade(text));
	auto const update = ApplyFade(text, 1000, 200, 0);
	EXPECT_EQ(R"({\alpha&HFF&\t(0,200,\alpha&H40&)\t(0, 400,\bord02)}X{\1a&H80&}Y)", update.text);
}

TEST(align_video_fade, later_alpha_animation_protects_both_blocks_when_stripping_fad) {
	auto const *const text = R"({\fad(30,40)\t(0, 100,\alpha&H80&)}X{\t(50, 300,\alpha&HFF&)}Y)";
	EXPECT_EQ(R"({\t(0, 100,\alpha&H80&)}X{\t(50, 300,\alpha&HFF&)}Y)", StripFade(text));
}

TEST(align_video_fade, stripping_never_claims_a_padded_transform_or_fade) {
	auto const *const text = R"({\fad(10,20)\ t(0,200,\alpha&H40&)\ fad(30,40)}X)";
	EXPECT_EQ(R"({\ t(0,200,\alpha&H40&)\ fad(30,40)}X)", StripFade(text));
}

TEST(align_video_fade, inserts_fad_for_an_unstyled_line) {
	auto const update = ApplyFade("hello", 1000, 200, 300);
	EXPECT_EQ(ass::AssFadeEncoding::Fad, update.encoding);
	EXPECT_EQ("{\\fad(200,300)}hello", update.text);
}

TEST(align_video_fade, updates_existing_fad_and_removes_duplicates) {
	auto const update = ApplyFade(
		"{\\fad(10,20)\\fad(30,40)\\fs20}hello", 1000, 200, 300);
	EXPECT_EQ(ass::AssFadeEncoding::Fad, update.encoding);
	EXPECT_EQ(update.text.find("\\fad("), update.text.rfind("\\fad("));
	EXPECT_TRUE(Contains(update.text, "\\fad(200,300)"));
	EXPECT_TRUE(Contains(update.text, "\\fs20"));
}

TEST(align_video_fade, preserves_fade_encoding) {
	auto const update = ApplyFade(
		"{\\fade(255,0,255,0,100,500,800)\\bord2}hello", 1000, 200, 300);
	EXPECT_EQ(ass::AssFadeEncoding::Fade, update.encoding);
	EXPECT_TRUE(Contains(update.text, "\\fade(255,0,255,0,200,700,1000)"));
	EXPECT_TRUE(Contains(update.text, "\\bord2"));
	EXPECT_FALSE(Contains(update.text, "\\fad("));
}

TEST(align_video_fade, updates_common_alpha_transform_without_losing_other_transforms) {
	auto const update = ApplyFade(
		"{\\alpha&H80&\\t(0,400,\\alpha&H00&)\\t(0,1000,\\frz5)}hello",
		1000,
		200,
		300);
	EXPECT_EQ(ass::AssFadeEncoding::AlphaTransform, update.encoding);
	EXPECT_TRUE(Contains(update.text, "\\alpha&HFF&"));
	EXPECT_TRUE(Contains(update.text, "\\t(0,200,\\alpha&H00&)"));
	EXPECT_TRUE(Contains(update.text, "\\t(700,1000,\\alpha&HFF&)"));
	EXPECT_TRUE(Contains(update.text, "\\t(0,1000,\\frz5)"));
}

TEST(align_video_fade, keeps_alpha_in_later_override_blocks) {
	auto const update = ApplyFade(
		"{\\alpha&HFF&\\t(0,400,\\alpha&H00&)}a{\\alpha&H80&}b",
		1000,
		200,
		0);
	EXPECT_EQ(ass::AssFadeEncoding::AlphaTransform, update.encoding);
	EXPECT_TRUE(Contains(update.text, "{\\alpha&H80&}"));
}

TEST(align_video_fade, clamps_fade_durations_to_line_duration) {
	auto const update = ApplyFade("x", 100, 80, 80);
	EXPECT_TRUE(Contains(update.text, "\\fad(80,20)"));
}

TEST(align_video_fade, default_configs_disable_fade_time_rounding) {
	for (auto const& relative_path : {
		std::filesystem::path("src/libresrc/default_config.json"),
		std::filesystem::path("src/libresrc/osx/default_config.json"),
	}) {
		std::ifstream stream(std::filesystem::path(AEGISUB_PROJECT_SOURCE_DIR) / relative_path, std::ios::binary);
		ASSERT_TRUE(stream) << relative_path;
		std::string const defaults(std::istreambuf_iterator<char>(stream), {});
		agi::Options options("", {defaults.data(), defaults.size()}, agi::Options::FLUSH_SKIP);

		EXPECT_FALSE(options.Get("Tool/Align to Video/Round Fade Times")->GetBool()) << relative_path;
	}
}
