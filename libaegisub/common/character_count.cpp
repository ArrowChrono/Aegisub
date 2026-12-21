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

#include "libaegisub/character_count.h"

#include "libaegisub/ass/dialogue_parser.h"
#include "libaegisub/exception.h"

#include <libaegisub/ass/text.h>
#include <libaegisub/break_iterator.h>

namespace {
template <typename Iterator>
size_t count_in_range(Iterator begin, Iterator end, int mask) {
	if (begin == end) return 0;

	agi::unicode::BreakIterator character_bi({&*begin, static_cast<size_t>(end - begin)}, UBRK_CHARACTER);

	size_t count = 0;
	int32_t pos = 0;
	for (auto end = character_bi.next(); end != UBRK_DONE; pos = end, end = character_bi.next()) {
		if (!mask)
			++count;
		else {
			UChar32 c;
			int i = 0;
			U8_NEXT_UNSAFE(begin + pos, i, c);
			if ((U_GET_GC_MASK(c) & mask) == 0) {
				if (mask & U_GC_Z_MASK && pos != 0) {
					if (agi::ass::ClassifyTextEscape(c) != agi::ass::TextEscape::Unrecognized) {
						UChar32 c2;
						i = 0;
						U8_PREV_UNSAFE(begin + pos, i, c2);
						if (c2 != (UChar32) '\\')
							++count;
						else if (!(mask & U_GC_P_MASK))
							--count;
					}
					else
						++count;
				}
				else
					++count;
			}
		}
	}
	return count;
}

int ignore_mask_to_icu_mask(int mask) {
	int ret = 0;
	if (mask & agi::IGNORE_PUNCTUATION)
		ret |= U_GC_P_MASK;
	if (mask & agi::IGNORE_WHITESPACE)
		ret |= U_GC_Z_MASK;
	return ret;
}

struct TextLengths {
	size_t total = 0;
	size_t longest = 0;
};

TextLengths MeasureText(std::string const& text, int ignore, std::span<agi::ass::DialogueToken const> tokens) {
	int mask = ignore_mask_to_icu_mask(ignore);
	TextLengths result;
	size_t pos = 0;
	size_t line = 0;
	for (auto token : tokens) {
		if (token.type == agi::ass::DialogueTokenType::TEXT) {
			line += count_in_range(begin(text) + pos, begin(text) + pos + token.length, mask);
		}
		else if (token.type == agi::ass::DialogueTokenType::LINE_BREAK) {
			// Highlighting merges adjacent escapes. Counting still needs each pair in order.
			for (size_t i = pos + 1; i < pos + token.length; i += 2) {
				if (agi::ass::ClassifyTextEscape(text[i]) == agi::ass::TextEscape::HardSpace) {
					if ((mask & U_GC_Z_MASK) == 0) ++line;
				}
				else {
					result.total += line;
					result.longest = std::max(result.longest, line);
					line = 0;
				}
			}
		}
		pos += token.length;
	}
	result.total += line;
	result.longest = std::max(result.longest, line);
	return result;
}
}

namespace agi {
size_t CharacterCount(std::string::const_iterator begin, std::string::const_iterator end, int ignore) {
	int mask = ignore_mask_to_icu_mask(ignore);
	if ((ignore & agi::IGNORE_BLOCKS) == 0)
		return count_in_range(begin, end, mask);

	size_t characters = 0;
	std::string_view const text(begin, end);
	for (size_t start = 0; start < text.size();) {
		auto [open, close] = ass::NextBraceBlock(text, start, ass::BraceMode::Raw);
		if (open == std::string_view::npos) {
			characters += count_in_range(begin + start, end, mask);
			break;
		}
		characters += count_in_range(begin + start, begin + open, mask);
		if (close == std::string_view::npos) {
			characters += count_in_range(begin + open, end, mask);
			break;
		}
		start = close + 1;
	}
	return characters;
}

size_t CharacterCount(std::string const& str, int mask) {
	return CharacterCount(begin(str), end(str), mask);
}

size_t RenderedTextCharacterCount(std::string const& text, int mask) {
	auto tokens = ass::ProjectDialogue(text, ass::DialogueView::Display);
	return MeasureText(text, mask, tokens).total;
}

size_t MaxLineLength(std::string const& text, int mask) {
	auto tokens = ass::ProjectDialogue(text, ass::DialogueView::Display);
	return MaxLineLengthFromTokens(text, mask, tokens);
}

size_t MaxLineLengthFromTokens(std::string const& text, int mask, std::span<ass::DialogueToken const> tokens) {
	return MeasureText(text, mask, tokens).longest;
}

size_t IndexOfCharacter(std::string const& str, size_t n) {
	if (str.empty() || n == 0) return 0;
	unicode::BreakIterator bi(str, UBRK_CHARACTER);

	for (int32_t pos = 0, end = bi.next(); ; --n, pos = end, end = bi.next()) {
		if (end == UBRK_DONE)
			return str.size();
		if (n == 0)
			return pos;
	}
}
}
