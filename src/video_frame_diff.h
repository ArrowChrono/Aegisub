#pragma once
#include <cstddef>
#include <optional>

struct VideoFrame;
// Visible BGR changes in logical row order, with half-open storage bounds.
struct FrameDiff {
	struct Bounds {
		int left, top, right, bottom;
	};
	int width, height;
	size_t changed_pixels = 0;
	std::optional<Bounds> bounds;
};
[[nodiscard]] FrameDiff DiffVideoFrames(VideoFrame const& background, VideoFrame const& composite);
