#include <main.h>

#include "../../src/secondary_subtitle_reload_policy.h"

TEST(secondary_subtitle_reload_policy, inactive_session_releases_provider) {
	EXPECT_EQ(
		SecondarySubtitleExternalReloadAction::ReleaseProvider,
		PlanSecondarySubtitleExternalReload(false, true, true));
}

TEST(secondary_subtitle_reload_policy, active_srt_with_provider_reloads_in_place) {
	EXPECT_EQ(
		SecondarySubtitleExternalReloadAction::ReloadInPlace,
		PlanSecondarySubtitleExternalReload(true, true, true));
}

TEST(secondary_subtitle_reload_policy, active_srt_without_provider_rebuilds) {
	EXPECT_EQ(
		SecondarySubtitleExternalReloadAction::RebuildProvider,
		PlanSecondarySubtitleExternalReload(true, false, true));
}

TEST(secondary_subtitle_reload_policy, formats_without_in_place_support_rebuild) {
	EXPECT_EQ(
		SecondarySubtitleExternalReloadAction::RebuildProvider,
		PlanSecondarySubtitleExternalReload(true, true, false));
}

TEST(secondary_subtitle_watch_state, pending_change_survives_until_ready) {
	SecondarySubtitleWatchState state;
	auto const generation = state.SelectSource();

	EXPECT_TRUE(state.MarkChanged(generation));
	EXPECT_FALSE(state.TryConsume(generation, false));
	EXPECT_TRUE(state.Pending());
	EXPECT_TRUE(state.TryConsume(generation, true));
	EXPECT_FALSE(state.Pending());
}

TEST(secondary_subtitle_watch_state, source_change_rejects_old_events_and_clears_pending) {
	SecondarySubtitleWatchState state;
	auto const old_generation = state.SelectSource();
	ASSERT_TRUE(state.MarkChanged(old_generation));
	EXPECT_FALSE(state.TryConsume(old_generation, false));

	auto const new_generation = state.SelectSource();
	EXPECT_NE(old_generation, new_generation);
	EXPECT_FALSE(state.MarkChanged(old_generation));
	EXPECT_FALSE(state.Pending());
	EXPECT_FALSE(state.TryConsume(old_generation, true));
}
