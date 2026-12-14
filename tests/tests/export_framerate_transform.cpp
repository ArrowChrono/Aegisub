#include <gtest/gtest.h>

#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/export_framerate_file.h"
#include "../../src/export_framerate_transform.h"

#include <libaegisub/vfr.h>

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
