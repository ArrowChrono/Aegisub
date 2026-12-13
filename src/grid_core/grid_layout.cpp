// Copyright (c) 2026, Aegisub contributors
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.

#include "grid_layout.h"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace aegisub::grid {

bool ColumnMaximum::Update(int line_id, int contribution) {
	if (contribution > maximum) {
		maximum = contribution;
		first = second = line_id;
	}
	else if (maximum > 0 && contribution == maximum) {
		if (first == second) {
			second = line_id;
		}
	}
	else if (maximum > 0 && (first == line_id || second == line_id)) {
		if (first == second) {
			return false;
		}
		int const remaining = first == line_id ? second : first;
		first = second = remaining;
	}
	return true;
}

int GridColumnWidth(int content, int header) {
	return content > 0 ? 10 + std::max(content, header) : 0;
}

GridLayout CalculateGridLayout(GridLayoutInput const& input) {
	GridLayout layout;
	layout.client_width = std::max(0, input.client_width);
	layout.client_height = std::max(0, input.client_height);

	int const scrollbar_width = std::max(0, input.vertical_scrollbar_width);
	layout.grid_width = std::max(0, layout.client_width - scrollbar_width);

	layout.line_height = std::max(1, input.line_height);
	layout.rows_per_screen = layout.client_height / layout.line_height + 1;

	int const row_count = std::max(0, input.row_count);
	int const first_visible_row = std::clamp(input.first_visible_row, 0, row_count);
	int const remaining_rows = row_count - first_visible_row;
	layout.rows_to_draw = std::clamp(layout.rows_per_screen, 0, remaining_rows);

	return layout;
}

namespace {
void MarkColumns(std::vector<char>& columns, std::vector<int> const& widths, int fold_width, int left, int right) {
	columns.resize(widths.size());
	int64_t x = fold_width;
	for (size_t i = 0; i < widths.size() && x < right; ++i) {
		if (widths[i] > 0 && left < x + widths[i] && right > x + 1)
			columns[i] = 1;
		x += widths[i];
	}
}

void AppendBand(GridPaintPlan& plan, GridPaintBand& row, int index) {
	if (!row.fold && std::ranges::find(row.columns, 1) == row.columns.end())
		return;
	if (!plan.bands.empty()) {
		auto& last = plan.bands.back();
		if (last.end == index && last.columns == row.columns && last.fold == row.fold) {
			++last.end;
			return;
		}
	}
	row.first = index;
	row.end = index + 1;
	plan.bands.push_back(std::move(row));
}
} // namespace

GridPaintPlan CalculateGridPaintPlan(GridLayout const& layout, int fold_width,
	std::vector<int> const& column_widths, std::vector<GridUpdateRect> const& updates) {
	GridPaintPlan plan;
	int const height = layout.line_height;
	std::vector<GridPaintBand> rows(layout.rows_to_draw);
	std::vector<char> lines(layout.rows_to_draw + 2);
	for (auto const& rect : updates) {
		int const left = std::max(0, rect.x);
		int const top = std::max(0, rect.y);
		auto const right = std::min<int64_t>(layout.grid_width, int64_t{rect.x} + rect.width);
		auto const bottom = std::min<int64_t>(layout.client_height, int64_t{rect.y} + rect.height);
		if (left >= right || top >= bottom)
			continue;
		plan.any = true;
		if (top < height) {
			plan.header = true;
			MarkColumns(plan.header_columns, column_widths, fold_width, left, static_cast<int>(right));
		}

		// The first pixel on each row belongs to the shared horizontal rule.
		// A one-pixel exposure must restore the rule without laying out either row.
		int const last = std::min(layout.rows_to_draw + 1, static_cast<int>((bottom - 1) / height));
		for (int i = std::max(1, top / height); i <= last; ++i) {
			int const y = i * height;
			if (y >= top) lines[i] = 1;
			if (i > layout.rows_to_draw || bottom <= y + 1)
				continue;
			auto& row = rows[i - 1];
			if (left < fold_width && right > 1) row.fold = true;
			MarkColumns(row.columns, column_widths, fold_width, left, static_cast<int>(right));
		}
	}
	for (int i = 0; i < layout.rows_to_draw; ++i)
		AppendBand(plan, rows[i], i);
	for (int i = 1; i <= layout.rows_to_draw + 1; ++i) {
		if (lines[i] != 0) plan.horizontal_lines.push_back(i * height);
	}
	return plan;
}

} // namespace aegisub::grid
