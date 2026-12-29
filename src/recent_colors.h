#pragma once

#include <libaegisub/color.h>
#include <libaegisub/option.h>
#include <libaegisub/option_value.h>

#include <algorithm>
#include <utility>
#include <vector>

namespace recent_colors {
inline constexpr char key[] = "Tool/Colour Picker/Recent Colours";
inline constexpr int columns = 8;
inline constexpr int rows = 4;

inline void Add(agi::Options& options, agi::Color color) {
	auto *history = options.Get(key);
	auto colors = history->GetListColor();
	std::erase(colors, color);
	colors.insert(colors.begin(), color);
	if (colors.size() > columns * rows)
		colors.resize(columns * rows);
	history->SetListColor(std::move(colors));
}
}
