#pragma once

#include <libaegisub/color.h>

#include <functional>
#include <optional>
#include <string>

namespace aegisub::gacui {

// A colour sampled out of the video frame that is on screen. The coordinates are
// storage pixels of the raw frame, so they name the pixels that were read rather
// than the letterboxed image the pointer crossed.
struct VideoColorSample {
	agi::Color color;
	int frame = -1;
	int x = 0;
	int y = 0;
	// The shared picker's region statistics, reported beside the colour so an
	// unstable sample reads as one instead of looking like an exact answer.
	int pixels = 0;
	int region_width = 0;
	int region_height = 0;
	double confidence = 0;
	bool edge_snapped = false;
	bool fallback = false;
	bool capped = false;
};

// How an armed pick ended. A cancelled pick carries neither a colour nor a
// message; a failed one explains itself, so the edit box never reports a colour
// that was never sampled.
struct VideoColorPickResult {
	std::optional<VideoColorSample> sample;
	std::string message;
};

using VideoColorPickCallback = std::function<void(VideoColorPickResult const&)>;

}
