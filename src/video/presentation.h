#pragma once

#include "../render_types.h"
#include <functional>
#include <span>

class VideoOverlayDrawContext;

// UI-thread companion to IVideoRenderer. The host owns the window and RGB
// buffers. Implementations keep only device resources between calls.
class VideoPresentation {
	public:
	using DrawTools = std::function<void(VideoOverlayDrawContext&)>;
	virtual ~VideoPresentation() = default;
	// False means no drawable frame yet. Never claim another swap chain then.
	virtual bool DrawWindow(void *window, RenderViewport const& viewport, int width, int height, float dpi,
							DrawTools const& draw, std::span<unsigned char> capture_rgb) = 0;
	virtual bool PresentWindow() = 0;
	// Top-down packed RGB, video and optional subtitles only.
	virtual void CaptureImage(int width, int height, std::span<unsigned char> rgb) = 0;
};
