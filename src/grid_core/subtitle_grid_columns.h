#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace aegisub::grid {

enum class SubtitleGridColumn : std::uint8_t { Line,
											   Layer,
											   Start,
											   End,
											   Cps,
											   Style,
											   Actor,
											   Effect,
											   MarginLeft,
											   MarginRight,
											   MarginVertical,
											   Text,
											   Count };
inline constexpr std::size_t SubtitleGridColumnCount = static_cast<std::size_t>(SubtitleGridColumn::Count);
using SubtitleGridWidths = std::array<int, SubtitleGridColumnCount>;
using SubtitleGridVisibility = std::array<bool, SubtitleGridColumnCount>;
inline constexpr SubtitleGridVisibility AllSubtitleGridColumnsVisible = [] {
	SubtitleGridVisibility result{};
	result.fill(true);
	return result;
}();

SubtitleGridVisibility NormalizeSubtitleGridColumnVisibility(std::vector<bool> const& values);

SubtitleGridWidths AllocateSubtitleGridColumns(SubtitleGridWidths intrinsic,
											   SubtitleGridWidths const& minimum, SubtitleGridVisibility const& manual, int viewport_width,
											   SubtitleGridVisibility const& visible = AllSubtitleGridColumnsVisible);

}
