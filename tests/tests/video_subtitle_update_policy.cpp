#include <main.h>

#include "../../src/video_subtitle_update_policy.h"
#include "../../src/video_subtitle_sample_queue.h"
#include <memory>

TEST(video_subtitle_update_policy, stopped_samples_neither_start_nor_retain_pending_callbacks) {
	VideoSubtitleSampleQueue queue;
	auto work = [] { return VideoSubtitleSample{}; };
	auto unexpected = [](VideoSubtitleSample const&) { FAIL() << "cancelled sample published"; };
	std::stop_source stopped;
	stopped.request_stop();
	EXPECT_FALSE(queue.Submit(stopped, {}, work, unexpected));
	EXPECT_FALSE(queue.Submit({}, stopped.get_token(), work, unexpected));
	ASSERT_TRUE(queue.Submit({}, {}, work, unexpected));

	auto owner = std::make_shared<int>(0);
	std::weak_ptr<int> held = owner;
	EXPECT_FALSE(queue.Submit({}, stopped.get_token(), work, [owner](VideoSubtitleSample const&) { FAIL(); }));
	owner.reset();
	EXPECT_TRUE(held.expired());
	bool published = false;
	EXPECT_FALSE(queue.Submit({}, {}, work, [&](VideoSubtitleSample const&) { published = true; }));
	auto next = queue.Finish({});
	ASSERT_TRUE(next);
	EXPECT_FALSE(published);
	EXPECT_FALSE(queue.Finish(next()));
	EXPECT_TRUE(published);
}

TEST(video_subtitle_update_policy, invalidation_stops_active_and_drops_pending_subtitle_samples) {
	VideoSubtitleSampleQueue queue;
	auto work = [] { return VideoSubtitleSample{}; };
	auto unexpected = [](VideoSubtitleSample const&) { FAIL() << "cancelled sample published"; };
	std::stop_source active, pending, caller;
	ASSERT_TRUE(queue.Submit(active, {}, work, unexpected));
	queue.Cancel();
	EXPECT_TRUE(active.stop_requested());
	EXPECT_FALSE(queue.Submit(pending, {}, work, unexpected));
	queue.Cancel();
	EXPECT_TRUE(pending.stop_requested());
	EXPECT_FALSE(queue.Finish({}));

	ASSERT_TRUE(queue.Submit({}, {}, work, unexpected));
	EXPECT_FALSE(queue.Submit({}, caller.get_token(), work, unexpected));
	caller.request_stop();
	EXPECT_FALSE(queue.Finish({}));

	bool published = false;
	ASSERT_TRUE(queue.Submit({}, {}, work, unexpected));
	EXPECT_FALSE(queue.Submit({}, {}, work, [&](VideoSubtitleSample const&) { published = true; }));
	auto next = queue.Finish({});
	ASSERT_TRUE(next);
	EXPECT_FALSE(published);
	EXPECT_FALSE(queue.Finish(next()));
	EXPECT_TRUE(published);
}

TEST(video_subtitle_update_policy, incremental_rows_are_sorted_unique_and_latest_state_bounded) {
	video_subtitle_update_policy::UpdateCoalescer updates;
	int first[] = { 7, 2, 7 };
	int second[] = { 3, 2 };

	updates.AddIncrementalRows(first);
	updates.AddIncrementalRows(second);
	auto result = updates.Take();

	ASSERT_TRUE(result);
	EXPECT_EQ(video_subtitle_update_policy::UpdateMode::IncrementalLines, result->mode);
	EXPECT_EQ((std::vector<int>{2, 3, 7}), result->rows);
	EXPECT_TRUE(updates.Empty());
}

TEST(video_subtitle_update_policy, full_reload_supersedes_incremental_rows) {
	video_subtitle_update_policy::UpdateCoalescer updates;
	int rows[] = { 1, 4 };

	updates.AddIncrementalRows(rows);
	updates.AddFullReload();
	updates.AddIncrementalRows(rows);
	auto result = updates.Take();

	ASSERT_TRUE(result);
	EXPECT_EQ(video_subtitle_update_policy::UpdateMode::FullReload, result->mode);
	EXPECT_TRUE(result->rows.empty());
}

TEST(video_subtitle_update_policy, invalid_or_empty_incremental_metadata_falls_back_to_full_reload) {
	video_subtitle_update_policy::UpdateCoalescer invalid;
	int rows[] = { 1, -1 };
	invalid.AddIncrementalRows(rows);
	auto invalid_result = invalid.Take();
	ASSERT_TRUE(invalid_result);
	EXPECT_EQ(video_subtitle_update_policy::UpdateMode::FullReload, invalid_result->mode);

	video_subtitle_update_policy::UpdateCoalescer empty;
	empty.AddIncrementalRows({});
	auto empty_result = empty.Take();
	ASSERT_TRUE(empty_result);
	EXPECT_EQ(video_subtitle_update_policy::UpdateMode::FullReload, empty_result->mode);
}
