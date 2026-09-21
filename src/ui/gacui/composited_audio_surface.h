#pragma once

#include "composited_gl_surface.h"
#include "skia/audio/skia_audio_presenter.h"

#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace aegisub::gacui {

struct CompositedAudioSurfaceSnapshot {
	CompositedGlSurfaceSnapshot surface;
	std::uint64_t renderer_generation = 0;
	bool has_content = false;
	// Metrics belong to the current Presenter instance, reset on output resize.
	aegisub::skia::audio::PresenterMetrics presenter;
};

// UI-thread-only adapter for the existing Skia audio presenter. The caller
// supplies an immutable-content frame in output-device pixel coordinates and
// rebuilds its geometry/band plan after a viewport or DPI change. No provider
// access, analysis, playback, or independent swap takes place here.
// The native window and composition must outlive the adapter; destroying the
// HWND first is supported for teardown, but subsequent content operations fail.
class CompositedAudioSurface final {
	class Impl;
	std::unique_ptr<Impl> impl;

	public:
	using PrepareFrame = std::function<std::optional<aegisub::skia::audio::ContentFrame>(CompositedGlLayout const&)>;
	CompositedAudioSurface(vl::presentation::controls::GuiWindow& window,
						   vl::presentation::compositions::GuiBoundsComposition& composition,
						   std::function<void(std::exception_ptr)> report_error, PrepareFrame prepare = {});
	~CompositedAudioSurface();
	CompositedAudioSurface(CompositedAudioSurface const&) = delete;
	CompositedAudioSurface& operator=(CompositedAudioSurface const&) = delete;

	void Present(aegisub::skia::audio::ContentFrame frame);
	void Clear();
	void Invalidate();
	// Retire cached GPU content during the next locked render, never from this call.
	void ResetContent();
	[[nodiscard]] CompositedAudioSurfaceSnapshot DebugSnapshot() const;
	[[nodiscard]] std::uint64_t DebugInteropRenderCount() const;
	// Diagnostic only: last completed output, top-left RGBA8. Never requests
	// another draw or reads pixels during the ordinary presentation path.
	std::vector<unsigned char> CaptureRgba();
};

}
