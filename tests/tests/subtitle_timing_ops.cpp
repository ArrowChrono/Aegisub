#include <main.h>

#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/selection_controller.h"
#include "../../src/subtitle_timing_ops.h"

#include <limits>
#include <stdexcept>

namespace {

struct dialogue_list_fixture {
	AssFile file;

	AssDialogue *AddLine(int row, int start, int end) {
		auto *line = new AssDialogue;
		file.Events.push_back(*line);
		line->Row = row;
		line->Start = start;
		line->End = end;
		return line;
	}
};

}

TEST(subtitle_timing_ops, adjoinable_selection_rejects_gapped_rows) {
	AssDialogue first;
	first.Row = 0;
	AssDialogue third;
	third.Row = 2;

	std::vector<AssDialogue *> selection = {&first, &third};

	EXPECT_FALSE(aegisub::subtitle_timing_ops::IsAdjoinableSelection(selection, 3));
}

TEST(subtitle_timing_ops, adjoinable_selection_accepts_single_and_full_file) {
	AssDialogue first;
	first.Row = 0;
	AssDialogue second;
	second.Row = 1;

	EXPECT_TRUE(aegisub::subtitle_timing_ops::IsAdjoinableSelection({&first}, 3));
	EXPECT_TRUE(aegisub::subtitle_timing_ops::IsAdjoinableSelection({&first, &second}, 2));
}

TEST(subtitle_timing_ops, adjoin_selection_updates_single_line_end_from_next_line) {
	dialogue_list_fixture fixture;
	auto *first = fixture.AddLine(0, 0, 1000);
	auto *second = fixture.AddLine(1, 1200, 2000);
	auto *third = fixture.AddLine(2, 2500, 3000);

	ASSERT_TRUE(aegisub::subtitle_timing_ops::AdjoinSelection(fixture.file, {second}, false));

	EXPECT_EQ(2500, static_cast<int>(second->End));
	EXPECT_EQ(1000, static_cast<int>(first->End));
	EXPECT_EQ(2500, static_cast<int>(third->Start));
}

TEST(subtitle_timing_ops, adjoin_selection_updates_internal_boundaries_for_multi_line_blocks) {
	dialogue_list_fixture fixture;
	auto *first = fixture.AddLine(0, 0, 1000);
	auto *second = fixture.AddLine(1, 1200, 2000);
	auto *third = fixture.AddLine(2, 2300, 3000);

	ASSERT_TRUE(aegisub::subtitle_timing_ops::AdjoinSelection(fixture.file, {second, third}, false));

	EXPECT_EQ(2300, static_cast<int>(second->End));
	EXPECT_EQ(3000, static_cast<int>(third->End));
	EXPECT_EQ(1000, static_cast<int>(first->End));
}

TEST(subtitle_timing_ops, frame_shift_rejects_overflow_before_publishing_any_endpoint) {
	AssDialogue rows[2];
	rows[0].Start = 0;
	rows[0].End = 123;
	rows[1].Start = 1000;
	rows[1].End = 2147482637;
	Selection selection{&rows[0], &rows[1]};
	EXPECT_THROW(aegisub::subtitle_timing_ops::ShiftSelectionToStartFrame(selection, &rows[0], 30, agi::vfr::Framerate(25.0)), std::overflow_error);
	EXPECT_EQ(0, rows[0].Start.GetMillisecond());
	EXPECT_EQ(123, rows[0].End.GetMillisecond());
	EXPECT_EQ(1000, rows[1].Start.GetMillisecond());
	EXPECT_EQ(2147482637, rows[1].End.GetMillisecond());
}

TEST(subtitle_timing_ops, shift_selection_to_start_frame_cfr_shifts_all_selected_lines_by_same_frame_delta) {
	AssDialogue first;
	first.Start = 1000;
	first.End = 2000;
	AssDialogue second;
	second.Start = 3000;
	second.End = 4000;

	Selection selection = {&first, &second};
	agi::vfr::Framerate fps(10.); // 10 fps: frame 10 = 1000ms

	ASSERT_TRUE(aegisub::subtitle_timing_ops::ShiftSelectionToStartFrame(selection, &first, 7, fps));

	EXPECT_EQ(650, static_cast<int>(first.Start));
	EXPECT_EQ(1650, static_cast<int>(first.End));
	EXPECT_EQ(2650, static_cast<int>(second.Start));
	EXPECT_EQ(3650, static_cast<int>(second.End));
}

TEST(subtitle_timing_ops, shift_selection_to_start_frame_vfr_shifts_all_selected_lines_by_same_frame_delta) {
	AssDialogue first;
	first.Start = 100;
	first.End = 200;
	AssDialogue second;
	second.Start = 500;
	second.End = 700;

	Selection selection = {&first, &second};
	// VFR: frames at 0, 100, 200, 350, 500, 700, 900 ms
	agi::vfr::Framerate fps({0, 100, 200, 350, 500, 700, 900});

	ASSERT_TRUE(aegisub::subtitle_timing_ops::ShiftSelectionToStartFrame(selection, &first, 2, fps));

	EXPECT_EQ(150, first.Start.GetMillisecond());
	EXPECT_EQ(275, first.End.GetMillisecond());
	EXPECT_EQ(600, second.Start.GetMillisecond());
	EXPECT_EQ(800, second.End.GetMillisecond());
	EXPECT_EQ(2, fps.FrameAtTime(first.Start, agi::vfr::START));
	EXPECT_EQ(2, fps.FrameAtTime(first.End, agi::vfr::END));
	EXPECT_EQ(5, fps.FrameAtTime(second.Start, agi::vfr::START));
	EXPECT_EQ(5, fps.FrameAtTime(second.End, agi::vfr::END));
}

TEST(subtitle_timing_ops, snap_selection_to_video_range_preserves_non_conflicting_start_times) {
	AssDialogue early;
	early.Start = 600;
	early.End = 800;
	AssDialogue late;
	late.Start = 1200;
	late.End = 1500;

	Selection selection = {&early, &late};

	ASSERT_TRUE(aegisub::subtitle_timing_ops::SnapSelectionToVideoRange(selection, 1000, 1030, false));

	EXPECT_EQ(600, static_cast<int>(early.Start));
	EXPECT_EQ(1030, static_cast<int>(early.End));
	EXPECT_EQ(1000, static_cast<int>(late.Start));
	EXPECT_EQ(1030, static_cast<int>(late.End));
}

TEST(subtitle_timing_ops, compute_scene_snap_frame_range_handles_boundaries_and_exact_hits) {
	std::vector<int> keyframes = {10, 20, 30};

	auto before_first = aegisub::subtitle_timing_ops::ComputeSceneSnapFrameRange(keyframes, 5, 40);
	ASSERT_TRUE(before_first.has_value());
	EXPECT_EQ(0, before_first->start_frame);
	EXPECT_EQ(10, before_first->one_past_end_frame);

	auto exact_hit = aegisub::subtitle_timing_ops::ComputeSceneSnapFrameRange(keyframes, 20, 40);
	ASSERT_TRUE(exact_hit.has_value());
	EXPECT_EQ(20, exact_hit->start_frame);
	EXPECT_EQ(30, exact_hit->one_past_end_frame);

	auto after_last = aegisub::subtitle_timing_ops::ComputeSceneSnapFrameRange(keyframes, 35, 40);
	ASSERT_TRUE(after_last.has_value());
	EXPECT_EQ(30, after_last->start_frame);
	EXPECT_EQ(40, after_last->one_past_end_frame);
}

TEST(subtitle_timing_ops, scene_stops_at_the_video_boundary) {
	int const keys[] = {0, 20, std::numeric_limits<int>::max()};
	auto range = aegisub::subtitle_timing_ops::ComputeSceneSnapFrameRange(keys, 20, 40);
	ASSERT_TRUE(range);
	EXPECT_EQ(20, range->start_frame);
	EXPECT_EQ(40, range->one_past_end_frame);
	EXPECT_FALSE(aegisub::subtitle_timing_ops::ComputeSceneSnapFrameRange({}, 20, 40));
	EXPECT_FALSE(aegisub::subtitle_timing_ops::ComputeSceneSnapFrameRange(keys, 40, 40));
}

TEST(subtitle_timing_ops, unchanged_ranges_do_not_request_a_commit) {
	AssDialogue line;
	line.Start = 101;
	line.End = 200;
	Selection selection{&line};
	EXPECT_FALSE(aegisub::subtitle_timing_ops::ApplyTimeRangeToSelection(selection, 101, 200));
	EXPECT_TRUE(aegisub::subtitle_timing_ops::ApplyTimeRangeToSelection(selection, 102, 200));
	EXPECT_EQ(102, line.Start.GetMillisecond());
	EXPECT_FALSE(aegisub::subtitle_timing_ops::SnapSelectionToVideoRange(selection, 102, 200, true));
}

TEST(subtitle_timing_ops, zero_frame_delta_commits_only_the_initial_midpoint_projection) {
	AssDialogue line;
	line.Start = 105;
	line.End = 205;
	agi::vfr::Framerate fps(25.0);
	using aegisub::subtitle_timing_ops::ShiftSelectionToStartFrame;
	EXPECT_TRUE(ShiftSelectionToStartFrame({&line}, &line, 3, fps));
	EXPECT_EQ(100, line.Start.GetMillisecond());
	EXPECT_EQ(220, line.End.GetMillisecond());
	EXPECT_FALSE(ShiftSelectionToStartFrame({&line}, &line, 3, fps));
}

TEST(subtitle_timing_ops, adjoin_uses_previous_row_and_skips_missing_or_equal_boundaries) {
	dialogue_list_fixture fixture;
	auto first = fixture.AddLine(0, 0, 1001);
	auto second = fixture.AddLine(1, 1002, 2000);
	using aegisub::subtitle_timing_ops::AdjoinSelection;
	EXPECT_FALSE(AdjoinSelection(fixture.file, {first}, true));
	EXPECT_FALSE(AdjoinSelection(fixture.file, {second}, false));
	EXPECT_TRUE(AdjoinSelection(fixture.file, {second}, true));
	EXPECT_EQ(1001, second->Start.GetMillisecond());
	EXPECT_FALSE(AdjoinSelection(fixture.file, {first, second}, false));
}

TEST(subtitle_timing_ops, apply_time_range_to_selection_overwrites_all_selected_lines) {
	AssDialogue first;
	first.Start = 100;
	first.End = 200;
	AssDialogue second;
	second.Start = 300;
	second.End = 400;

	Selection selection = {&first, &second};

	ASSERT_TRUE(aegisub::subtitle_timing_ops::ApplyTimeRangeToSelection(selection, 500, 900));

	EXPECT_EQ(500, static_cast<int>(first.Start));
	EXPECT_EQ(900, static_cast<int>(first.End));
	EXPECT_EQ(500, static_cast<int>(second.Start));
	EXPECT_EQ(900, static_cast<int>(second.End));
}
