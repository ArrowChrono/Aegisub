#include "../../src/grid_core/subtitle_grid_renderer_contract.h"

#include <gtest/gtest.h>

namespace grid = aegisub::grid;

TEST(subtitle_grid_renderer_contract, legacy_opt_in_selects_native_unless_overridden) {
	using Backend = grid::SubtitleGridRendererBackend;
	using grid::ResolveSubtitleGridRenderer;
	EXPECT_EQ(Backend::Wx, ResolveSubtitleGridRenderer("", false));
	EXPECT_EQ(Backend::Native, ResolveSubtitleGridRenderer("", true));
	EXPECT_EQ(Backend::Native, ResolveSubtitleGridRenderer("native", true));
	EXPECT_EQ(Backend::Native, ResolveSubtitleGridRenderer("native", false));
	EXPECT_EQ(Backend::Wx, ResolveSubtitleGridRenderer("wx", true));
	EXPECT_EQ(Backend::Wx, ResolveSubtitleGridRenderer("invalid", true));
	EXPECT_EQ(Backend::Native, ResolveSubtitleGridRenderer("skia", false));
	EXPECT_STREQ("native", grid::SubtitleGridRendererBackendName(Backend::Native));
}

TEST(subtitle_grid_renderer_contract, native_failure_is_local_and_permanent) {
	using Backend = grid::SubtitleGridRendererBackend;
	grid::SubtitleGridRendererState first(Backend::Native), second(Backend::Native);
	first.MarkPresented();
	EXPECT_TRUE(first.Presented());
	EXPECT_EQ(grid::SubtitleGridRendererFailureAction::QueueWxFullRefresh, first.MarkFailed("blit"));
	EXPECT_TRUE(first.Failed());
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

TEST(subtitle_grid_renderer_contract, measurement_failure_before_first_frame_switches_only_once) {
	grid::SubtitleGridRendererState state(grid::SubtitleGridRendererBackend::Native);
	EXPECT_EQ(grid::SubtitleGridRendererFailureAction::QueueWxFullRefresh, state.MarkFailed("measurement failed"));
	state.MarkPresented();
	EXPECT_FALSE(state.Presented());
	EXPECT_EQ(grid::SubtitleGridRendererBackend::Wx, state.Active());
	EXPECT_EQ(grid::SubtitleGridRendererFailureAction::None, state.MarkFailed("second measurement"));
}

TEST(subtitle_grid_renderer_contract, backing_scale_requires_a_one_to_one_bridge) {
	EXPECT_TRUE(grid::SupportsGridRasterContentScale(1.0, false));
	EXPECT_FALSE(grid::SupportsGridRasterContentScale(1.25, false));
	EXPECT_FALSE(grid::SupportsGridRasterContentScale(2.0, false));
	EXPECT_TRUE(grid::SupportsGridRasterContentScale(1.25, true));
	EXPECT_FALSE(grid::SupportsGridRasterContentScale(0.0, true));
}
