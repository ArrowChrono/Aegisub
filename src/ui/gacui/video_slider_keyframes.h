#pragma once

#include <GacUI.h>

#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <vector>

namespace aegisub::gacui {
struct VideoSessionSnapshot;

// Last native paint, not a prediction of where a future paint will put ticks.
struct VideoSliderKeyframesSnapshot {
	std::uint64_t content_revision = 0, drawn_revision = 0, paint_count = 0;
	std::uint64_t source_generation = 0, keyframe_revision = 0;
	bool visible = false;
	int frame_count = 0;
	int painted_position = -1;
	double handle_ratio = 0.0;
	vl::presentation::Rect bounds, handle;
	double scale_x = 1.0, scale_y = 1.0;
	int pixel_top = 0, pixel_bottom = 0;
	std::vector<int> marker_pixels;
};

// Adds paint behind the existing tracker thumb. The tracker continues to own
// focus, keyboard input, click-to-seek and dragging; this layer cannot hit-test.
class VideoSliderKeyframes {
	class Impl;
	std::unique_ptr<Impl> impl;

	public:
	VideoSliderKeyframes(vl::presentation::controls::GuiScroll& slider, std::function<void(std::exception_ptr)> report_error);
	~VideoSliderKeyframes();
	void Update(VideoSessionSnapshot const& state);
	[[nodiscard]] VideoSliderKeyframesSnapshot const& Snapshot() const;
};
}
