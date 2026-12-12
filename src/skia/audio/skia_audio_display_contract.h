#pragma once

#include "../skia_gl_contract.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace aegisub::skia::audio {

bool ShouldCreateSkiaWidget(bool runtime_requested, bool presenter_available);

struct GlRendererValidation {
	SkiaGlDeviceFailure failure = SkiaGlDeviceFailure::None;
	std::string detail;
};

GlRendererValidation ValidateGlRenderer(std::string_view version, std::string_view vendor, std::string_view renderer);
bool ShouldSwitchToWx(bool content_frame_presented, std::function<bool()> const& confirm);
bool ShouldRetainLastCompleteContentFrame(
	bool content_viewport_complete,
	bool scrollbar_dragging) noexcept;

enum class FailureInjection {
	None,
	ContextActivation,
	LegacyGl,
	SoftwareGl,
	ContextInitialization,
	FrameBegin,
	FlushSubmit,
	Unsupported,
};

FailureInjection ParseFailureInjection(std::string_view value) noexcept;
std::uint64_t ParseFailureInjectionAfterContentFrames(std::string_view value) noexcept;

struct FrameTarget {
	std::uint64_t context_generation = 0;
	int width = 0;
	int height = 0;
	int sample_count = 0;
	int stencil_bits = 0;
	unsigned int framebuffer_id = 0;
	bool bottom_left_origin = true;
};

struct FrameTargetValidation {
	bool valid = false;
	std::string detail;
};

FrameTargetValidation ValidateFrameTarget(FrameTarget const& target, std::uint64_t context_generation);

struct SurfaceKey {
	std::uint64_t context_generation = 0;
	int width = 0;
	int height = 0;
	int sample_count = 0;
	int stencil_bits = 0;
	unsigned int framebuffer_id = 0;
	bool bottom_left_origin = true;

	friend bool operator==(SurfaceKey const&, SurfaceKey const&) = default;
};

SurfaceKey MakeSurfaceKey(FrameTarget const& target);

// Production invalidation model shared by the display's retained-frame
// scheduler and contract tests.
enum class Layer : uint32_t {
	None = 0,
	Content = 1u << 0,
	Style = 1u << 1,
	Marker = 1u << 2,
	Cursor = 1u << 3,
	Chrome = 1u << 4,
	All = (1u << 5) - 1,
};

constexpr Layer operator|(Layer lhs, Layer rhs) {
	return static_cast<Layer>(static_cast<uint32_t>(lhs) | static_cast<uint32_t>(rhs));
}

constexpr Layer operator&(Layer lhs, Layer rhs) {
	return static_cast<Layer>(static_cast<uint32_t>(lhs) & static_cast<uint32_t>(rhs));
}

constexpr bool HasLayer(Layer mask, Layer layer) {
	return (mask & layer) != Layer::None;
}

constexpr bool CanRenderRetainedOverlay(Layer mask) {
	return mask != Layer::None
		&& !HasLayer(mask, Layer::Content)
		&& !HasLayer(mask, Layer::Style)
		&& !HasLayer(mask, Layer::Chrome);
}

enum class Change {
	Provider,
	ContentReady,
	AnalysisSettings,
	Zoom,
	Scroll,
	Amplitude,
	Palette,
	Style,
	Marker,
	Cursor,
	Chrome,
	Resize,
	Dpi,
};

struct Revisions {
	uint64_t provider = 1;
	uint64_t analysis = 1;
	uint64_t viewport = 1;
	uint64_t content = 1;
	uint64_t style = 1;
	uint64_t marker = 1;
	uint64_t cursor = 1;
	uint64_t chrome = 1;

	friend bool operator==(Revisions const&, Revisions const&) = default;
};

struct TransitionPlan {
	Revisions next;
	Layer dirty_layers = Layer::None;
	bool invalidate_analysis_tiles = false;
	bool invalidate_gpu_content_tiles = false;
	bool invalidate_text_cache = false;
	bool request_visible_tiles = false;
	bool recreate_surface = false;
};

TransitionPlan PlanTransition(Revisions const& current, Change change);

}
