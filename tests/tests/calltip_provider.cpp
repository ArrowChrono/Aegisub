// Copyright (c) 2014, Thomas Goyne <plorkyeran@aegisub.org>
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

#include <libaegisub/calltip_provider.h>

#include <libaegisub/ass/dialogue_parser.h>

#include <main.h>

#include <string_view>

using agi::Calltip;

static void expect_tip(const char *line, size_t pos, agi::Calltip tip) {
	auto tokenized_line = agi::ass::TokenizeDialogueBody(line, false);
	auto actual = agi::GetCalltip(tokenized_line, line, pos);
	if (!tip.text) {
		EXPECT_EQ(nullptr, actual.text);
	}
	else {
		ASSERT_TRUE(actual.text);
		EXPECT_STREQ(tip.text, actual.text);
		EXPECT_EQ(tip.tag_position, actual.tag_position);
		EXPECT_EQ(tip.highlight_start, actual.highlight_start);
		EXPECT_EQ(tip.highlight_end, actual.highlight_end);
	}
}

const auto bad_tip = Calltip{nullptr, 0, 0, 0};

TEST(lagi_calltip, empty_line) {
	expect_tip("", 0, bad_tip);
}

TEST(lagi_calltip, no_override_blocks) {
	expect_tip("hello", 0, bad_tip);
}

TEST(lagi_calltip, cursor_outside_of_block) {
	expect_tip("{\\b1}hello", 6, bad_tip);
}

TEST(lagi_calltip, basic_cursor_on_tag) {
	expect_tip("{\\b1}hello", 3, Calltip{"\\bWeight", 2, 8, 2});
}

TEST(lagi_calltip, basic_two_arg) {
	expect_tip("{\\pos(100,100)}hello", 3, Calltip{"\\pos(X,Y)", 5, 6, 2});
	expect_tip("{\\pos(100,100)}hello", 9, Calltip{"\\pos(X,Y)", 5, 6, 2});
	expect_tip("{\\pos(100,100)}hello", 10, Calltip{"\\pos(X,Y)", 7, 8, 2});
	expect_tip("{\\pos(100,100)}hello", 14, Calltip{"\\pos(X,Y)", 7, 8, 2});
	expect_tip("{\\pos(100,100)}hello", 15, bad_tip);
}

TEST(lagi_calltip, overloads) {
	expect_tip("{\\clip(m)}", 3, Calltip{"\\clip(Command)", 6, 13, 2});
	expect_tip("{\\clip(1, m)}", 3, Calltip{"\\clip(Scale,Command)", 6, 11, 2});
	expect_tip("{\\clip(1, m)}", 10, Calltip{"\\clip(Scale,Command)", 12, 19, 2});
}

static void expect_parameter(std::string const& line, size_t pos, std::string_view signature, std::string_view parameter) {
	SCOPED_TRACE(line + " @ " + std::to_string(pos));
	auto const tokens = agi::ass::TokenizeDialogueBody(line);
	auto const tip = agi::GetCalltip(tokens, line, pos);
	ASSERT_NE(nullptr, tip.text);
	EXPECT_EQ(signature, tip.text);
	EXPECT_EQ(line.find(signature.substr(0, signature.find('('))) + 1, tip.tag_position);
	EXPECT_EQ(parameter, std::string_view(tip.text).substr(tip.highlight_start, tip.highlight_end - tip.highlight_start));
}

TEST(lagi_calltip, motion_times_and_absolute_karaoke_start) {
	auto tip = agi::GetTagCalltip("move", 2, 6, 4);
	EXPECT_EQ((std::vector<std::string_view>{"X1", "Y1", "X2", "Y2", "Start Time", "End Time"}), tip.ParameterLabels());
	expect_parameter(R"({\move(1,2,3,4)})", 13, "\\move(X1,Y1,X2,Y2)", "Y2");
	expect_parameter(R"({\move(1,2,3,4,5,6)})", 15, "\\move(X1,Y1,X2,Y2,Start Time,End Time)", "Start Time");
	expect_parameter(R"({\move(1,2,3,4,5,6)})", 17, "\\move(X1,Y1,X2,Y2,Start Time,End Time)", "End Time");
	expect_tip(R"({\kt20}A)", 4, Calltip{.text = "\\ktStart (cs)", .highlight_start = 3, .highlight_end = 13, .tag_position = 2});
}

TEST(lagi_calltip, fade_spelling_does_not_choose_arity) {
	for (std::string name : {"\\fad", "\\fade"}) {
		auto short_form = name + "(Start Time,End Time)";
		auto line = "{" + name + "(1000,0)}A";
		expect_parameter(line, 3, short_form, "Start Time");
		expect_parameter(line, line.find(','), short_form, "Start Time");
		expect_parameter(line, line.find(',') + 1, short_form, "End Time");
		auto long_form = name + "(Start Alpha,Middle Alpha,End Alpha,Start In,End In,Start Out,End Out)";
		line = "{" + name + "(255,0,128,0,100,200,300)}A";
		auto start = line.find('(') + 1;
		for (auto label : {"Start Alpha", "Middle Alpha", "End Alpha", "Start In", "End In", "Start Out", "End Out"}) {
			auto end = line.find_first_of(",)", start);
			expect_parameter(line, start, long_form, label);
			expect_parameter(line, end, long_form, label);
			start = end + 1;
		}
	}
}

TEST(lagi_calltip, ignored_slots_do_not_shift_parameters) {
	std::string const line = R"({\fade(,100,,  ,200,)}A)";
	for (size_t i = 7; i <= 20; ++i) {
		auto label = i >= 8 && i <= 11 ? "Start Time" : i >= 16 && i <= 19 ? "End Time" : "";
		expect_parameter(line, i, "\\fade(Start Time,End Time)", label);
	}
	expect_parameter(R"({\t(,2,,\bord3)}A)", 5, "\\t(Acceleration,Tags)", "Acceleration");
	expect_parameter(R"({\t(,2,,\bord3)}A)", 7, "\\t(Acceleration,Tags)", "");
	expect_parameter(R"({\t(,2,,\bord3)}A)", 8, "\\t(Acceleration,Tags)", "Tags");
}

TEST(lagi_calltip, transform_and_nested_clip_comma_boundaries) {
	std::string const line = R"({\t(0,1000,\clip(0,0,80,80))}ABC)";
	for (size_t pos = 3; pos <= 11; ++pos)
		expect_parameter(line, pos, "\\t(Start Time,End Time,Tags)", pos <= 5 ? "Start Time" : pos <= 10 ? "End Time" : "Tags");
	for (size_t pos = 13; pos <= 26; ++pos)
		expect_parameter(line, pos, "\\clip(X1,Y1,X2,Y2)", pos <= 18 ? "X1" : pos <= 20 ? "Y1" : pos <= 23 ? "X2" : "Y2");
	expect_parameter(R"({\t(\bord2)})", 4, "\\t(Tags)", "Tags");
	expect_parameter(R"({\t(0,1000,2,\bord2)})", 12, "\\t(Start Time,End Time,Acceleration,Tags)", "Acceleration");
}

TEST(lagi_calltip, caret_enters_and_leaves_nested_commands) {
	for (std::string prefix : {"", " ", "\t", "\\bord2"}) {
		auto line = "{\\t(0,1000," + prefix + "\\clip(0,0,80,80))}ABC";
		auto slash = line.find("\\clip");
		expect_parameter(line, slash, "\\t(Start Time,End Time,Tags)", "Tags");
		expect_parameter(line, slash + 1, "\\clip(X1,Y1,X2,Y2)", "X1");
		expect_parameter(line, line.find(')'), "\\clip(X1,Y1,X2,Y2)", "Y2");
		expect_parameter(line, line.find(')') + 1, "\\t(Start Time,End Time,Tags)", "Tags");
		expect_tip(line.c_str(), line.find('}'), bad_tip);
	}
	expect_tip(R"({\t(0,1000,\clip(0,0,80,80))\bord2})", 28, bad_tip);
	expect_tip(R"({\bord2})", 1, bad_tip);
}

TEST(lagi_calltip, partial_overloads) {
	expect_parameter(R"({\fad(1,2,3)})", 10, "\\fad(Start Alpha,Middle Alpha,End Alpha,Start In,End In,Start Out,End Out)", "End Alpha");
	expect_parameter(R"({\fade(1,2,3)})", 11, "\\fade(Start Alpha,Middle Alpha,End Alpha,Start In,End In,Start Out,End Out)", "End Alpha");
	expect_parameter(R"({\clip(1,2,3)})", 11, "\\clip(X1,Y1,X2,Y2)", "X2");
	expect_parameter(R"({\fad(1,2,3})", 10, "\\fad(Start Alpha,Middle Alpha,End Alpha,Start In,End In,Start Out,End Out)", "End Alpha");
}

TEST(lagi_calltip, too_many_args) {
	expect_tip("{\\pos(100,100,100)}hello", 15, bad_tip);
	expect_tip("{\\pos(100,100,100)}hello", 3, Calltip{"\\pos(X,Y)", 5, 6, 2});
}

TEST(lagi_calltip, unknown_tag) {
	expect_tip("{\\foo(100,100,100)}hello", 3, bad_tip);
	expect_tip("{\\toolong(100,100,100)}hello", 3, bad_tip);
}
