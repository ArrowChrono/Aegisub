#pragma once

#include "AegisubSubtitleGridRow.h"
#include "grid_core/subtitle_grid_columns.h"

#include <libaegisub/ass/time.h>
#include <GacUI.h>

#include <array>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace aegisub::gacui::smoke {

inline bool IsSubtitleGridContentComposition(vl::presentation::compositions::GuiGraphicsComposition *composition) {
	return composition->GetVisible() && dynamic_cast<generated::SubtitleGridFoldGutter *>(composition) == nullptr;
}

inline void CollectSubtitleGridCellLabels(vl::presentation::compositions::GuiGraphicsComposition *composition, std::vector<std::string>& labels) {
	if (!IsSubtitleGridContentComposition(composition))
		return;
	if (auto *label = dynamic_cast<vl::presentation::elements::GuiSolidLabelElement *>(composition->GetOwnedElement().Obj())) {
		auto bytes = vl::wtou8(label->GetText());
		labels.emplace_back(reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length()));
	}
	for (auto *child : composition->Children())
		CollectSubtitleGridCellLabels(child, labels);
}

template<typename Line>
void RequireSubtitleGridCellLabels(vl::presentation::compositions::GuiGraphicsComposition *style, int row, Line const& line,
								   std::optional<std::string_view> cps) {
	auto margin_label = [](int margin) { return margin == 0 ? std::string{} : std::to_string(margin); };
	std::array const expected{
		std::to_string(row + 1),
		std::to_string(line.layer),
		agi::Time(line.start).GetAssFormatted(),
		agi::Time(line.end).GetAssFormatted(),
		std::string(cps.value_or("")),
		line.style,
		line.actor,
		line.effect,
		margin_label(line.margins[0]),
		margin_label(line.margins[1]),
		margin_label(line.margins[2]),
		line.text,
	};
	static_assert(expected.size() == grid::SubtitleGridColumnCount);
	std::vector<std::string> labels;
	CollectSubtitleGridCellLabels(style, labels);
	if (labels.size() != expected.size())
		throw std::runtime_error("Native grid row " + std::to_string(row + 1) + " has " +
								 std::to_string(labels.size()) + " cells, expected " + std::to_string(expected.size()));

	constexpr auto cps_column = static_cast<std::size_t>(grid::SubtitleGridColumn::Cps);
	for (std::size_t column = 0; column < expected.size(); ++column) {
		if (column == cps_column && !cps)
			continue;
		if (labels[column] != expected[column])
			throw std::runtime_error("Native grid row " + std::to_string(row + 1) + " column " + std::to_string(column + 1) +
									 " has label '" + labels[column] + "', expected '" + expected[column] + "'");
	}
}

}
