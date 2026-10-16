#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace aegisub::gacui {

// The wx SecondsMarkerProvider uses every whole second in [start, end), not
// the time ruler's adaptive ticks. Collapse only after projecting to the output
// pixel grid. Work and storage stay bounded by the visible width even for a
// viewport containing many seconds in one column.
inline std::vector<int> BuildAudioSecondsColumns(std::int64_t start, std::int64_t end, int width) {
	std::vector<int> columns;
	if (start < 0 || end <= start || width <= 0)
		return columns;
	auto const span = end - start;
	auto const first = (1000 - start % 1000) % 1000;
	if (first >= span)
		return columns;
	auto const count = (span - 1 - first) / 1000 + 1;
	auto project = [&](std::int64_t index) {
		auto const offset = first + index * 1000;
		return static_cast<int>(std::floor(static_cast<long double>(offset) * width / span));
	};
	columns.reserve(static_cast<std::size_t>(std::min<std::int64_t>(count, width)));
	if (count <= width) {
		for (std::int64_t index = 0; index < count; ++index) {
			auto const pixel = project(index);
			if (pixel < width && (columns.empty() || columns.back() != pixel))
				columns.push_back(pixel);
		}
	}
	else {
		for (int pixel = 0; pixel < width; ++pixel) {
			// Check the seconds immediately below/above this column's left
			// edge. Relative offsets avoid cancellation at large start times.
			auto const edge = (static_cast<long double>(span) * pixel / width - first) / 1000;
			auto const index = static_cast<std::int64_t>(std::clamp(std::floor(edge), 0.0L, static_cast<long double>(count - 1)));
			if (project(index) == pixel || (index + 1 < count && project(index + 1) == pixel))
				columns.push_back(pixel);
		}
	}
	return columns;
}

}
