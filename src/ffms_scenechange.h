#pragma once

#include "include/aegisub/video_provider.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <limits>

namespace ffms {
// first points to logical row zero. The scanner has already validated the
// provider's writable extent. Row padding outside that extent belongs to it.
inline void CopyScenePlane(uint8_t const *first, int stride, int width, int height,
						   scenechange_provider_plane const& dest) {
	auto const pitch = stride < 0 ? -static_cast<int64_t>(stride) : stride;
	if (!first || width <= 0 || height <= 0 || pitch < width ||
		width > dest.width || height > dest.height ||
		pitch > std::numeric_limits<ptrdiff_t>::max() / height)
		throw VideoDecodeError("FFMS2 returned an invalid SceneChange plane or stride.");

	for (int y = 0; y < height; ++y) {
		auto *row = dest.data + static_cast<ptrdiff_t>(y) * dest.stride;
		std::memcpy(row, first + static_cast<ptrdiff_t>(y) * stride, width);
		std::fill(row + width, row + dest.width, row[width - 1]);
	}
	auto const *last = dest.data + static_cast<ptrdiff_t>(height - 1) * dest.stride;
	for (int y = height; y < dest.height; ++y)
		std::memcpy(dest.data + static_cast<ptrdiff_t>(y) * dest.stride, last, dest.width);
}
}
