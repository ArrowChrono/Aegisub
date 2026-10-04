#pragma once

#include <libaegisub/color.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

struct VideoFrame;

namespace vl::presentation::controls {
class GuiWindow;
}

namespace aegisub::gacui {

// Where the magnifier reads and floats. The pixel is in raw-frame storage
// coordinates, so it names the pixels that get drawn rather than the letterboxed
// image the pointer crossed; the screen position is in device pixels.
struct VideoColorZoomTarget {
	int x = 0;
	int y = 0;
	int screen_x = 0;
	int screen_y = 0;
};

// The magnifier that follows the pointer while a colour pick waits: a borderless
// window that never takes the keyboard, drawing the source pixels around the one
// under the pointer and naming both that pixel and the colour a click would
// write. It reads one cached frame, so a presented frame while playback is
// stopped steps the grid and a playing video leaves it frozen with a note.
class VideoColorZoom final {
	class Impl;
	std::unique_ptr<Impl> impl;

	public:
	explicit VideoColorZoom(std::function<void(std::exception_ptr)> report_error);
	~VideoColorZoom();

	VideoColorZoom(VideoColorZoom const&) = delete;
	VideoColorZoom& operator=(VideoColorZoom const&) = delete;

	// Replace the frame the grid reads. Nothing is drawn until a pointer arrives.
	void SetFrame(std::shared_ptr<VideoFrame> frame);

	// Draw the cached frame at the target and float beside it.
	void ShowAt(VideoColorZoomTarget const& target, bool frozen);

	// Take the magnifier away, keeping the cached frame.
	void Hide();

	// The floating window, or null while it has never been shown.
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetWindow() const;
	// What the badge under the grid says: the centre pixel, the colour a click
	// writes, and a note when playback froze the cache.
	[[nodiscard]] std::string DebugBadgeText() const;
	// The grid the window draws, in storage order and empty before any is read.
	[[nodiscard]] std::vector<agi::Color> const& DebugGrid() const;
};

}
