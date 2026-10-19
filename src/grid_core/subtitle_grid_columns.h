#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace aegisub::grid {

enum class SubtitleGridColumn : std::uint8_t { Line,
											   Layer,
											   Start,
											   End,
											   Cps,
											   Style,
											   Actor,
											   Text,
											   Count };
inline constexpr std::size_t SubtitleGridColumnCount = static_cast<std::size_t>(SubtitleGridColumn::Count);
using SubtitleGridWidths = std::array<int, SubtitleGridColumnCount>;

SubtitleGridWidths AllocateSubtitleGridColumns(SubtitleGridWidths intrinsic,
											   SubtitleGridWidths const& minimum, std::array<bool, SubtitleGridColumnCount> const& manual, int viewport_width);

}
