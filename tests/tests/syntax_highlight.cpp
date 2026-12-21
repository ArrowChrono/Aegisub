// Copyright (c) 2012, Thomas Goyne <plorkyeran@aegisub.org>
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

#include "../../src/subtitle_edit_ops.h"

#include <libaegisub/ass/dialogue_parser.h>
#include <libaegisub/character_count.h>

#include <main.h>

using namespace agi::ass;
namespace dt = DialogueTokenType;
namespace ss = SyntaxStyle;

class lagi_syntax : public libagi { };

TEST(lagi_syntax, edit_analysis_preserves_byte_ranges_and_defers_words) {
	using aegisub::subtitle_edit_ops::AnalyzeDialogue;
	std::string const text = R"(correct incorrect {\t(\c&H332211&)}{\p1}m 1 2{\p0}\NHi)";
	auto plain = AnalyzeDialogue(text);
	plain.PrepareStyles({.markers = true, .swatches = true});
	EXPECT_FALSE(plain.words.has_value());
	ASSERT_FALSE(plain.markers.empty());
	EXPECT_EQ(7u, plain.markers.front().byte_start);
	ASSERT_EQ(1u, plain.colors.size());
	EXPECT_TRUE(plain.colors.front().nested);
	ASSERT_EQ(text.size(), plain.styles.bytes.size());
	EXPECT_EQ(ss::DRAWING_CMD, plain.styles.bytes[text.find("m 1")]);
	EXPECT_EQ(ss::LINE_BREAK, plain.styles.bytes[text.find("\\N")]);
	EXPECT_EQ(dt::WORD, plain.Words().front().type);
	EXPECT_EQ(dt::TEXT, plain.tokens.front().type);
	auto disabled = AnalyzeDialogue(text);
	disabled.PrepareStyles({.syntax = false});
	EXPECT_FALSE(disabled.words.has_value());
	EXPECT_TRUE(disabled.colors.empty());
	EXPECT_TRUE(disabled.markers.empty());
	EXPECT_EQ(ss::NORMAL, disabled.styles.uniform_style);
}

TEST(lagi_syntax, counting_and_styling_defer_word_splitting) {
	auto line = aegisub::subtitle_edit_ops::AnalyzeDialogue("correct incorrect");
	EXPECT_EQ(17u, line.MaxLineLength(agi::IGNORE_NONE));
	EXPECT_FALSE(line.words.has_value());

	line.PrepareStyles({});
	EXPECT_FALSE(line.words.has_value());
	EXPECT_EQ(16u, line.MaxLineLength(agi::IGNORE_WHITESPACE));
}

TEST(lagi_syntax, edit_analysis_counts_only_compatible_dialogue_tokens) {
	using aegisub::subtitle_edit_ops::AnalyzeDialogue;
	auto dialogue = AnalyzeDialogue(R"(a\hb!\Nxyz{\p1}m 1 2)");
	EXPECT_EQ(4u, dialogue.MaxLineLength(agi::IGNORE_NONE));
	EXPECT_EQ(3u, dialogue.MaxLineLength(agi::IGNORE_WHITESPACE | agi::IGNORE_PUNCTUATION));
	EXPECT_EQ(7u, agi::RenderedTextCharacterCount(dialogue.text, agi::IGNORE_NONE));
	dialogue.Words();
	EXPECT_EQ(4u, dialogue.MaxLineLength(agi::IGNORE_NONE));
	auto normal = AnalyzeDialogue("$a");
	auto templated = AnalyzeDialogue("$a", true);
	normal.PrepareStyles({});
	templated.PrepareStyles({});
	EXPECT_EQ(ss::NORMAL, normal.styles.uniform_style);
	EXPECT_EQ(ss::KARAOKE_VARIABLE, templated.styles.uniform_style);
	EXPECT_EQ(2u, templated.MaxLineLength(agi::IGNORE_NONE));
}

TEST(lagi_syntax, empty) {
	std::string text;
	std::vector<DialogueToken> tokens;

	EXPECT_TRUE(SyntaxHighlight(text, tokens).empty());

	tokens.push_back(DialogueToken{dt::TEXT, 0});
	auto syntax = SyntaxHighlight(text, tokens);
	EXPECT_EQ(1u, syntax.size());
	EXPECT_EQ(ss::NORMAL, syntax[0].type);
}

#define tok_str(arg1, template_line, ...) do { \
	std::string str = arg1; \
	std::vector<DialogueToken> tok = TokenizeDialogueBody(str, template_line); \
	SplitWords(str, tok); \
	std::vector<DialogueToken> styles = SyntaxHighlight(str, tok); \
	size_t token_index = 0; \
	__VA_ARGS__ \
	EXPECT_EQ(token_index, styles.size()); \
} while(false)

#define expect_style(expected_type, expected_len) do { \
	EXPECT_LT(token_index, styles.size()); \
	if (token_index < styles.size()) { \
		EXPECT_EQ(expected_type, styles[token_index].type); \
		EXPECT_EQ(expected_len, styles[token_index].length); \
		++token_index; \
	} \
} while(false)

TEST(lagi_syntax, drawing) {
	tok_str("incorrect{\\clip(m 10 10 l 20 20 c)\\p1}m 10 10 b 0 0 0 100 100 0{\\p}correct", false,
		expect_style(ss::NORMAL, 9u);
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::TAG, 4u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::DRAWING_CMD, 1u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::DRAWING_X, 2u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::DRAWING_Y, 2u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::DRAWING_CMD, 1u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::DRAWING_X, 2u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::DRAWING_Y, 2u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::ERROR, 1u);
		expect_style(ss::PUNCTUATION, 2u);
		expect_style(ss::TAG, 1u);
		expect_style(ss::PARAMETER, 1u);
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::DRAWING_CMD, 1u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::DRAWING_X, 2u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::DRAWING_Y, 2u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::DRAWING_CMD, 1u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::DRAWING_X, 1u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::DRAWING_Y, 1u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::DRAWING_X, 1u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::DRAWING_Y, 3u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::DRAWING_ENDPOINT_X, 4u);
		expect_style(ss::DRAWING_ENDPOINT_Y, 1u);
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::TAG, 1u);
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::NORMAL, 7u);
	);
}

TEST(lagi_syntax, drawing_number_formats) {
	tok_str("{\\p1}m +1.5 -2E-3 l 3e+4 5.0{\\p0}x", false,
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::TAG, 1u);
		expect_style(ss::PARAMETER, 1u);
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::DRAWING_CMD, 1u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::DRAWING_X, 4u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::DRAWING_Y, 5u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::DRAWING_CMD, 1u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::DRAWING_X, 4u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::DRAWING_Y, 3u);
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::TAG, 1u);
		expect_style(ss::PARAMETER, 1u);
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::NORMAL, 1u);
	);
}

TEST(lagi_syntax, drawing_without_root_command) {
	tok_str("{\\p1}l 100 100 0 100", false,
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::TAG, 1u);
		expect_style(ss::PARAMETER, 1u);
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::ERROR, 1u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::ERROR, 3u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::ERROR, 3u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::ERROR, 1u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::ERROR, 3u);
	);
}

TEST(lagi_syntax, empty_clip_is_not_drawing) {
	tok_str("{\\clip()}", false,
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::TAG, 4u);
		expect_style(ss::PUNCTUATION, 2u);
		expect_style(ss::OVERRIDE, 1u);
	);
}

TEST(lagi_syntax, unknown_clip_suffix_is_not_drawing) {
	tok_str("{\\xclip(m 0 0 l 1 1)}", false,
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::TAG, 5u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::PARAMETER, 11u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::OVERRIDE, 1u);
	);
}

TEST(lagi_syntax, transform) {
	tok_str("{\\t(0, 0, \\clip(0,0,10,10)}clipped text", false,
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::TAG, 1u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::PARAMETER, 1u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::PARAMETER, 1u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::TAG, 4u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::PARAMETER, 1u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::PARAMETER, 1u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::PARAMETER, 2u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::PARAMETER, 2u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::NORMAL, 12u);
	);
}

TEST(lagi_syntax, unclosed) {
	tok_str("{\\incorrect}{\\incorrect", false,
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::TAG, 9u);
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::NORMAL, 11u);
	);
}

TEST(lagi_syntax, comment) {
	tok_str("abc{def}ghi", false,
		expect_style(ss::NORMAL, 3u);
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::COMMENT, 3u);
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::NORMAL, 3u);
	);
}

TEST(lagi_syntax, linebreak) {
	tok_str("a\\Nb\\nc\\hd\\N\\N", false,
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::LINE_BREAK, 2u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::LINE_BREAK, 2u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::LINE_BREAK, 2u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::LINE_BREAK, 4u);
	);
}

TEST(lagi_syntax, fn_space) {
	tok_str("{\\fnComic Sans MS}", false,
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::TAG, 2u);
		expect_style(ss::PARAMETER, 13u);
		expect_style(ss::OVERRIDE, 1u);
	);
}

TEST(lagi_syntax, templater_variable_nontmpl) {
	tok_str("{\\pos($x, $y)\\fs!10 + 10!}abc", false,
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::TAG, 3u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::PARAMETER, 2u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::PARAMETER, 2u);
		expect_style(ss::PUNCTUATION, 2u);
		expect_style(ss::TAG, 2u);
		expect_style(ss::PARAMETER, 9u);
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::NORMAL, 3u);
	);
}

TEST(lagi_syntax, templater_variable) {
	tok_str("$a", true,
		expect_style(ss::KARAOKE_VARIABLE, 2u);
	);

	tok_str("{\\pos($x,$y)}a", true,
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::TAG, 3u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::KARAOKE_VARIABLE, 2u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::KARAOKE_VARIABLE, 2u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::NORMAL, 1u);
	);

	tok_str("{\\fn$fn}a", true,
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::TAG, 2u);
		expect_style(ss::KARAOKE_VARIABLE, 3u);
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::NORMAL, 1u);
	);

	tok_str("{foo$bar}", true,
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::COMMENT, 3u);
		expect_style(ss::KARAOKE_VARIABLE, 4u);
		expect_style(ss::OVERRIDE, 1u);
	);

	tok_str("{foo$bar", true,
		expect_style(ss::NORMAL, 4u);
		expect_style(ss::KARAOKE_VARIABLE, 4u);
	);
}

TEST(lagi_syntax, templater_expression) {
	tok_str("!5!", true,
		expect_style(ss::KARAOKE_TEMPLATE, 3u);
	);

	tok_str("!5", true,
		expect_style(ss::NORMAL, 2u);
	);

	tok_str("!x * 10!", true,
		expect_style(ss::KARAOKE_TEMPLATE, 8u);
	);

	tok_str("{\\pos(!x + 1!, $y)}a", true,
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::TAG, 3u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::KARAOKE_TEMPLATE, 7u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::KARAOKE_VARIABLE, 2u);
		expect_style(ss::PUNCTUATION, 1u);
		expect_style(ss::OVERRIDE, 1u);
		expect_style(ss::NORMAL, 1u);
	);

	tok_str("{\\b1!'}'!a", true,
		expect_style(ss::NORMAL, 4u);
		expect_style(ss::KARAOKE_TEMPLATE, 5u);
		expect_style(ss::NORMAL, 1u);
	);
}

TEST(lagi_syntax, template_braces_and_unfinished_overrides_keep_raw_and_display_ranges) {
	std::string const text = R"(A!{x}!{\b1!'}'!z}B{\i1)";
	auto analysis = aegisub::subtitle_edit_ops::AnalyzeDialogue(text, true);
	analysis.PrepareStyles({});
	ASSERT_EQ(text.size(), analysis.styles.bytes.size());
	EXPECT_EQ(ss::KARAOKE_TEMPLATE, analysis.styles.bytes.at(text.find('{')));
	EXPECT_EQ(ss::KARAOKE_TEMPLATE, analysis.styles.bytes.at(text.find("'}'") + 1));
	EXPECT_EQ(ss::OVERRIDE, analysis.styles.bytes.at(text.find("}B")));
	EXPECT_EQ(ss::NORMAL, analysis.styles.bytes.at(text.rfind('{')));
	auto raw = TokenizeDialogueBody(text, true);
	ASSERT_GE(raw.size(), 4U);
	EXPECT_EQ(dt::OVR_BEGIN, raw.at(raw.size() - 4).type);
	EXPECT_EQ(dt::ARG, raw.back().type);
}

TEST(lagi_syntax, multiple_templater_expressions) {
	tok_str("!1!2!3!", true,
		expect_style(ss::KARAOKE_TEMPLATE, 3u);
		expect_style(ss::NORMAL, 1u);
		expect_style(ss::KARAOKE_TEMPLATE, 3u);
	);
}
