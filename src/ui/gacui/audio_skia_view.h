#pragma once

#include "audio_content.h"
#include "composited_gl_surface.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace aegisub::skia::audio {
struct ContentFrame;
struct PresenterMetrics;
}

namespace aegisub::gacui {

struct AudioWaveformSnapshot;
struct AudioSessionSnapshot;

struct AudioSkiaViewSnapshot {
	CompositedGlSurfaceSnapshot surface;
	std::shared_ptr<skia::audio::ContentFrame const> frame;
	skia::audio::FrameViewport viewport;
	std::uint64_t request_id = 0;
	std::uint64_t source_generation = 0;
	std::uint64_t renderer_generation = 0;
	std::shared_ptr<skia::audio::PresenterMetrics const> presenter;
	bool pending = false;
	std::string error;
};

// UI-only drawing adapter. AudioWaveform retains input/capture/timing behavior;
// this view maps its millisecond viewport to the actual composed device pixels.
// Provider requests/cancellation and error callbacks are coalesced and posted
// outside rendering. The window, empty composition and callback owners must
// outlive this object. Its header exposes no Ganesh or platform GPU types.
class AudioSkiaView final {
	class Impl;
	std::unique_ptr<Impl> impl;

	public:
	AudioSkiaView(vl::presentation::controls::GuiWindow& window,
				  vl::presentation::compositions::GuiBoundsComposition& composition,
				  std::function<std::uint64_t(AudioContentRequest)> request_content,
				  std::function<void()> cancel_content,
				  std::function<void(std::string const&)> display_error);
	~AudioSkiaView();
	AudioSkiaView(AudioSkiaView const&) = delete;
	AudioSkiaView& operator=(AudioSkiaView const&) = delete;

	void Refresh(AudioWaveformSnapshot const& view, AudioSessionSnapshot const& audio);
	void SetContent(AudioContentDataSnapshot const& content);
	void RefreshSettings();
	[[nodiscard]] AudioSkiaViewSnapshot DebugSnapshot() const;
	std::vector<unsigned char> CaptureRgba();
};

}
