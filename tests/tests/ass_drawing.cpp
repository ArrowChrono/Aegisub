// Copyright (c) 2026 Aegisub Project
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
// ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

#include <main.h>

#include <libaegisub/ass/drawing.h>

#include <limits>
#include <string>

using namespace agi::ass::drawing;

namespace {

void ExpectPoint(Point const& point, double x, double y) {
	EXPECT_DOUBLE_EQ(x, point.x);
	EXPECT_DOUBLE_EQ(y, point.y);
}

void ExpectLexeme(Lexeme const& lexeme, LexemeType type, std::size_t length) {
	EXPECT_EQ(type, lexeme.type);
	EXPECT_EQ(length, lexeme.length);
}

void ExpectRect(Rect const& rect, double x, double y, double width, double height) {
	EXPECT_DOUBLE_EQ(x, rect.x);
	EXPECT_DOUBLE_EQ(y, rect.y);
	EXPECT_DOUBLE_EQ(width, rect.width);
	EXPECT_DOUBLE_EQ(height, rect.height);
}
}

TEST(lagi_ass_drawing, lexes_coordinates_and_cubic_endpoints) {
	auto lexemes = LexDrawing("m +1.5 -2E-3 b 0 0 0 100 100 0");

	ASSERT_EQ(18u, lexemes.size());
	ExpectLexeme(lexemes[0], LexemeType::Command, 1u);
	ExpectLexeme(lexemes[1], LexemeType::Normal, 1u);
	ExpectLexeme(lexemes[2], LexemeType::X, 4u);
	ExpectLexeme(lexemes[3], LexemeType::Normal, 1u);
	ExpectLexeme(lexemes[4], LexemeType::Y, 5u);
	ExpectLexeme(lexemes[5], LexemeType::Normal, 1u);
	ExpectLexeme(lexemes[6], LexemeType::Command, 1u);
	ExpectLexeme(lexemes[7], LexemeType::Normal, 1u);
	ExpectLexeme(lexemes[8], LexemeType::X, 1u);
	ExpectLexeme(lexemes[9], LexemeType::Normal, 1u);
	ExpectLexeme(lexemes[10], LexemeType::Y, 1u);
	ExpectLexeme(lexemes[11], LexemeType::Normal, 1u);
	ExpectLexeme(lexemes[12], LexemeType::X, 1u);
	ExpectLexeme(lexemes[13], LexemeType::Normal, 1u);
	ExpectLexeme(lexemes[14], LexemeType::Y, 3u);
	ExpectLexeme(lexemes[15], LexemeType::Normal, 1u);
	ExpectLexeme(lexemes[16], LexemeType::EndpointX, 4u);
	ExpectLexeme(lexemes[17], LexemeType::EndpointY, 1u);
}

TEST(lagi_ass_drawing, lexes_missing_root_command_as_error) {
	auto lexemes = LexDrawing("l 100 100");

	ASSERT_EQ(5u, lexemes.size());
	ExpectLexeme(lexemes[0], LexemeType::Error, 1u);
	ExpectLexeme(lexemes[1], LexemeType::Normal, 1u);
	ExpectLexeme(lexemes[2], LexemeType::Error, 3u);
	ExpectLexeme(lexemes[3], LexemeType::Normal, 1u);
	ExpectLexeme(lexemes[4], LexemeType::Error, 3u);
}

TEST(lagi_ass_drawing, parses_line_shape_to_path) {
	auto path = ParseAss("m 0 0 l 10 10");

	ASSERT_EQ(3u, path.commands.size());
	EXPECT_EQ(PathVerb::MoveTo, path.commands[0].verb);
	ExpectPoint(path.commands[0].p1, 0.0, 0.0);
	EXPECT_EQ(PathVerb::LineTo, path.commands[1].verb);
	ExpectPoint(path.commands[1].p1, 10.0, 10.0);
	EXPECT_EQ(PathVerb::Close, path.commands[2].verb);
}

TEST(lagi_ass_drawing, preserves_open_move_anchor_when_requested) {
	auto path = ParseAssOpen("m 5 6");

	ASSERT_EQ(1u, path.commands.size());
	EXPECT_EQ(PathVerb::MoveTo, path.commands[0].verb);
	ExpectPoint(path.commands[0].p1, 5.0, 6.0);
}

TEST(lagi_ass_drawing, parses_cubic_bezier) {
	auto path = ParseAssOpen("m 0 0 b 10 0 10 20 20 20");

	ASSERT_EQ(2u, path.commands.size());
	EXPECT_EQ(PathVerb::MoveTo, path.commands[0].verb);
	EXPECT_EQ(PathVerb::CubicTo, path.commands[1].verb);
	ExpectPoint(path.commands[1].p1, 10.0, 0.0);
	ExpectPoint(path.commands[1].p2, 10.0, 20.0);
	ExpectPoint(path.commands[1].p3, 20.0, 20.0);
}

TEST(lagi_ass_drawing, parses_decimal_numbers_without_locale_or_range_hazards) {
	auto path = ParseAssOpen("m +1.5 -2E-2", AssDrawingCompatMode::VsFilter);
	ASSERT_EQ(1u, path.commands.size());
	ExpectPoint(path.commands.front().p1, 1.5, -1.0 / 64.0);

	EXPECT_TRUE(ParseAssOpen("m 1e999 0 l 10 10").commands.empty());
	EXPECT_TRUE(ParseAssOpen("m 1e308 0").commands.empty());

	PathData extreme;
	extreme.commands.push_back({PathVerb::MoveTo, {std::numeric_limits<double>::max(), 0.0}, {}, {}});
	auto serialized = SerializeAss(extreme);
	EXPECT_EQ(std::string::npos, serialized.find_first_of("eE"));
	EXPECT_FALSE(serialized.empty());
}

TEST(lagi_ass_drawing, signed_coordinates_and_exponents_have_distinct_boundaries) {
	auto path = ParseAssOpen("m +.5 -.5 l 1-2 1+2 1.2.3 1e-2 1");
	ASSERT_EQ(5u, path.commands.size());
	ExpectPoint(path.commands[0].p1, .5, -.5);
	ExpectPoint(path.commands[1].p1, 1, -2);
	ExpectPoint(path.commands[2].p1, 1, 2);
	ExpectPoint(path.commands[3].p1, 76. / 64, 19. / 64);
	ExpectPoint(path.commands[4].p1, 0, 1);
}

TEST(lagi_ass_drawing, double_sign_stops_the_group_but_not_the_next_command) {
	for (auto target : {AssDrawingCompatMode::Libass, AssDrawingCompatMode::VsFilter}) {
		for (auto text : {"m +-1 2 l 30 40", "m ++1 2 l 30 40", "m -+1 2 l 30 40", "m --1 2 l 30 40"})
			EXPECT_TRUE(ParseAssOpen(text, target).empty()) << text;
		auto path = ParseAssOpen("m 0 0 l 80 0 +-30 20 l 80 40 0 40", target);
		ASSERT_EQ(4u, path.commands.size());
		ExpectPoint(path.commands[2].p1, 80, 40);
	}
	auto tokens = LexDrawing("m +-1 2");
	ASSERT_GE(tokens.size(), 3u);
	ExpectLexeme(tokens[2], LexemeType::Error, 3u);
}

TEST(lagi_ass_drawing, transforms_path) {
	auto path = ParseAssOpen("m 1 2 l 3 4");
	auto transformed = TransformPath(path, {2.0, 0.0, 0.0, 3.0, 5.0, 7.0});

	ASSERT_EQ(2u, transformed.commands.size());
	ExpectPoint(transformed.commands[0].p1, 7.0, 13.0);
	ExpectPoint(transformed.commands[1].p1, 11.0, 19.0);
}

TEST(lagi_ass_drawing, bounds_preserve_precision_across_curves_and_contours) {
	constexpr double span = 2.004;
	constexpr double conic_weight = 0.75;
	Point const first {0.001, 0.002};
	Point const second {first.x + span, first.y};
	Point const third {second.x, second.y + span};

	PathData path;
	path.commands.push_back({PathVerb::MoveTo, first, {}, {}});
	path.commands.push_back({PathVerb::QuadTo, {(first.x + second.x) * 0.5, first.y}, second, {}});
	path.commands.push_back({PathVerb::ConicTo, {second.x, (second.y + third.y) * 0.5}, third, {}, conic_weight});
	path.commands.push_back({PathVerb::Close, {}, {}, {}});
	path.commands.push_back({PathVerb::MoveTo, {10.0, 10.0}, {}, {}});
	path.commands.push_back({PathVerb::LineTo, {13.0, 14.0}, {}, {}});

	Rect bounds;
	ASSERT_TRUE(TryGetBounds(path, bounds));
	EXPECT_DOUBLE_EQ(first.x, bounds.x);
	EXPECT_DOUBLE_EQ(first.y, bounds.y);
	EXPECT_DOUBLE_EQ(13.0 - first.x, bounds.width);
	EXPECT_DOUBLE_EQ(14.0 - first.y, bounds.height);
}

TEST(lagi_ass_drawing, computes_exact_cubic_bounds) {
	auto path = ParseAssOpen("m 0 0 b 0 10 10 10 10 0");
	Rect bounds;

	ASSERT_TRUE(TryGetBounds(path, bounds));
	ExpectRect(bounds, 0.0, 0.0, 10.0, 7.5);
}

TEST(lagi_ass_drawing, empty_bounds_are_reported) {
	Rect bounds;

	EXPECT_FALSE(TryGetBounds(ParseAssOpen(""), bounds));
}

TEST(lagi_ass_drawing, serializes_open_path) {
	auto path = ParseAssOpen("m 0 0 l 10 10");

	EXPECT_EQ("m 0 0 l 10 10", SerializeAss(path));
}

TEST(lagi_ass_drawing, serializes_explicit_close_as_line_for_open_path) {
	auto path = ParseAss("m 0 0 l 10 0 l 10 10");

	EXPECT_EQ("m 0 0 l 10 0 10 10 0 0", SerializeAss(path));
}

TEST(lagi_ass_drawing, serializes_filled_path_with_implicit_close) {
	auto path = ParseAss("m 0 0 l 10 0 l 10 10");

	EXPECT_EQ("m 0 0 l 10 0 10 10", SerializeAssFilled(path));
}

TEST(lagi_ass_drawing, resets_pen_after_implicit_close_when_path_continues) {
	PathData path;
	path.commands.push_back({PathVerb::MoveTo, {0.0, 0.0}, {}, {}});
	path.commands.push_back({PathVerb::LineTo, {10.0, 0.0}, {}, {}});
	path.commands.push_back({PathVerb::Close, {}, {}, {}});
	path.commands.push_back({PathVerb::LineTo, {0.0, 10.0}, {}, {}});

	EXPECT_EQ("m 0 0 l 10 0 m 0 0 l 0 10", SerializeAssFilled(path));
}

TEST(lagi_ass_drawing, drops_degenerate_segments_and_merges_collinear_lines) {
	PathData path;
	path.commands.push_back({PathVerb::MoveTo, {0.0, 0.0}, {}, {}});
	path.commands.push_back({PathVerb::LineTo, {10.0, 0.0}, {}, {}});
	path.commands.push_back({PathVerb::LineTo, {20.0, 0.0}, {}, {}});
	path.commands.push_back({PathVerb::LineTo, {20.0, 0.0}, {}, {}});

	EXPECT_EQ("m 0 0 l 20 0", SerializeAss(path));
}

TEST(lagi_ass_drawing, lowers_quadratic_curves_to_d6_cubics) {
	PathData path;
	path.commands.push_back({PathVerb::MoveTo, {0.0, 0.0}, {}, {}});
	path.commands.push_back({PathVerb::QuadTo, {10.0, 0.0}, {10.0, 10.0}, {}});

	EXPECT_EQ("m 0 0 b 6.672 0 10 3.33 10 10", SerializeAss(path));
}

TEST(lagi_ass_drawing, emits_short_decimals_with_identical_renderer_d6_values) {
	struct Case {
		int d6;
		char const *text;
	};
	constexpr Case cases[] = {
		{1, "0.02"},
		{-1, "-0.02"},
		{2, "0.032"},
		{5, "0.08"},
		{43, "0.672"},
		{63, "0.99"},
		{65, "1.02"},
		{427, "6.672"},
		{-427, "-6.672"},
	};

	for (auto const& test : cases) {
		PathData path;
		path.commands.push_back({PathVerb::MoveTo, {test.d6 / 64.0, 0.0}, {}, {}});
		std::string expected = std::string("m ") + test.text + " 0";
		EXPECT_EQ(expected, SerializeAss(path));

		auto vsfilter = ParseAssOpen(expected, AssDrawingCompatMode::VsFilter);
		auto libass = ParseAssOpen(expected, AssDrawingCompatMode::Libass);
		ASSERT_EQ(1u, vsfilter.commands.size());
		ASSERT_EQ(1u, libass.commands.size());
		EXPECT_DOUBLE_EQ(test.d6 / 64.0, vsfilter.commands.front().p1.x);
		EXPECT_DOUBLE_EQ(test.d6 / 64.0, libass.commands.front().p1.x);
	}
}

TEST(lagi_ass_drawing, renderer_compatible_decimals_cover_all_d6_residues) {
	for (int d6 = -4096; d6 <= 4096; ++d6) {
		SCOPED_TRACE(d6);
		PathData path;
		path.commands.push_back({PathVerb::MoveTo, {d6 / 64.0, 0.0}, {}, {}});
		auto text = SerializeAss(path);
		EXPECT_EQ(std::string::npos, text.find(','));
		EXPECT_EQ(std::string::npos, text.find_first_of("eE"));

		auto vsfilter = ParseAssOpen(text, AssDrawingCompatMode::VsFilter);
		auto libass = ParseAssOpen(text, AssDrawingCompatMode::Libass);
		ASSERT_EQ(1u, vsfilter.commands.size());
		ASSERT_EQ(1u, libass.commands.size());
		EXPECT_DOUBLE_EQ(d6 / 64.0, vsfilter.commands.front().p1.x);
		EXPECT_DOUBLE_EQ(d6 / 64.0, libass.commands.front().p1.x);
	}
}

TEST(lagi_ass_drawing, lowers_collinear_cubics_to_lines) {
	PathData path;
	path.commands.push_back({PathVerb::MoveTo, {0.0, 0.0}, {}, {}});
	path.commands.push_back({PathVerb::CubicTo, {5.0, 0.0}, {10.0, 0.0}, {15.0, 0.0}});

	EXPECT_EQ("m 0 0 l 15 0", SerializeAss(path));
}

TEST(lagi_ass_drawing, tight_bounds_include_curve_extrema) {
	Rect bounds;
	ASSERT_TRUE(TryGetBounds(ParseAssOpen("m 0 0 b 0 10 10 10 10 0"), bounds));
	ExpectRect(bounds, 0.0, 0.0, 10.0, 7.5);
}

TEST(lagi_ass_drawing, control_point_bounds_include_off_curve_handles) {
	Rect bounds;
	ASSERT_TRUE(TryGetControlPointBounds(ParseAss("m 0 0 b 0 10 10 10 10 0"), bounds));
	ExpectRect(bounds, 0.0, 0.0, 10.0, 10.0);

	ASSERT_FALSE(TryGetControlPointBounds({}, bounds));
}
