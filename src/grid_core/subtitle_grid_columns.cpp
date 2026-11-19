#include "subtitle_grid_columns.h"

#include <algorithm>
#include <cstdint>
#include <numeric>

namespace aegisub::grid {

SubtitleGridVisibility NormalizeSubtitleGridColumnVisibility(std::vector<bool> const& values) {
	auto result = AllSubtitleGridColumnsVisible;
	for (std::size_t i = 0; i < std::min(values.size(), result.size()); ++i)
		result[i] = values[i];
	result[static_cast<std::size_t>(SubtitleGridColumn::Text)] = true;
	return result;
}

SubtitleGridWidths AllocateSubtitleGridColumns(SubtitleGridWidths intrinsic,
											   SubtitleGridWidths const& minimum, SubtitleGridVisibility const& manual, int viewport_width,
											   SubtitleGridVisibility const& visible) {
	constexpr auto style = static_cast<std::size_t>(SubtitleGridColumn::Style);
	constexpr auto actor = static_cast<std::size_t>(SubtitleGridColumn::Actor);
	constexpr auto text = static_cast<std::size_t>(SubtitleGridColumn::Text);
	for (std::size_t i = 0; i < intrinsic.size(); ++i) {
		if (!visible[i])
			intrinsic[i] = 0;
		else if (!manual[i])
			intrinsic[i] = std::max(intrinsic[i], minimum[i]);
	}
	if (!manual[text])
		intrinsic[text] = minimum[text];
	auto total = std::accumulate(intrinsic.begin(), intrinsic.end(), std::int64_t{});
	std::int64_t style_capacity = !visible[style] || manual[style] ? 0 : intrinsic[style] - minimum[style];
	std::int64_t actor_capacity = !visible[actor] || manual[actor] ? 0 : intrinsic[actor] - minimum[actor];
	auto capacity = style_capacity + actor_capacity;
	auto deficit = std::clamp(total - viewport_width, std::int64_t{}, capacity);
	if (capacity) {
		auto style_shrink = deficit * style_capacity / capacity;
		intrinsic[style] -= static_cast<int>(style_shrink);
		intrinsic[actor] -= static_cast<int>(deficit - style_shrink);
		total -= deficit;
	}
	if (!manual[text] && total < viewport_width)
		intrinsic[text] += static_cast<int>(viewport_width - total);
	return intrinsic;
}

}
