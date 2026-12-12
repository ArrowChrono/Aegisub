// Copyright (c) 2026, Aegisub contributors
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.

#pragma once

#include <vector>

namespace aegisub::grid {

struct GridLayoutInput {
	int client_width = 0;
	int client_height = 0;
	int vertical_scrollbar_width = 0;
	int line_height = 1;
	int row_count = 0;
	int first_visible_row = 0;
};

struct GridLayout {
	int client_width = 0;
	int client_height = 0;
	int grid_width = 0;
	int rows_per_screen = 0;
	int rows_to_draw = 0;
	int line_height = 1;
};

GridLayout CalculateGridLayout(GridLayoutInput const& input);

struct GridUpdateRect {
	int x, y, width, height;
};

/// Half-open screen rows, excluding the header. Adjacent rows with the
/// same dirty columns can share a single projection request.
struct GridPaintBand {
	int first, end;
	std::vector<char> columns;
	bool fold = false;
	bool operator==(GridPaintBand const&) const = default;
};

struct GridPaintPlan {
	bool any = false;
	bool header = false;
	std::vector<char> header_columns;
	std::vector<GridPaintBand> bands;
	std::vector<int> horizontal_lines;
};

GridPaintPlan CalculateGridPaintPlan(GridLayout const& layout, int fold_width,
	std::vector<int> const& column_widths, std::vector<GridUpdateRect> const& updates);

} // namespace aegisub::grid
