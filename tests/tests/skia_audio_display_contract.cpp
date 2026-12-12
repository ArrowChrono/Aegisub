#include "../../src/skia/audio/skia_audio_display_contract.h"
#include "../../src/skia_runtime/skia_runtime_feature.h"

#include <gtest/gtest.h>

namespace audio = aegisub::skia::audio;

TEST(skia_runtime_feature, environment_override_precedes_persistent_setting) {
	using aegisub::skia::ResolveRuntimeFeatureEnabled;

	EXPECT_FALSE(ResolveRuntimeFeatureEnabled(nullptr, false));
	EXPECT_TRUE(ResolveRuntimeFeatureEnabled(nullptr, true));
	EXPECT_FALSE(ResolveRuntimeFeatureEnabled("", false));
	EXPECT_TRUE(ResolveRuntimeFeatureEnabled("", true));
	EXPECT_FALSE(ResolveRuntimeFeatureEnabled("0", true));
	EXPECT_FALSE(ResolveRuntimeFeatureEnabled("false", true));
	EXPECT_FALSE(ResolveRuntimeFeatureEnabled("No", true));
	EXPECT_TRUE(ResolveRuntimeFeatureEnabled("1", false));
	EXPECT_TRUE(ResolveRuntimeFeatureEnabled("true", false));
	EXPECT_TRUE(ResolveRuntimeFeatureEnabled("yes", false));
}

TEST(skia_audio_display_contract, widget_creation_requires_runtime_opt_in_and_presenter_availability) {
	EXPECT_FALSE(audio::ShouldCreateSkiaWidget(false, false));
	EXPECT_FALSE(audio::ShouldCreateSkiaWidget(true, false));
	EXPECT_FALSE(audio::ShouldCreateSkiaWidget(false, true));
	EXPECT_TRUE(audio::ShouldCreateSkiaWidget(true, true));
}

TEST(skia_audio_display_contract, unsupported_desktop_gl_takes_precedence_over_renderer) {
	EXPECT_EQ(SkiaGlDeviceFailure::GlVersionUnsupported,
		audio::ValidateGlRenderer("1.1.0", "Microsoft Corporation", "GDI Generic").failure);
	EXPECT_EQ(SkiaGlDeviceFailure::GlVersionUnsupported,
		audio::ValidateGlRenderer("OpenGL ES 3.0", "Intel", "Intel(R) UHD Graphics").failure);
}

TEST(skia_audio_display_contract, software_and_remote_gl_renderers_are_rejected) {
	EXPECT_EQ(SkiaGlDeviceFailure::SoftwareRendererUnsupported,
		audio::ValidateGlRenderer("4.6", "Microsoft Corporation", "GDI Generic").failure);
	EXPECT_EQ(SkiaGlDeviceFailure::SoftwareRendererUnsupported,
		audio::ValidateGlRenderer("4.6 Mesa", "Mesa", "llvmpipe (LLVM 20.1.0, 256 bits)").failure);
	EXPECT_EQ(SkiaGlDeviceFailure::SoftwareRendererUnsupported,
		audio::ValidateGlRenderer("4.6", "Google Inc.", "ANGLE (Microsoft Basic Render Driver)").failure);
}

TEST(skia_audio_display_contract, desktop_gl_hardware_is_accepted_from_2_0) {
	EXPECT_EQ(SkiaGlDeviceFailure::None,
		audio::ValidateGlRenderer("2.0", "Intel", "Intel(R) UHD Graphics").failure);
	EXPECT_EQ(SkiaGlDeviceFailure::None,
		audio::ValidateGlRenderer("4.6.0 NVIDIA 591.86", "NVIDIA Corporation", "NVIDIA GeForce RTX 2080 Ti").failure);
}

TEST(skia_audio_display_contract, audio_failure_injection_parser_is_exact) {
	EXPECT_EQ(audio::FailureInjection::None, audio::ParseFailureInjection(""));
	EXPECT_EQ(audio::FailureInjection::None, audio::ParseFailureInjection("none"));
	EXPECT_EQ(audio::FailureInjection::ContextInitialization, audio::ParseFailureInjection("context-init"));
	EXPECT_EQ(audio::FailureInjection::FrameBegin, audio::ParseFailureInjection("frame-begin"));
	EXPECT_EQ(audio::FailureInjection::FlushSubmit, audio::ParseFailureInjection("flush-submit"));
	EXPECT_EQ(audio::FailureInjection::Unsupported, audio::ParseFailureInjection("flush"));
}

TEST(skia_audio_display_contract, deferred_failure_frame_parser_accepts_only_positive_exact_integers) {
	EXPECT_EQ(0, audio::ParseFailureInjectionAfterContentFrames(""));
	EXPECT_EQ(0, audio::ParseFailureInjectionAfterContentFrames("0"));
	EXPECT_EQ(1, audio::ParseFailureInjectionAfterContentFrames("1"));
	EXPECT_EQ(32, audio::ParseFailureInjectionAfterContentFrames("32"));
	EXPECT_EQ(0, audio::ParseFailureInjectionAfterContentFrames("-1"));
	EXPECT_EQ(0, audio::ParseFailureInjectionAfterContentFrames("2x"));
	EXPECT_EQ(0, audio::ParseFailureInjectionAfterContentFrames("18446744073709551616"));
}

TEST(skia_audio_display_contract, frame_target_and_surface_key_require_exact_generation_and_size) {
	audio::FrameTarget target;
	target.context_generation = 7;
	target.width = 1920;
	target.height = 240;
	target.stencil_bits = 8;

	auto const valid = audio::ValidateFrameTarget(target, 7);
	EXPECT_TRUE(valid.valid) << valid.detail;
	EXPECT_FALSE(audio::ValidateFrameTarget(target, 8).valid);

	auto const first = audio::MakeSurfaceKey(target);
	EXPECT_EQ(first, audio::MakeSurfaceKey(target));
	target.width = 3840;
	EXPECT_NE(first, audio::MakeSurfaceKey(target));
}

TEST(skia_audio_display_contract, startup_failure_switches_to_wx_without_prompting) {
	EXPECT_TRUE(audio::ShouldSwitchToWx(false, [] {
		ADD_FAILURE() << "A failure before the first content frame must not prompt";
		return false;
	}));
}

TEST(skia_audio_display_contract, runtime_failure_respects_the_users_choice) {
	for (bool const accept : { false, true }) {
		int prompts = 0;
		EXPECT_EQ(accept, audio::ShouldSwitchToWx(true, [&] {
			++prompts;
			return accept;
		}));
		EXPECT_EQ(1, prompts);
	}
}

TEST(skia_audio_display_contract, full_frame_retention_is_limited_to_active_scrollbar_drag) {
	EXPECT_TRUE(audio::ShouldRetainLastCompleteContentFrame(false, true));
	EXPECT_FALSE(audio::ShouldRetainLastCompleteContentFrame(false, false));
	EXPECT_FALSE(audio::ShouldRetainLastCompleteContentFrame(true, true));
}

TEST(skia_audio_display_contract, cursor_update_is_overlay_only) {
	audio::Revisions current;
	auto const plan = audio::PlanTransition(current, audio::Change::Cursor);
	EXPECT_EQ(current.cursor + 1, plan.next.cursor);
	EXPECT_EQ(current.content, plan.next.content);
	EXPECT_EQ(current.analysis, plan.next.analysis);
	EXPECT_EQ(audio::Layer::Cursor, plan.dirty_layers);
	EXPECT_FALSE(plan.invalidate_analysis_tiles);
	EXPECT_FALSE(plan.invalidate_gpu_content_tiles);
	EXPECT_FALSE(plan.request_visible_tiles);
}

TEST(skia_audio_display_contract, content_ready_invalidates_only_the_retained_base) {
	audio::Revisions current;
	auto const plan = audio::PlanTransition(current, audio::Change::ContentReady);
	EXPECT_EQ(current.content + 1, plan.next.content);
	EXPECT_EQ(current.analysis, plan.next.analysis);
	EXPECT_EQ(current.viewport, plan.next.viewport);
	EXPECT_EQ(audio::Layer::Content, plan.dirty_layers);
	EXPECT_FALSE(plan.invalidate_analysis_tiles);
	EXPECT_FALSE(plan.invalidate_gpu_content_tiles);
	EXPECT_FALSE(plan.request_visible_tiles);
}

TEST(skia_audio_display_contract, marker_update_does_not_touch_content) {
	audio::Revisions current;
	auto const plan = audio::PlanTransition(current, audio::Change::Marker);
	EXPECT_EQ(current.marker + 1, plan.next.marker);
	EXPECT_EQ(current.content, plan.next.content);
	EXPECT_EQ(current.analysis, plan.next.analysis);
	EXPECT_EQ(audio::Layer::Marker, plan.dirty_layers);
}

TEST(skia_audio_display_contract, retained_overlay_accepts_only_marker_and_cursor_layers) {
	EXPECT_TRUE(audio::CanRenderRetainedOverlay(audio::Layer::Cursor));
	EXPECT_TRUE(audio::CanRenderRetainedOverlay(audio::Layer::Marker));
	EXPECT_TRUE(audio::CanRenderRetainedOverlay(audio::Layer::Marker | audio::Layer::Cursor));
	EXPECT_FALSE(audio::CanRenderRetainedOverlay(audio::Layer::None));
	EXPECT_FALSE(audio::CanRenderRetainedOverlay(audio::Layer::Content | audio::Layer::Cursor));
	EXPECT_FALSE(audio::CanRenderRetainedOverlay(audio::Layer::Style | audio::Layer::Marker));
	EXPECT_FALSE(audio::CanRenderRetainedOverlay(audio::Layer::Chrome | audio::Layer::Cursor));
}

TEST(skia_audio_display_contract, scroll_recomposes_without_invalidating_tiles) {
	audio::Revisions current;
	auto const plan = audio::PlanTransition(current, audio::Change::Scroll);
	EXPECT_EQ(current.viewport + 1, plan.next.viewport);
	EXPECT_EQ(current.analysis, plan.next.analysis);
	EXPECT_EQ(current.content, plan.next.content);
	EXPECT_EQ(audio::Layer::All, plan.dirty_layers);
	EXPECT_TRUE(plan.request_visible_tiles);
	EXPECT_FALSE(plan.invalidate_analysis_tiles);
	EXPECT_FALSE(plan.invalidate_gpu_content_tiles);
}

TEST(skia_audio_display_contract, presentation_changes_do_not_reanalyze_audio) {
	for (auto const change : { audio::Change::Amplitude, audio::Change::Palette, audio::Change::Style }) {
		audio::Revisions current;
		auto const plan = audio::PlanTransition(current, change);
		EXPECT_EQ(current.analysis, plan.next.analysis);
		EXPECT_FALSE(plan.invalidate_analysis_tiles);
		EXPECT_FALSE(plan.invalidate_gpu_content_tiles);
	}
}

TEST(skia_audio_display_contract, zoom_invalidates_analysis_and_content_tiles) {
	audio::Revisions current;
	auto const plan = audio::PlanTransition(current, audio::Change::Zoom);
	EXPECT_EQ(current.analysis + 1, plan.next.analysis);
	EXPECT_EQ(current.viewport + 1, plan.next.viewport);
	EXPECT_EQ(current.content + 1, plan.next.content);
	EXPECT_TRUE(plan.invalidate_analysis_tiles);
	EXPECT_TRUE(plan.invalidate_gpu_content_tiles);
	EXPECT_TRUE(plan.request_visible_tiles);
}

TEST(skia_audio_display_contract, provider_replacement_invalidates_every_layer) {
	audio::Revisions current;
	auto const plan = audio::PlanTransition(current, audio::Change::Provider);
	EXPECT_EQ(audio::Layer::All, plan.dirty_layers);
	EXPECT_NE(current.provider, plan.next.provider);
	EXPECT_NE(current.analysis, plan.next.analysis);
	EXPECT_NE(current.viewport, plan.next.viewport);
	EXPECT_TRUE(plan.invalidate_analysis_tiles);
	EXPECT_TRUE(plan.invalidate_gpu_content_tiles);
	EXPECT_TRUE(plan.invalidate_text_cache);
}

TEST(skia_audio_display_contract, resize_recreates_surface_without_reanalysis) {
	audio::Revisions current;
	auto const plan = audio::PlanTransition(current, audio::Change::Resize);
	EXPECT_TRUE(plan.recreate_surface);
	EXPECT_TRUE(plan.request_visible_tiles);
	EXPECT_EQ(current.analysis, plan.next.analysis);
	EXPECT_FALSE(plan.invalidate_analysis_tiles);
}

TEST(skia_audio_display_contract, focus_chrome_change_preserves_content_and_cursor_revisions) {
	audio::Revisions current;
	auto const plan = audio::PlanTransition(current, audio::Change::Chrome);
	EXPECT_EQ(current.content, plan.next.content);
	EXPECT_EQ(current.analysis, plan.next.analysis);
	EXPECT_EQ(current.cursor, plan.next.cursor);
	EXPECT_EQ(current.chrome + 1, plan.next.chrome);
	EXPECT_EQ(audio::Layer::Chrome, plan.dirty_layers);
	EXPECT_TRUE(plan.invalidate_text_cache);
	EXPECT_FALSE(plan.request_visible_tiles);
}

TEST(skia_audio_display_contract, dpi_change_rebuilds_scale_dependent_analysis_and_device_layers) {
	audio::Revisions current;
	auto const plan = audio::PlanTransition(current, audio::Change::Dpi);
	EXPECT_EQ(current.analysis + 1, plan.next.analysis);
	EXPECT_EQ(current.cursor + 1, plan.next.cursor);
	EXPECT_EQ(audio::Layer::All, plan.dirty_layers);
	EXPECT_TRUE(plan.invalidate_analysis_tiles);
	EXPECT_TRUE(plan.invalidate_gpu_content_tiles);
	EXPECT_TRUE(plan.invalidate_text_cache);
	EXPECT_TRUE(plan.request_visible_tiles);
	EXPECT_TRUE(plan.recreate_surface);
}
