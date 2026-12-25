#include "gray_convert.h"

#include <algorithm>
#include <cstddef>

namespace aegisub::video_analysis {
bool BgraToGray(BgraView const& src, GrayPatch& out) {
	return BgraToGray(src, {.w = src.width, .h = src.height}, out);
}

bool BgraToGray(BgraView const& src, RoiRect roi, GrayPatch& out) {
	if (!src.data || src.width <= 0 || src.height <= 0 || src.stride < int64_t{src.width} * 4)
		return false;

	int const width = std::max(roi.w, 0);
	int const height = std::max(roi.h, 0);
	if (height && static_cast<size_t>(width) > out.gray.max_size() / height)
		return false;
	out.gray.resize(static_cast<size_t>(width) * height);
	out.origin_x = roi.x;
	out.origin_y = roi.y;
	out.width = out.stride = width;
	out.height = height;
	if (!width || !height) return true;

	// Clip in patch coordinates. Subtract in wide arithmetic so even a
	// completely offscreen origin cannot overflow a row or column endpoint.
	auto clip = [](int edge, int origin, int size) {
		return static_cast<int>(std::clamp<int64_t>(int64_t{edge} - origin, 0, size));
	};
	int const left = clip(0, roi.x, width);
	int const right = clip(src.width, roi.x, width);
	int const top = clip(0, roi.y, height);
	int const bottom = clip(src.height, roi.y, height);
	if (left == right || top == bottom) {
		std::ranges::fill(out.gray, 128);
		return true;
	}
	for (int y = top; y < bottom; ++y) {
		int const physical = LogicalRowToPhysicalRow(roi.y + y, src.height, src.flipped);
		auto const *row = src.data + int64_t{physical} * src.stride;
		auto *dest = out.gray.data() + static_cast<size_t>(y) * width;
		for (int x = left; x < right; ++x)
			dest[x] = BgraPixelToGray(row + static_cast<size_t>(roi.x + x) * 4);
	}
	if (left == 0 && right == width && top == 0 && bottom == height) return true;

	uint64_t sum = 0;
	for (int y = top; y < bottom; ++y) {
		auto const *row = out.gray.data() + static_cast<size_t>(y) * width;
		for (int x = left; x < right; ++x) sum += row[x];
	}
	auto const count = static_cast<size_t>(right - left) * (bottom - top);
	auto const fill = static_cast<std::uint8_t>((sum + count / 2) / count);
	for (int y = 0; y < height; ++y) {
		auto *row = out.gray.data() + static_cast<size_t>(y) * width;
		if (y < top || y >= bottom) {
			std::fill_n(row, width, fill);
		}
		else {
			std::fill_n(row, left, fill);
			std::fill(row + right, row + width, fill);
		}
	}
	return true;
}
} // namespace aegisub::video_analysis
