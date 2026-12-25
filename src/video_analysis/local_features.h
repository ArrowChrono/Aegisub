#pragma once

#include "frame.h"

#include <optional>

namespace aegisub::video_analysis {
// Image boundaries are integers. Pixel (x, y) is centered at (x + .5, y + .5).
struct ImagePoint {
	double x, y;
};
struct LocalEdge {
	ImagePoint first, second;
	double confidence;
};
struct LocalCorner {
	ImagePoint point;
	double confidence;
};

// Sample at most 24 profiles per edge, searching up to 12 storage pixels
// on either side. Confidence is the fraction of supporting profiles.
[[nodiscard]] std::optional<LocalEdge> FindLocalEdge(BgraView const& image, ImagePoint first, ImagePoint second);
// Intersect two supporting lines only within the 24 x 24 window at the vertex.
[[nodiscard]] std::optional<LocalCorner> FindLocalCorner(BgraView const& image, ImagePoint vertex, ImagePoint previous, ImagePoint next);
} // namespace aegisub::video_analysis
