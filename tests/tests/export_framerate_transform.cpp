#include <gtest/gtest.h>

#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/export_framerate_file.h"
#include "../../src/export_framerate_transform.h"

#include <libaegisub/vfr.h>

#include <limits>
#include <stdexcept>

TEST(export_framerate_transform, default_ass_anchors_use_legacy_rounding) {
	auto const source = agi::vfr::Framerate(100.0);
	auto const destination = agi::vfr::Framerate(50.0);

	auto const transform = BuildAssFramerateTransform(source, destination, 19, 21);

	EXPECT_EQ(30, transform.new_start_ms);
	EXPECT_EQ(50, transform.new_end_ms);
	EXPECT_EQ(20, transform.old_ass_start_ms);
	EXPECT_EQ(20, transform.old_ass_end_ms);
	EXPECT_EQ(30, transform.new_ass_start_ms);
	EXPECT_EQ(50, transform.new_ass_end_ms);
}

TEST(export_framerate_transform, frame_safe_ass_anchors_can_be_requested_explicitly) {
	auto const source = agi::vfr::Framerate(100.0);
	auto const destination = agi::vfr::Framerate(50.0);

	auto const transform = BuildAssFramerateTransform(
		source,
		destination,
		5,
		15,
		AssTimeOutputMode::FrameSafeProjection);

	EXPECT_EQ(10, transform.new_start_ms);
	EXPECT_EQ(30, transform.new_end_ms);
	EXPECT_EQ(10, transform.old_ass_start_ms);
	EXPECT_EQ(20, transform.old_ass_end_ms);
}

TEST(export_framerate_transform, instant_mapping_uses_frame_identity_not_frame_interpolation) {
	auto const source = agi::vfr::Framerate({ 0, 10, 30, 60 });
	auto const destination = agi::vfr::Framerate(25.0);

	EXPECT_EQ(40, TransformFrameInstantTimeForExport(source, destination, 20));
}

TEST(export_framerate_transform, relative_start_tags_use_ass_storage_anchor) {
	auto const source = agi::vfr::Framerate(100.0);
	auto const destination = agi::vfr::Framerate(50.0);
	auto const transform = BuildAssFramerateTransform(
		source,
		destination,
		5,
		15,
		AssTimeOutputMode::FrameSafeProjection);

	EXPECT_EQ(50, TransformRelativeStartTagTimeForExport(source, destination, transform, 20));
}

TEST(export_framerate_transform, relative_end_tags_use_ass_storage_anchor) {
	auto const source = agi::vfr::Framerate(100.0);
	auto const destination = agi::vfr::Framerate(50.0);
	auto const transform = BuildAssFramerateTransform(
		source,
		destination,
		5,
		15,
		AssTimeOutputMode::FrameSafeProjection);

	EXPECT_EQ(10, TransformRelativeEndTagTimeForExport(source, destination, transform, 5));
}

TEST(export_framerate_transform, short_intervals_anchor_ass_tags_to_projected_transformed_dialogue) {
	auto const source = agi::vfr::Framerate(100.0);
	auto const destination = agi::vfr::Framerate(50.0);
	auto const transform = BuildAssFramerateTransform(
		source,
		destination,
		14,
		15,
		AssTimeOutputMode::FrameSafeProjection);

	EXPECT_EQ(30, transform.new_start_ms);
	EXPECT_EQ(30, transform.new_end_ms);
	EXPECT_EQ(10, transform.old_ass_start_ms);
	EXPECT_EQ(20, transform.old_ass_end_ms);
	EXPECT_EQ(30, transform.new_ass_start_ms);
	EXPECT_EQ(30, transform.new_ass_end_ms);
}

TEST(export_framerate_transform, karaoke_durations_follow_transformed_absolute_boundaries) {
	auto const source = agi::vfr::Framerate(100.0);
	auto const destination = agi::vfr::Framerate(50.0);
	auto const transform = BuildAssFramerateTransform(source, destination, 5, 35);
	int old_accumulated_cs = 0;
	int new_accumulated_cs = 0;

	EXPECT_EQ(3, TransformKaraokeDurationForExport(source, destination, transform, 1, old_accumulated_cs, new_accumulated_cs));
	EXPECT_EQ(4, TransformKaraokeDurationForExport(source, destination, transform, 2, old_accumulated_cs, new_accumulated_cs));
	EXPECT_EQ(3, old_accumulated_cs);
	EXPECT_EQ(7, new_accumulated_cs);
}

TEST(export_framerate_transform, karaoke_start_tags_transform_absolute_boundaries) {
	auto const source = agi::vfr::Framerate(100.0);
	auto const destination = agi::vfr::Framerate(50.0);
	auto const transform = BuildAssFramerateTransform(source, destination, 5, 55);
	int old_accumulated_cs = 2;
	int new_accumulated_cs = 4;

	EXPECT_EQ(7, TransformKaraokeStartForExport(source, destination, transform, 3, old_accumulated_cs, new_accumulated_cs));
	EXPECT_EQ(3, old_accumulated_cs);
	EXPECT_EQ(7, new_accumulated_cs);
	EXPECT_EQ(4, TransformKaraokeDurationForExport(source, destination, transform, 2, old_accumulated_cs, new_accumulated_cs));
	EXPECT_EQ(5, old_accumulated_cs);
	EXPECT_EQ(11, new_accumulated_cs);
}

TEST(export_framerate_transform, karaoke_start_tags_can_remain_before_line_start) {
	auto const source = agi::vfr::Framerate(100.0);
	auto const destination = agi::vfr::Framerate(50.0);
	auto const transform = BuildAssFramerateTransform(source, destination, 105, 205);
	int old_accumulated_cs = 0;
	int new_accumulated_cs = 0;

	EXPECT_EQ(-3, TransformKaraokeStartForExport(source, destination, transform, -2, old_accumulated_cs, new_accumulated_cs));
	EXPECT_EQ(-2, old_accumulated_cs);
	EXPECT_EQ(-3, new_accumulated_cs);
}

TEST(export_framerate_transform, zero_durations_and_implicit_intervals_survive_frame_alignment) {
	AssFile file;
	file.LoadDefault(true);
	auto& line = file.Events.front();
	line.Start = 1000;
	line.End = 3000;
	line.Text = R"({\fad(0,0)\move(0,0,1,1,0,0)\t(0,0,\fs50)\k0}a{\k4}b{\kt0\k0}c)";
	agi::vfr::Framerate rate(25.0);
	TransformAssFileFramerateForExport(file, rate, rate);
	EXPECT_EQ(980, line.Start.GetMillisecond());
	EXPECT_EQ(2980, line.End.GetMillisecond());
	EXPECT_EQ(R"({\fad(0,0)\move(0,0,1,1,0,0)\t(0,0,\fs50)\k0}a{\k6}b{\kt0\k0}c)", line.Text.get());
}

TEST(export_framerate_transform, paired_fade_times_follow_short_fade_anchors) {
	AssFile file;
	file.LoadDefault(true);
	auto& line = file.Events.front();
	line.Start = 1000;
	line.End = 3000;
	line.Text = R"({\fade(255,0,255,-1,200,400,-1)}a{\fade(1,2,3,-1,0,0,-1)}b{\fade(1,2,3,-1,40,80,120)}c)";
	agi::vfr::Framerate rate(25.0);
	TransformAssFileFramerateForExport(file, rate, rate);
	// A lone -1 selects the frame at 960 ms, 20 ms before the new start.
	EXPECT_EQ(R"({\fade(255,0,255,-1,220,380,-1)}a{\fade(1,2,3,-1,0,0,-1)}b{\fade(1,2,3,-20,60,100,140)}c)", line.Text.get());
}

TEST(export_framerate_transform, fade_arity_selects_the_time_slots_for_both_spellings) {
	AssFile file;
	file.LoadDefault(true);
	auto& line = file.Events.front();
	line.Start = 1000;
	line.End = 3000;
	line.Text = R"({\fade(200,400)}a{\fad(255,0,255,-1,200,400,-1)}b{\fad(255,0,255,0,200,1600,2000)}c)";
	agi::vfr::Framerate rate(25.0);
	TransformAssFileFramerateForExport(file, rate, rate);
	EXPECT_EQ(R"({\fade(220,380)}a{\fad(255,0,255,-1,220,380,-1)}b{\fad(255,0,255,20,220,1620,2020)}c)", line.Text.get());
}

TEST(export_framerate_transform, fade_times_ignore_empty_slots_and_preserve_suffix_bytes) {
	AssFile file;
	file.LoadDefault(true);
	auto& line = file.Events.front();
	line.Start = 1000;
	line.End = 3000;
	line.Text = R"({\fad(200,400,,,,,)}a{\fade(200)400}b{\fade(200,400)note}c{\fad(255,0,255,-1,200,400,-1)note}d)";
	agi::vfr::Framerate rate(25.0);
	TransformAssFileFramerateForExport(file, rate, rate);
	EXPECT_EQ(R"({\fad(220,380,,,,,)}a{\fade(200)400}b{\fade(220,380)note}c{\fad(255,0,255,-1,220,380,-1)note}d)", line.Text.get());
}

TEST(export_framerate_transform, fade_times_follow_nonempty_slots_inside_the_list_only) {
	AssFile file;
	file.LoadDefault(true);
	auto& line = file.Events.front();
	line.Start = 1000;
	line.End = 3000;
	line.Text = R"({\fade( ,200, ,400,)400\fad(1,,2,3,,-1,200,,400,-1,)123\fad(200,400,500)\fade(200,400}a)";
	agi::vfr::Framerate rate(25.0);
	TransformAssFileFramerateForExport(file, rate, rate);
	EXPECT_EQ(R"({\fade( ,220, ,380,)400\fad(1,,2,3,,-1,220,,380,-1,)123\fad(200,400,500)\fade(200,400}a)", line.Text.get());
}

TEST(export_framerate_transform, ordinary_serialization_preserves_empty_fade_slots) {
	AssDialogueBlockOverride block(R"(\fade(200,,400)\i1\fad(200,400,,,,,)\i1)");
	block.ParseTags();
	EXPECT_EQ(R"({\fade(200,,400)\i1\fad(200,400,,,,,)\i1})", block.GetText());
}

TEST(export_framerate_transform, ordinary_fade_edit_preserves_the_suffix) {
	AssDialogueBlockOverride block(R"(\fade(200,,400)note\fad(200,400)123)");
	block.ParseTags();
	ASSERT_EQ(2U, block.Tags.size());
	ASSERT_EQ(3U, block.Tags.front().Params.size());
	block.Tags.front().Params[0].Set(220);
	EXPECT_EQ(R"({\fade(220,,400)note\fad(200,400)123})", block.GetText());
}

TEST(export_framerate_transform, padded_fade_list_uses_its_time_slots) {
	AssFile file;
	file.LoadDefault(true);
	auto& line = file.Events.front();
	line.Start = 1000;
	line.End = 3000;
	line.Text = R"({\fad (200,,400)note}x)";
	agi::vfr::Framerate rate(25.0);
	TransformAssFileFramerateForExport(file, rate, rate);
	EXPECT_EQ(R"({\fad (220,,380)note}x)", line.Text.get());
}

TEST(export_framerate_transform, nested_fade_delimiters_stay_opaque) {
	AssFile file;
	file.LoadDefault(true);
	auto& line = file.Events.front();
	line.Start = 1000;
	line.End = 3000;
	line.Text = R"({\fad(100,200(3))\fad(100,200(3,4))\i1}A)";
	auto const original = line.Text.get();
	auto blocks = line.ParseTags();
	line.UpdateText(blocks);
	EXPECT_EQ(original, line.Text.get());
	line.Text = original;
	agi::vfr::Framerate rate(25.0);
	TransformAssFileFramerateForExport(file, rate, rate);
	EXPECT_EQ(original, line.Text.get());
}

TEST(export_framerate_transform, unsupported_fade_lists_survive_dialogue_serialization) {
	AssDialogueBlockOverride block(R"(\fade(200)400\fad(200,400,500)\fade(200,400)");
	block.ParseTags();
	EXPECT_EQ(R"({\fade(200)400\fad(200,400,500)\fade(200,400})", block.GetText());
}

TEST(export_framerate_transform, transform_forms_only_retime_explicit_timestamp_pairs) {
	AssFile file;
	file.LoadDefault(true);
	auto& line = file.Events.front();
	line.Start = 1000;
	line.End = 3000;
	line.Text = R"({\t(\bord18)\t(2,\bord18)\t(40,80,\bord18)\t(40,80,2,\bord18)}A)";
	agi::vfr::Framerate rate(25.0);
	TransformAssFileFramerateForExport(file, rate, rate);
	EXPECT_EQ(R"({\t(\bord18)\t(2,\bord18)\t(60,100,\bord18)\t(60,100,2,\bord18)}A)", line.Text.get());
}

TEST(export_framerate_transform, explicit_times_and_nested_tags_still_map_to_frames) {
	AssFile file;
	file.LoadDefault(true);
	auto& line = file.Events.front();
	line.Start = 1000;
	line.End = 3000;
	line.Text = R"({\move(1,2,3,4)\move(1,2,3,4,0,40)\t(40,0,\fs50)\t(\fade(0,1,2,0,40,80,120))}x)";
	agi::vfr::Framerate rate(25.0);
	TransformAssFileFramerateForExport(file, rate, rate);
	EXPECT_EQ(R"({\move(1,2,3,4)\move(1,2,3,4,20,60)\t(60,0,\fs50)\t(\fade(0,1,2,20,60,100,140))}x)", line.Text.get());
}

TEST(export_framerate_transform, retime_only_changes_time_slots_in_original_source) {
	AssFile file;
	file.LoadDefault(true);
	auto& line = file.Events.front();
	line.Start = 1000;
	line.End = 3000;
	line.Text = R"({note}{\move(1, 2,3,4, 0, 40)  \t( 40,0,\fade(0, 1,2,0, 40,80,120)\bord02 )\fn Test }X)";
	agi::vfr::Framerate rate(25.0);
	TransformAssFileFramerateForExport(file, rate, rate);
	EXPECT_EQ(R"({note}{\move(1, 2,3,4, 20, 60)  \t( 60,0,\fade(0, 1,2,20, 60,100,140)\bord02 )\fn Test }X)", line.Text.get());
}

TEST(export_framerate_transform, late_time_overflow_leaves_all_source_rows_unchanged) {
	AssFile file;
	file.LoadDefault(true);
	auto& first = file.Events.front();
	first.Start = 1000;
	first.End = 3000;
	first.Text = R"({\k40}A)";
	file.Events.push_back(*new AssDialogue);
	file.Events.back().Text = R"({\kt4294967297}B)";
	EXPECT_THROW(TransformAssFileFramerateForExport(file, agi::vfr::Framerate(50.), agi::vfr::Framerate(25.)), std::overflow_error);
	EXPECT_EQ(1000, first.Start.GetMillisecond());
	EXPECT_EQ(3000, first.End.GetMillisecond());
	EXPECT_EQ(R"({\k40}A)", first.Text.get());
	EXPECT_EQ(R"({\kt4294967297}B)", file.Events.back().Text.get());
}

TEST(export_framerate_transform, long_high_rate_exports_preserve_frame_identity) {
	constexpr int time = 10800000;
	for (double fps : {24., 25., 240., 300., 1000.}) {
		agi::vfr::Framerate rate(fps);
		EXPECT_EQ(time, TransformFrameInstantTimeForExport(rate, rate, time)) << fps;
		auto const result = BuildAssFramerateTransform(rate, rate, time, time + 1000);
		EXPECT_EQ(rate.CheckedFrameAtTime(time, agi::vfr::START), rate.CheckedFrameAtTime(result.new_start_ms, agi::vfr::START));
		EXPECT_EQ(rate.CheckedFrameAtTime(time + 1000, agi::vfr::END), rate.CheckedFrameAtTime(result.new_end_ms, agi::vfr::END));
	}
}

TEST(export_framerate_transform, oversized_karaoke_prefix_cannot_be_retimed_as_one_centisecond) {
	AssFile file;
	file.LoadDefault();
	auto& line = file.Events.front();
	line.Text = R"({\kt4294967297\kf20}A)";
	EXPECT_THROW(TransformAssFileFramerateForExport(file, agi::vfr::Framerate(50.), agi::vfr::Framerate(25.)), std::overflow_error);
	EXPECT_EQ(R"({\kt4294967297\kf20}A)", line.Text.get());
}

TEST(export_framerate_transform, unrepresentable_tag_times_fail_before_updating_karaoke_state) {
	agi::vfr::Framerate rate(1000.0);
	auto const times = BuildAssFramerateTransform(rate, rate, 1000, 3000);
	constexpr int max = std::numeric_limits<int>::max();
	constexpr int min = std::numeric_limits<int>::min();
	EXPECT_THROW(TransformRelativeStartTagTimeForExport(rate, rate, times, max), std::overflow_error);
	EXPECT_THROW(TransformRelativeEndTagTimeForExport(rate, rate, times, min), std::overflow_error);
	int old_k = 1;
	int new_k = 2;
	EXPECT_THROW(TransformKaraokeDurationForExport(rate, rate, times, max, old_k, new_k), std::overflow_error);
	EXPECT_THROW(TransformKaraokeStartForExport(rate, rate, times, min, old_k, new_k), std::overflow_error);
	EXPECT_EQ(1, old_k);
	EXPECT_EQ(2, new_k);
}
