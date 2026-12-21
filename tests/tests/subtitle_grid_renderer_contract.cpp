#include "../../src/grid_core/subtitle_grid_renderer_contract.h"
#include "../../src/skia_runtime/skia_runtime_feature.h"

#include <gtest/gtest.h>

namespace grid = aegisub::grid;

TEST(subtitle_grid_renderer_contract, runtime_environment_override_precedes_setting) {
	using aegisub::skia::ResolveRuntimeFeatureEnabled;
	EXPECT_FALSE(ResolveRuntimeFeatureEnabled(nullptr, false));
	EXPECT_TRUE(ResolveRuntimeFeatureEnabled(nullptr, true));
	EXPECT_FALSE(ResolveRuntimeFeatureEnabled("0", true));
	EXPECT_FALSE(ResolveRuntimeFeatureEnabled("false", true));
	EXPECT_TRUE(ResolveRuntimeFeatureEnabled("1", false));
	EXPECT_TRUE(ResolveRuntimeFeatureEnabled("yes", false));
}

TEST(subtitle_grid_renderer_contract, explicit_selection_overrides_legacy_without_substituting_another_renderer) {
	using Backend = grid::SubtitleGridRendererBackend;
	using grid::ResolveSubtitleGridRenderer;
	EXPECT_EQ(Backend::Wx, ResolveSubtitleGridRenderer("", false));
	EXPECT_EQ(Backend::Skia, ResolveSubtitleGridRenderer("", true));
	EXPECT_EQ(Backend::Native, ResolveSubtitleGridRenderer("native", true));
	EXPECT_EQ(Backend::Native, ResolveSubtitleGridRenderer("native", false));
	EXPECT_EQ(Backend::Wx, ResolveSubtitleGridRenderer("wx", true));
	EXPECT_EQ(Backend::Wx, ResolveSubtitleGridRenderer("invalid", true));
	EXPECT_EQ(Backend::Skia, ResolveSubtitleGridRenderer("skia", false));
	EXPECT_STREQ("native", grid::SubtitleGridRendererBackendName(Backend::Native));
}

TEST(subtitle_grid_renderer_contract, native_failure_is_local_and_permanent) {
	using Backend = grid::SubtitleGridRendererBackend;
	grid::SubtitleGridRendererState first(Backend::Native), second(Backend::Native);
	first.MarkPresented();
	EXPECT_TRUE(first.Presented());
	EXPECT_EQ(grid::SubtitleGridRendererFailureAction::QueueWxFullRefresh, first.MarkFailed("blit"));
	EXPECT_EQ(Backend::Native, first.Requested());
	EXPECT_EQ(Backend::Wx, first.Active());
	EXPECT_EQ(grid::SubtitleGridRendererFailureAction::None, first.MarkFailed("again"));
	EXPECT_EQ(Backend::Native, second.Active());
}

TEST(subtitle_grid_renderer_contract, wx_request_never_transitions_or_queues_fallback) {
	grid::SubtitleGridRendererState state(grid::SubtitleGridRendererBackend::Wx);
	EXPECT_EQ(grid::SubtitleGridRendererBackend::Wx, state.Requested());
	EXPECT_EQ(grid::SubtitleGridRendererBackend::Wx, state.Active());
	state.MarkPresented();
	EXPECT_FALSE(state.Presented());
	EXPECT_EQ(grid::SubtitleGridRendererFailureAction::None, state.MarkFailed("ignored"));
	EXPECT_FALSE(state.Failed());
}

TEST(subtitle_grid_renderer_contract, skia_failure_queues_one_whole_frame_wx_refresh) {
	grid::SubtitleGridRendererState state(grid::SubtitleGridRendererBackend::Skia);
	EXPECT_EQ(grid::SubtitleGridRendererBackend::Skia, state.Active());
	state.MarkPresented();
	EXPECT_TRUE(state.Presented());
	EXPECT_EQ(
		grid::SubtitleGridRendererFailureAction::QueueWxFullRefresh,
		state.MarkFailed("raster failed"));
	EXPECT_TRUE(state.Failed());
	EXPECT_EQ(grid::SubtitleGridRendererBackend::Wx, state.Active());
	EXPECT_EQ(
		grid::SubtitleGridRendererFailureAction::None,
		state.MarkFailed("duplicate failure"));
}

TEST(subtitle_grid_renderer_contract, measurement_failure_before_first_frame_switches_only_once) {
	grid::SubtitleGridRendererState state(grid::SubtitleGridRendererBackend::Skia);
	EXPECT_EQ(grid::SubtitleGridRendererFailureAction::QueueWxFullRefresh, state.MarkFailed("measurement failed"));
	state.MarkPresented();
	EXPECT_FALSE(state.Presented());
	EXPECT_EQ(grid::SubtitleGridRendererBackend::Wx, state.Active());
	EXPECT_EQ(grid::SubtitleGridRendererFailureAction::None, state.MarkFailed("second measurement"));
}

TEST(subtitle_grid_renderer_contract, paragraph_direction_uses_first_strong_character) {
	using Direction = grid::SubtitleGridParagraphDirection;
	EXPECT_EQ(Direction::LeftToRight,
		grid::ResolveSubtitleGridParagraphDirection("123 --"));
	EXPECT_EQ(Direction::LeftToRight,
		grid::ResolveSubtitleGridParagraphDirection("123 English \xD7\x90\xD7\x91\xD7\x92"));
	EXPECT_EQ(Direction::RightToLeft,
		grid::ResolveSubtitleGridParagraphDirection("123 \xD7\x90\xD7\x91\xD7\x92 English"));
	EXPECT_EQ(Direction::RightToLeft,
		grid::ResolveSubtitleGridParagraphDirection("\xD8\xA7\xD9\x84\xD8\xB9\xD8\xB1\xD8\xA8\xD9\x8A\xD8\xA9"));
}

TEST(subtitle_grid_renderer_contract, backing_scale_requires_a_one_to_one_bridge) {
	EXPECT_TRUE(grid::SupportsGridRasterContentScale(1.0, false));
	EXPECT_FALSE(grid::SupportsGridRasterContentScale(1.25, false));
	EXPECT_FALSE(grid::SupportsGridRasterContentScale(2.0, false));
	EXPECT_TRUE(grid::SupportsGridRasterContentScale(1.25, true));
	EXPECT_FALSE(grid::SupportsGridRasterContentScale(0.0, true));
}
