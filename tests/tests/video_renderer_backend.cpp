#include "../../src/video_renderer_backend.h"

#include <gtest/gtest.h>

TEST(video_renderer_backend, plain_gl_is_independent_of_placebo) {
	for (auto value : {"", "unknown", "opengl", "modern", "modern-gl", "modern-opengl"}) {
		auto decision = ResolveVideoRendererBackend(value, true, true);
		EXPECT_EQ(decision.actual, VideoRendererBackend::OpenGL);
		EXPECT_FALSE(decision.fell_back);
	}
}

TEST(video_renderer_backend, placebo_aliases_follow_platform) {
	for (auto value : {"libplacebo", "placebo", "placebo-gl", "libplacebo-gl", "libplacebo-d3d11", "placebo-d3d11", "libplacebo-dx11", "D3D11"}) {
		SCOPED_TRACE(value);
		auto windows = ResolveVideoRendererBackend(value, true, true);
		auto other = ResolveVideoRendererBackend(value, true, false);
		EXPECT_EQ(windows.actual, VideoRendererBackend::PlaceboD3D11);
		EXPECT_EQ(other.actual, VideoRendererBackend::PlaceboOpenGL);
		EXPECT_FALSE(windows.fell_back);
		EXPECT_FALSE(other.fell_back);
	}
}

TEST(video_renderer_backend, only_explicit_opengl_override_changes_windows_placebo) {
	EXPECT_EQ(ResolveVideoRendererBackend("libplacebo", true, true, "OpenGL").actual, VideoRendererBackend::PlaceboOpenGL);
	EXPECT_EQ(ResolveVideoRendererBackend("libplacebo", true, true, "unknown").actual, VideoRendererBackend::PlaceboD3D11);
	EXPECT_EQ(ResolveVideoRendererBackend("opengl", true, true, "opengl").actual, VideoRendererBackend::OpenGL);
	EXPECT_EQ(ResolveVideoRendererBackend("libplacebo", true, false, "d3d11").actual, VideoRendererBackend::PlaceboOpenGL);
}

TEST(video_renderer_backend, unavailable_placebo_falls_back_to_plain_gl) {
	for (bool windows : {true, false}) {
		auto decision = ResolveVideoRendererBackend("libplacebo", false, windows);
		EXPECT_EQ(decision.requested, windows ? VideoRendererBackend::PlaceboD3D11 : VideoRendererBackend::PlaceboOpenGL);
		EXPECT_EQ(decision.actual, VideoRendererBackend::OpenGL);
		EXPECT_TRUE(decision.fell_back);
	}
}
