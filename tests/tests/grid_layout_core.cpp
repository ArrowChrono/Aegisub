#include "../../src/grid_core/grid_layout.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <random>

using aegisub::grid::CalculateGridLayout;
using aegisub::grid::GridLayoutInput;

TEST(grid_layout_core, subtracts_vertical_scrollbar_from_grid_width) {
	auto layout = CalculateGridLayout(GridLayoutInput{
		.client_width = 1166,
		.client_height = 501,
		.vertical_scrollbar_width = 21,
		.line_height = 20,
		.row_count = 100,
		.first_visible_row = 0,
	});

	EXPECT_EQ(1166, layout.client_width);
	EXPECT_EQ(501, layout.client_height);
	EXPECT_EQ(1145, layout.grid_width);
}

TEST(grid_layout_core, includes_one_extra_partially_visible_row) {
	auto layout = CalculateGridLayout(GridLayoutInput{
		.client_width = 400,
		.client_height = 41,
		.vertical_scrollbar_width = 0,
		.line_height = 20,
		.row_count = 100,
		.first_visible_row = 0,
	});

	EXPECT_EQ(3, layout.rows_per_screen);
	EXPECT_EQ(3, layout.rows_to_draw);
}

TEST(grid_layout_core, clamps_rows_to_remaining_dialogue_count) {
	auto layout = CalculateGridLayout(GridLayoutInput{
		.client_width = 400,
		.client_height = 100,
		.vertical_scrollbar_width = 0,
		.line_height = 20,
		.row_count = 3,
		.first_visible_row = 2,
	});

	EXPECT_EQ(6, layout.rows_per_screen);
	EXPECT_EQ(1, layout.rows_to_draw);
}

TEST(grid_layout_core, clamps_degenerate_inputs) {
	auto layout = CalculateGridLayout(GridLayoutInput{
		.client_width = -10,
		.client_height = -20,
		.vertical_scrollbar_width = -5,
		.line_height = 0,
		.row_count = -1,
		.first_visible_row = 7,
	});

	EXPECT_EQ(0, layout.client_width);
	EXPECT_EQ(0, layout.client_height);
	EXPECT_EQ(0, layout.grid_width);
	EXPECT_EQ(1, layout.rows_per_screen);
	EXPECT_EQ(0, layout.rows_to_draw);
}

using aegisub::grid::ColumnMaximum;
using aegisub::grid::GridColumnWidth;

TEST(grid_layout_core, only_losing_the_last_known_positive_maximum_requires_a_scan) {
	ColumnMaximum maximum;
	EXPECT_TRUE(maximum.Update(7, 0));
	EXPECT_EQ(0, GridColumnWidth(maximum.Value(), 35));
	EXPECT_TRUE(maximum.Update(7, 8));
	EXPECT_EQ(45, GridColumnWidth(maximum.Value(), 35));
	EXPECT_TRUE(maximum.Update(7, 42));
	EXPECT_EQ(52, GridColumnWidth(maximum.Value(), 35));
	EXPECT_TRUE(maximum.Update(9, 42));
	EXPECT_TRUE(maximum.Update(7, 6));
	EXPECT_EQ(42, maximum.Value());
	EXPECT_TRUE(maximum.Update(9, 42)); // Different text of the same width is still one source.
	EXPECT_FALSE(maximum.Update(9, 0));
}

TEST(grid_layout_core, edits_match_an_independent_scan_after_ties_reorders_and_deletions) {
	using Row = std::array<int, 4>;
	std::vector<Row> rows(23);
	for (size_t i = 0; i < rows.size(); ++i) rows[i][0] = static_cast<int>(i + 1);
	std::array<ColumnMaximum, 3> maxima;
	auto rescan = [&](size_t column) {
		maxima[column] = {};
		for (auto const& row : rows)
			ASSERT_TRUE(maxima[column].Update(row[0], row[column + 1]));
	};
	std::mt19937 random(0x597031);
	for (int step = 0; step < 1600; ++step) {
		SCOPED_TRACE(step);
		if (step % 31 == 0) std::ranges::shuffle(rows, random);
		if (step % 127 == 126) {
			rows.erase(std::ranges::max_element(rows, {}, [](Row const& row) { return row[1]; }));
			for (size_t col = 0; col < maxima.size(); ++col) rescan(col);
		}
		auto& changed = rows[random() % rows.size()];
		changed[1 + (random() % maxima.size())] = static_cast<int>(random() % 9) * 7;
		int actual_x = 20;
		int expected_x = 20;
		for (size_t col = 0; col < maxima.size(); ++col) {
			if (!maxima[col].Update(changed[0], changed[col + 1])) rescan(col);
			int expected = 0;
			for (auto const& row : rows) expected = std::max(expected, row[col + 1]);
			int const title = 13 + (static_cast<int>(col) * 11);
			EXPECT_EQ(expected, maxima[col].Value());
			actual_x += GridColumnWidth(maxima[col].Value(), title);
			expected_x += expected > 0 ? std::max(title, expected) + 10 : 0;
			EXPECT_EQ(expected_x, actual_x);
		}
	}
}

using aegisub::grid::CalculateGridPaintPlan;
using aegisub::grid::GridPaintBand;

TEST(grid_layout_core, keeps_separated_bands_and_per_band_columns) {
	auto layout = CalculateGridLayout({.client_width = 400, .client_height = 510, .vertical_scrollbar_width = 20,
		.line_height = 20, .row_count = 2000, .first_visible_row = 25});
	auto plan = CalculateGridPaintPlan(layout, 0, {30, 0, 350}, {
		{.x = 31, .y = 480, .width = 100, .height = 24},
		{.x = 1, .y = 80, .width = 20, .height = 24},
		{.x = 2, .y = 91, .width = 1, .height = 30},
		{.x = 8, .y = 121, .width = 1, .height = 1}});
	EXPECT_TRUE(plan.any);
	EXPECT_FALSE(plan.header);
	EXPECT_EQ((std::vector<GridPaintBand>{{3, 6, {1, 0, 0}}, {23, 25, {0, 0, 1}}}), plan.bands);
	EXPECT_EQ((std::vector<int>{80, 100, 120, 480, 500}), plan.horizontal_lines);
}

TEST(grid_layout_core, clips_scrollbar_empty_space_and_offscreen_rectangles) {
	auto layout = CalculateGridLayout({.client_width = 100, .client_height = 90, .vertical_scrollbar_width = 10,
		.line_height = 20, .row_count = 3, .first_visible_row = 2});
	EXPECT_FALSE(CalculateGridPaintPlan(layout, 0, {100}, {
		{.x = 90, .y = 0, .width = 10, .height = 80},
		{.x = -4, .y = 20, .width = 4, .height = 2},
		{.x = 0, .y = 90, .width = 50, .height = 1},
		{.x = 2, .y = 2, .width = 0, .height = 20},
		{.x = 0, .y = -4, .width = 60, .height = 4}}).any);
	auto blank = CalculateGridPaintPlan(layout, 0, {100}, {{.x = 0, .y = 41, .width = 50, .height = 40}});
	EXPECT_TRUE(blank.any);
	EXPECT_TRUE(blank.bands.empty());
	EXPECT_TRUE(blank.horizontal_lines.empty());
	auto end = CalculateGridPaintPlan(layout, 0, {100}, {{.x = -10, .y = 19, .width = 110, .height = 80}});
	EXPECT_TRUE(end.header);
	EXPECT_EQ((std::vector<GridPaintBand>{{0, 1, {1}}}), end.bands);
	EXPECT_EQ((std::vector<int>{20, 40}), end.horizontal_lines);
}

TEST(grid_layout_core, restores_shared_lines_without_submitting_neighbor_text) {
	auto layout = CalculateGridLayout({.client_width = 240, .client_height = 100, .vertical_scrollbar_width = 10,
		.line_height = 20, .row_count = 8, .first_visible_row = 0});
	auto edges = CalculateGridPaintPlan(layout, 0, {230}, {{.x = 0, .y = 20, .width = 230, .height = 1},
		{.x = 0, .y = 60, .width = 230, .height = 1}});
	EXPECT_FALSE(edges.header);
	EXPECT_TRUE(edges.bands.empty());
	EXPECT_EQ((std::vector<int>{20, 60}), edges.horizontal_lines);
	auto row = CalculateGridPaintPlan(layout, 0, {230}, {{.x = 0, .y = 40, .width = 230, .height = 21}});
	EXPECT_EQ((std::vector<GridPaintBand>{{1, 2, {1}}}), row.bands);
	EXPECT_EQ((std::vector<int>{40, 60}), row.horizontal_lines);
}

TEST(grid_layout_core, handles_empty_header_fold_gutter_and_width_changes) {
	auto empty = CalculateGridLayout({.client_width = 100, .client_height = 65, .vertical_scrollbar_width = 10,
		.line_height = 20, .row_count = 0, .first_visible_row = 0});
	auto header = CalculateGridPaintPlan(empty, 10, {20, 100}, {{.x = -5, .y = 0, .width = 26, .height = 65}});
	EXPECT_TRUE(header.header);
	EXPECT_EQ((std::vector<char>{1, 0}), header.header_columns);
	EXPECT_TRUE(header.bands.empty());
	EXPECT_EQ((std::vector<int>{20}), header.horizontal_lines);
	auto narrow = CalculateGridLayout({.client_width = 100, .client_height = 65, .vertical_scrollbar_width = 10,
		.line_height = 20, .row_count = 10, .first_visible_row = 0});
	EXPECT_FALSE(CalculateGridPaintPlan(narrow, 10, {20, 100}, {{.x = 90, .y = 60, .width = 20, .height = 10}}).any);
	auto wide = CalculateGridLayout({.client_width = 120, .client_height = 65, .vertical_scrollbar_width = 10,
		.line_height = 20, .row_count = 10, .first_visible_row = 0});
	auto plan = CalculateGridPaintPlan(wide, 10, {20, 100}, {{.x = 90, .y = 60, .width = 20, .height = 10},
		{.x = 2, .y = 20, .width = 2, .height = 2}});
	EXPECT_EQ((std::vector<GridPaintBand>{{0, 1, {0, 0}, true}, {2, 3, {0, 1}}}), plan.bands);
}
