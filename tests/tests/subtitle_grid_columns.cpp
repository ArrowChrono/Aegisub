#include "../../src/grid_core/subtitle_grid_columns.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <numeric>

namespace {

using aegisub::grid::AllocateSubtitleGridColumns;
using aegisub::grid::SubtitleGridColumn;
using Widths = std::array<int, 8>;
using ManualWidths = std::array<bool, 8>;

constexpr auto Column(SubtitleGridColumn value) { return static_cast<std::size_t>(value); }
constexpr Widths Intrinsic{45, 40, 100, 100, 55, 200, 160, 120};
constexpr Widths Minimum{30, 35, 50, 50, 40, 50, 50, 120};
constexpr ManualWidths Automatic{};

std::int64_t Total(Widths const& widths) {
	return std::accumulate(widths.begin(), widths.end(), std::int64_t{});
}

void ExpectNumericWidths(Widths const& widths, Widths const& expected) {
	for (auto column : {SubtitleGridColumn::Line, SubtitleGridColumn::Layer,
						SubtitleGridColumn::Start, SubtitleGridColumn::End, SubtitleGridColumn::Cps}) {
		EXPECT_EQ(expected[Column(column)], widths[Column(column)]) << Column(column);
	}
}

}

TEST(subtitle_grid_columns, exact_fit_retains_intrinsic_metadata) {
	EXPECT_EQ(Intrinsic, AllocateSubtitleGridColumns(Intrinsic, Minimum, Automatic, 820));
}

TEST(subtitle_grid_columns, wide_viewport_gives_surplus_only_to_text) {
	Widths expected{45, 40, 100, 100, 55, 200, 160, 300};
	EXPECT_EQ(expected, AllocateSubtitleGridColumns(Intrinsic, Minimum, Automatic, 1000));
	expected[Column(SubtitleGridColumn::Text)] = 121;
	EXPECT_EQ(expected, AllocateSubtitleGridColumns(Intrinsic, Minimum, Automatic, 821));
}

TEST(subtitle_grid_columns, narrow_viewport_overflows_at_metadata_and_text_minima) {
	Widths expected{45, 40, 100, 100, 55, 50, 50, 120};
	for (int viewport : {560, 559, 500, 0}) {
		SCOPED_TRACE(viewport);
		auto actual = AllocateSubtitleGridColumns(Intrinsic, Minimum, Automatic, viewport);
		EXPECT_EQ(expected, actual);
		EXPECT_GE(Total(actual), viewport);
	}
}

TEST(subtitle_grid_columns, flex_columns_shrink_without_clipping_numeric_columns) {
	for (int viewport : {819, 700, 561}) {
		SCOPED_TRACE(viewport);
		auto actual = AllocateSubtitleGridColumns(Intrinsic, Minimum, Automatic, viewport);
		ExpectNumericWidths(actual, Intrinsic);
		for (auto column : {SubtitleGridColumn::Style, SubtitleGridColumn::Actor}) {
			EXPECT_GE(actual[Column(column)], Minimum[Column(column)]);
			EXPECT_LE(actual[Column(column)], Intrinsic[Column(column)]);
		}
		EXPECT_EQ(120, actual[Column(SubtitleGridColumn::Text)]);
		EXPECT_EQ(viewport, Total(actual));
	}
}

TEST(subtitle_grid_columns, manual_metadata_and_text_widths_take_precedence) {
	auto manual = Automatic;
	manual[Column(SubtitleGridColumn::Style)] = true;
	Widths expected{45, 40, 100, 100, 55, 200, 100, 120};
	EXPECT_EQ(expected, AllocateSubtitleGridColumns(Intrinsic, Minimum, manual, 760));

	auto intrinsic = Intrinsic;
	intrinsic[Column(SubtitleGridColumn::Text)] = 180;
	manual[Column(SubtitleGridColumn::Text)] = true;
	expected[Column(SubtitleGridColumn::Actor)] = 80;
	expected[Column(SubtitleGridColumn::Text)] = 180;
	EXPECT_EQ(expected, AllocateSubtitleGridColumns(intrinsic, Minimum, manual, 800));
	EXPECT_EQ(intrinsic, AllocateSubtitleGridColumns(intrinsic, Minimum, manual, 1200));

	manual[Column(SubtitleGridColumn::Actor)] = true;
	EXPECT_EQ(intrinsic, AllocateSubtitleGridColumns(intrinsic, Minimum, manual, 500));
}

TEST(subtitle_grid_columns, manual_metadata_width_survives_new_font_minimum) {
	auto intrinsic = Intrinsic;
	auto minimum = Minimum;
	auto manual = Automatic;
	intrinsic[Column(SubtitleGridColumn::Line)] = 32;
	intrinsic[Column(SubtitleGridColumn::Actor)] = 36;
	minimum[Column(SubtitleGridColumn::Line)] = 80;
	minimum[Column(SubtitleGridColumn::Actor)] = 90;
	manual[Column(SubtitleGridColumn::Line)] = true;
	manual[Column(SubtitleGridColumn::Actor)] = true;
	Widths expected{32, 40, 100, 100, 55, 200, 36, 437};
	EXPECT_EQ(expected, AllocateSubtitleGridColumns(intrinsic, minimum, manual, 1000));
}

TEST(subtitle_grid_columns, automatic_columns_honor_minimum_before_filling) {
	Widths intrinsic{1, 2, 3, 4, 5, 6, 7, 8};
	Widths expected{30, 35, 50, 50, 40, 50, 50, 195};
	EXPECT_EQ(expected, AllocateSubtitleGridColumns(intrinsic, Minimum, Automatic, 500));
}

TEST(subtitle_grid_columns, empty_content_uses_headers_and_fills_text) {
	Widths expected{30, 35, 50, 50, 40, 50, 50, 335};
	EXPECT_EQ(expected, AllocateSubtitleGridColumns(Minimum, Minimum, Automatic, 640));
}

TEST(subtitle_grid_columns, repeated_resize_round_trips_do_not_accumulate_drift) {
	auto manual = Automatic;
	manual[Column(SubtitleGridColumn::Line)] = true;
	for (int repeat = 0; repeat < 3; ++repeat) {
		SCOPED_TRACE(repeat);
		for (int viewport : {1000, 700, 561, 500, 819, 821, 820}) {
			SCOPED_TRACE(viewport);
			auto actual = AllocateSubtitleGridColumns(Intrinsic, Minimum, manual, viewport);
			ExpectNumericWidths(actual, Intrinsic);
			EXPECT_EQ(std::max(viewport, 560), Total(actual));
		}
		EXPECT_EQ(Intrinsic, AllocateSubtitleGridColumns(Intrinsic, Minimum, manual, 820));
	}
}

TEST(subtitle_grid_columns, large_metadata_sum_does_not_wrap_text_or_flex_space) {
	constexpr int large = std::numeric_limits<int>::max();
	Widths intrinsic{45, 40, 100, 100, 55, large, large, 120};
	auto actual = AllocateSubtitleGridColumns(intrinsic, Minimum, Automatic, 1000);
	ExpectNumericWidths(actual, intrinsic);
	EXPECT_GE(actual[Column(SubtitleGridColumn::Style)], 50);
	EXPECT_GE(actual[Column(SubtitleGridColumn::Actor)], 50);
	EXPECT_EQ(120, actual[Column(SubtitleGridColumn::Text)]);
	EXPECT_EQ(1000, Total(actual));

	intrinsic = {large, large, large, large, large, 200, 160, 120};
	Widths expected{large, large, large, large, large, 50, 50, 120};
	EXPECT_EQ(expected, AllocateSubtitleGridColumns(intrinsic, Minimum, Automatic, large));
}
