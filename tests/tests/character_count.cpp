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
//
// Aegisub Project http://www.aegisub.org/

#include <main.h>
#include <util.h>

#include <libaegisub/character_count.h>

TEST(lagi_character_count, basic) {
	EXPECT_EQ(5, agi::CharacterCount("hello", agi::IGNORE_NONE));
}

TEST(lagi_character_count, japanese) {
	EXPECT_EQ(4, agi::CharacterCount("ドングズ", agi::IGNORE_NONE));
}

TEST(lagi_character_count, zalgo) {
	EXPECT_EQ(5, agi::CharacterCount("\xe1\xb8\xa9\x65\xcc\x94\xcc\x8b\xcd\xad\xcc\x80\xcd\x86\xcd\x97\xcc\x84\x6c\xcc\xb6\xcc\x88\xcc\x81\x6c\xcc\xab\xcc\x9c\xcd\x94\xcc\xac\xcc\x96\xcc\x9f\xcc\xb2\xcd\xa8\xcd\xae\xcc\x8b\xcc\x93\x6f\xcc\xad\xcd\x88\xcc\x9f\xcc\x9c\xcd\x94\xcc\xab\xcc\xb0\xcd\x8a\xcd\x97", agi::IGNORE_NONE));
}

TEST(lagi_character_count, ignore_blocks) {
	EXPECT_EQ(11, agi::CharacterCount("{asdf}hello", agi::IGNORE_NONE));
	EXPECT_EQ(10, agi::CharacterCount("{asdfhello", agi::IGNORE_NONE));
	EXPECT_EQ(5, agi::CharacterCount("{asdf}hello", agi::IGNORE_BLOCKS));
}

TEST(lagi_character_count, orphan_closing_brace_cannot_close_a_later_block) {
	EXPECT_EQ(4U, agi::CharacterCount("A}B{note}C", agi::IGNORE_BLOCKS));
	EXPECT_EQ(8U, agi::CharacterCount("A}B{note", agi::IGNORE_BLOCKS));
}

TEST(lagi_character_count, ignore_punctuation) {
	EXPECT_EQ(6, agi::CharacterCount("hello.", agi::IGNORE_NONE));
	EXPECT_EQ(5, agi::CharacterCount("hello.", agi::IGNORE_PUNCTUATION));
}

TEST(lagi_character_count, ignore_whitespace) {
	EXPECT_EQ(10, agi::CharacterCount("h e l l o ", agi::IGNORE_NONE));
	EXPECT_EQ(5, agi::CharacterCount("h e l l o ", agi::IGNORE_WHITESPACE));
}

TEST(lagi_character_count, ignore_blocks_and_punctuation) {
	EXPECT_EQ(5, agi::CharacterCount("{asdf}hello.", agi::IGNORE_PUNCTUATION | agi::IGNORE_BLOCKS));
}

TEST(lagi_character_count, ignore_blocks_unclosed) {
	EXPECT_EQ(6, agi::CharacterCount("{hello", agi::IGNORE_BLOCKS));
}

TEST(lagi_character_count, line_length) {
	EXPECT_EQ(5, agi::MaxLineLength("hello", agi::IGNORE_NONE));
	EXPECT_EQ(5, agi::MaxLineLength("hello\\Nasdf", agi::IGNORE_NONE));
	EXPECT_EQ(5, agi::MaxLineLength("hello\\nasdf", agi::IGNORE_NONE));
	EXPECT_EQ(5, agi::MaxLineLength("asdf\\nhello", agi::IGNORE_NONE));

	EXPECT_EQ(10, agi::MaxLineLength("hello\\hasdf", agi::IGNORE_NONE));
	EXPECT_EQ(9, agi::MaxLineLength("hello\\hasdf", agi::IGNORE_WHITESPACE));
	EXPECT_EQ(9, agi::MaxLineLength("hello asdf", agi::IGNORE_WHITESPACE));
}

TEST(lagi_character_count, drawing_levels_use_the_command_argument_before_counting) {
	for (auto const *text : {R"(A{\p0(1)}m 0 0{\p2(0)}B)", R"(A{\ p2}m 0 0{\p-1}B)", R"(A{\p(,2,1)}m 0 0{\p0}B)"}) {
		SCOPED_TRACE(text);
		EXPECT_EQ(2U, agi::RenderedTextCharacterCount(text, agi::IGNORE_NONE));
		EXPECT_EQ(2U, agi::MaxLineLength(text, agi::IGNORE_NONE));
	}
}

TEST(lagi_character_count, line_length_ignores_drawings) {
	EXPECT_EQ(0, agi::MaxLineLength("{\\p1}m 10 10", agi::IGNORE_NONE));
}

TEST(lagi_character_count, rendered_text_counts_ass_line_breaks_as_zero) {
	EXPECT_EQ(0, agi::RenderedTextCharacterCount("\\N", agi::IGNORE_NONE));
	EXPECT_EQ(0, agi::RenderedTextCharacterCount("\\n", agi::IGNORE_NONE));
	EXPECT_EQ(2, agi::RenderedTextCharacterCount("a\\Nb", agi::IGNORE_NONE));
	EXPECT_EQ(2, agi::RenderedTextCharacterCount("a\\nb", agi::IGNORE_PUNCTUATION));
}

TEST(lagi_character_count, rendered_text_counts_hard_space_as_whitespace) {
	EXPECT_EQ(1, agi::RenderedTextCharacterCount("\\h", agi::IGNORE_NONE));
	EXPECT_EQ(1, agi::RenderedTextCharacterCount("\\h", agi::IGNORE_PUNCTUATION));
	EXPECT_EQ(0, agi::RenderedTextCharacterCount("\\h", agi::IGNORE_WHITESPACE));
	EXPECT_EQ(2, agi::RenderedTextCharacterCount("a\\hb", agi::IGNORE_WHITESPACE));
}

TEST(lagi_character_count, adjacent_escapes_each_contribute_to_the_rendered_count_and_line_width) {
	for (auto text : {R"(AB\h\N\h\hC)", R"(AB\h\n\h\hC)"}) {
		SCOPED_TRACE(text);
		EXPECT_EQ(6U, agi::RenderedTextCharacterCount(text, agi::IGNORE_NONE));
		EXPECT_EQ(3U, agi::MaxLineLength(text, agi::IGNORE_NONE));
		EXPECT_EQ(3U, agi::RenderedTextCharacterCount(text, agi::IGNORE_WHITESPACE));
		EXPECT_EQ(2U, agi::MaxLineLength(text, agi::IGNORE_WHITESPACE));
	}
	EXPECT_EQ(2U, agi::RenderedTextCharacterCount(R"(\N\h\h)", agi::IGNORE_NONE));
	EXPECT_EQ(2U, agi::MaxLineLength(R"(\h\h\N)", agi::IGNORE_NONE));
}

TEST(lagi_character_count, rendered_text_ignores_overrides_and_drawings) {
	EXPECT_EQ(5, agi::RenderedTextCharacterCount("{\\bord3}hello", agi::IGNORE_NONE));
	EXPECT_EQ(0, agi::RenderedTextCharacterCount("{\\p1}m 10 10", agi::IGNORE_NONE));
}

TEST(lagi_character_count, rendered_text_counts_non_bmp_codepoints_as_one_character) {
	EXPECT_EQ(1, agi::RenderedTextCharacterCount("\xF0\x9F\x98\x80", agi::IGNORE_NONE));
}

TEST(lagi_character_count, character_index) {
	EXPECT_EQ(0, agi::IndexOfCharacter("", 0));
	EXPECT_EQ(0, agi::IndexOfCharacter("", 1));

	EXPECT_EQ(0, agi::IndexOfCharacter("abc", 0));
	EXPECT_EQ(1, agi::IndexOfCharacter("abc", 1));
	EXPECT_EQ(2, agi::IndexOfCharacter("abc", 2));
	EXPECT_EQ(3, agi::IndexOfCharacter("abc", 3));
	EXPECT_EQ(3, agi::IndexOfCharacter("abc", 4));

	EXPECT_EQ(3, agi::IndexOfCharacter("ドングズ", 1));
	EXPECT_EQ(6, agi::IndexOfCharacter("ドングズ", 2));
	EXPECT_EQ(9, agi::IndexOfCharacter("ドングズ", 3));
}


