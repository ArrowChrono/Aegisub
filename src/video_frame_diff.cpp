#include "video_frame_diff.h"
#include "video_analysis/frame.h"
#include "video_frame.h"
#include <algorithm>
#include <stdexcept>
#include <utility>

FrameDiff DiffVideoFrames(VideoFrame const& background, VideoFrame const& composite) {
	auto valid = [](VideoFrame const& frame) {
		return frame.width && frame.height && std::in_range<int>(frame.width) && std::in_range<int>(frame.height) && frame.width <= frame.pitch / 4 && frame.height <= frame.data.size() / frame.pitch;
	};
	if (background.width != composite.width || background.height != composite.height || !valid(background) || !valid(composite))
		throw std::invalid_argument("invalid_frame");
	FrameDiff result{.width = static_cast<int>(composite.width), .height = static_cast<int>(composite.height)};
	FrameDiff::Bounds bounds{.left = result.width, .top = result.height, .right = 0, .bottom = 0};
	for (int y = 0; y < result.height; ++y) {
		auto row = [&](VideoFrame const& frame) {
			auto offset = aegisub::video_analysis::LogicalRowToPhysicalRow(y, result.height, frame.flipped) * frame.pitch;
			return frame.data.data() + offset;
		};
		auto const *before = row(background);
		auto const *after = row(composite);
		for (int x = 0; x < result.width; ++x, before += 4, after += 4) {
			if (std::equal(before, before + 3, after)) continue;
			++result.changed_pixels;
			bounds.left = std::min(bounds.left, x);
			bounds.top = std::min(bounds.top, y);
			bounds.right = std::max(bounds.right, x + 1);
			bounds.bottom = y + 1;
		}
	}
	if (result.changed_pixels != 0) result.bounds = bounds;
	return result;
}
