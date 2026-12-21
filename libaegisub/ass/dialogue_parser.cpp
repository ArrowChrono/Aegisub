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
//
// Aegisub Project http://www.aegisub.org/

#include "libaegisub/ass/dialogue_parser.h"

#include "libaegisub/ass/drawing.h"

#include <libaegisub/break_iterator.h>

#include <libaegisub/ass/command.h>
#include <libaegisub/ass/text.h>
#include <cstdint>
#include <string_view>
#include <utility>

namespace {

typedef std::vector<agi::ass::DialogueToken> TokenVec;
using namespace agi::ass;
namespace dt = DialogueTokenType;
namespace ss = SyntaxStyle;

bool IsClipTag(std::string const& str, size_t pos, size_t len) {
	return (len == 4 && str.compare(pos, 4, "clip") == 0) ||
		(len == 5 && str[pos] == 'i' && str.compare(pos + 1, 4, "clip") == 0);
}

bool TryMarkVectorClipDrawing(std::string const& str, std::vector<DialogueToken>& tokens, size_t tag_index, size_t tag_pos, size_t& last_ovr_end) {
	size_t len = tokens[tag_index].length;
	if (!IsClipTag(str, tag_pos, len) || tag_index + 3 >= last_ovr_end || tokens[tag_index + 1].type != dt::OPEN_PAREN)
		return false;

	size_t drawing_start = 0;
	size_t drawing_end = 0;

	for (size_t j = tag_index + 2; j < last_ovr_end; ++j) {
		if (tokens[j].type == dt::ARG_SEP) {
			if (drawing_start)
				break;
			drawing_start = j + 1;
		}
		else if (tokens[j].type == dt::CLOSE_PAREN) {
			drawing_end = j;
			break;
		}
		else if (tokens[j].type != dt::WHITESPACE && tokens[j].type != dt::ARG) {
			break;
		}
	}

	if (!drawing_end)
		return false;
	if (!drawing_start)
		drawing_start = tag_index + 2;
	if (drawing_end == drawing_start)
		return false;

	size_t token_len = 0;
	for (size_t j = drawing_start; j < drawing_end; ++j)
		token_len += tokens[j].length;

	tokens[drawing_start].length = token_len;
	tokens[drawing_start].type = dt::DRAWING;
	tokens.erase(tokens.begin() + drawing_start + 1, tokens.begin() + drawing_end);
	last_ovr_end -= drawing_end - drawing_start - 1;
	return true;
}

class SyntaxHighlighter {
	TokenVec ranges;
	std::string const& text;

	void SetStyling(size_t len, int type) {
		if (ranges.size() && ranges.back().type == type)
			ranges.back().length += len;
		else
			ranges.push_back(DialogueToken{type, len});
	}

	void HighlightDrawing(size_t pos, size_t len) {
		for (auto const& lexeme : drawing::LexDrawing(std::string_view(text).substr(pos, len))) {
			switch (lexeme.type) {
				case drawing::LexemeType::Normal:    SetStyling(lexeme.length, ss::NORMAL);             break;
				case drawing::LexemeType::Command:   SetStyling(lexeme.length, ss::DRAWING_CMD);        break;
				case drawing::LexemeType::X:         SetStyling(lexeme.length, ss::DRAWING_X);          break;
				case drawing::LexemeType::Y:         SetStyling(lexeme.length, ss::DRAWING_Y);          break;
				case drawing::LexemeType::EndpointX: SetStyling(lexeme.length, ss::DRAWING_ENDPOINT_X); break;
				case drawing::LexemeType::EndpointY: SetStyling(lexeme.length, ss::DRAWING_ENDPOINT_Y); break;
				case drawing::LexemeType::Error:     SetStyling(lexeme.length, ss::ERROR);              break;
			}
		}
	}

public:
	explicit SyntaxHighlighter(std::string const& text)
	: text(text)
	{ }

	TokenVec Highlight(TokenVec const& tokens) {
		if (tokens.empty()) return ranges;

		size_t pos = 0;

		for (auto tok : tokens) {
			switch (tok.type) {
				case dt::KARAOKE_TEMPLATE: SetStyling(tok.length, ss::KARAOKE_TEMPLATE); break;
				case dt::KARAOKE_VARIABLE: SetStyling(tok.length, ss::KARAOKE_VARIABLE); break;
				case dt::LINE_BREAK: SetStyling(tok.length, ss::LINE_BREAK); break;
				case dt::ERROR:      SetStyling(tok.length, ss::ERROR);      break;
				case dt::ARG:        SetStyling(tok.length, ss::PARAMETER);  break;
				case dt::COMMENT:    SetStyling(tok.length, ss::COMMENT);    break;
				case dt::DRAWING:    HighlightDrawing(pos, tok.length);      break;
				case dt::WORD:
				case dt::TEXT:       SetStyling(tok.length, ss::NORMAL);     break;
				case dt::TAG_NAME:   SetStyling(tok.length, ss::TAG);        break;
				case dt::OPEN_PAREN: case dt::CLOSE_PAREN: case dt::ARG_SEP: case dt::TAG_START:
					SetStyling(tok.length, ss::PUNCTUATION);
					break;
				case dt::OVR_BEGIN: case dt::OVR_END:
					SetStyling(tok.length, ss::OVERRIDE);
					break;
				case dt::WHITESPACE:
					if (ranges.size() && ranges.back().type == ss::PARAMETER)
						SetStyling(tok.length, ss::PARAMETER);
					else
						SetStyling(tok.length, ss::NORMAL);
					break;
			}

			pos += tok.length;
		}

		return ranges;
	}
};

class WordSplitter {
	std::string const& text;
	std::vector<DialogueToken> &tokens;
	size_t pos = 0;

	void SwitchTo(size_t &i, int type, size_t len) {
		auto old = tokens[i];
		tokens[i].type = type;
		tokens[i].length = len;

		if (old.length != (size_t)len) {
			tokens.insert(tokens.begin() + i + 1, DialogueToken{old.type, old.length - len});
			++i;
		}
	}

	void SplitText(size_t &i) {
		agi::unicode::BreakIterator words(std::string_view(text).substr(pos, tokens[i].length), UBRK_WORD);
		int32_t start = 0;
		for (auto end = words.next(); end != UBRK_DONE; start = end, end = words.next()) {
			auto len = static_cast<size_t>(end - start);
			if (words.is_letter_word())
				SwitchTo(i, dt::WORD, len);
			else
				SwitchTo(i, dt::TEXT, len);
		}
	}

public:
	WordSplitter(std::string const& text, std::vector<DialogueToken> &tokens)
	: text(text)
	, tokens(tokens)
	{ }

	void SplitWords() {
		if (tokens.empty()) return;

		for (size_t i = 0; i < tokens.size(); ++i) {
			size_t len = tokens[i].length;
			if (tokens[i].type == dt::TEXT)
				SplitText(i);
			pos += len;
		}
	}
};
}

namespace agi {
namespace ass {

namespace {
using namespace agi::ass;
using namespace DialogueTokenType;

class DialogueProjection {
	bool templater;
	std::vector<DialogueToken> tokens;

	void Emit(int type, size_t length = 1) {
		if (tokens.empty() || tokens.back().type != type) {
			tokens.push_back({.type = type, .length = length});
		}
		else {
			tokens.back().length += length;
		}
	}

	enum class State : std::uint8_t { Override, Start, Name, Argument };
	std::string_view text;
	State state = State::Override;
	std::ptrdiff_t depth = 0;

	static bool Lower(char c) { return c >= 'a' && c <= 'z'; }

	void Consume(int type, size_t length = 1) {
		Emit(type, length);
		text.remove_prefix(length);
	}

	bool ConsumeTemplate() {
		if (text.front() == '!') {
			auto close = text.find('!', 1);
			if (close != std::string_view::npos) {
				Consume(KARAOKE_TEMPLATE, close + 1);
				return true;
			}
		}
		else if (text.front() == '$') {
			size_t n = 1;
			while (n < text.size() && (Lower(text[n]) || (text[n] >= 'A' && text[n] <= 'Z') || text[n] == '_')) {
				++n;
			}
			if (n > 1) {
				Consume(KARAOKE_VARIABLE, n);
				return true;
			}
		}
		return false;
	}

	void StartCommand(char c) {
		if (c == 'r' || text.starts_with("fn")) {
			state = State::Argument;
			Consume(TAG_NAME, c == 'r' ? 1 : 2);
		}
		else if (Lower(c) || (c >= '0' && c <= '9')) {
			state = State::Name;
			Consume(TAG_NAME);
		}
		else {
			state = State::Override;
			Consume(COMMENT);
		}
	}

	void ConsumeOverride(char c) {
		if (c == '\\') {
			state = State::Start;
			Consume(TAG_START);
		}
		else if (state != State::Name && (c == ' ' || (c >= '\t' && c <= '\r'))) {
			Consume(WHITESPACE);
		}
		else if (state == State::Start) {
			StartCommand(c);
		}
		else if (state == State::Override) {
			Consume(c == '{' ? ERROR : COMMENT);
		}
		else if (c == '(') {
			++depth;
			state = State::Argument;
			Consume(OPEN_PAREN);
		}
		else if (c == ')') {
			if (--depth == 0) {
				state = State::Override;
			}
			Consume(CLOSE_PAREN);
		}
		else if (state == State::Name) {
			state = State::Argument;
			size_t n = 0;
			while (n < text.size() && Lower(text[n])) {
				++n;
			}
			if (n != 0) {
				Consume(TAG_NAME, n);
			}
			else {
				Consume(ARG);
			}
		}
		else if (c == '{') {
			Consume(ERROR);
		}
		else {
			Consume(c == ',' ? ARG_SEP : ARG);
		}
	}

	// Caret operations need unfinished commands. Display recovery runs after tokenization.
	void Project(std::string_view range, bool in_block) {
		text = range;
		state = State::Override;
		depth = 0;
		while (!text.empty()) {
			if (templater && ConsumeTemplate()) {
				continue;
			}
			char c = text.front();
			// The disabled templater rule historically assigned byte 1 token id 1.
			if (!templater && c == '\1' && state == State::Override) {
				Consume(1);
			}
			else if (in_block) {
				ConsumeOverride(c);
			}
			else if (c == '\\' && text.size() > 1 && ClassifyTextEscape(text[1]) != TextEscape::Unrecognized) {
				Consume(LINE_BREAK, 2);
			}
			else {
				Consume(TEXT);
			}
		}
	}

public:
	explicit DialogueProjection(bool templater) : templater(templater) {}

	std::vector<DialogueToken> Read(std::string_view source) {
		for (size_t start = 0; start < source.size();) {
			auto [open, close] = NextBraceBlock(source, start, templater ? BraceMode::Template : BraceMode::Raw);
			Project(source.substr(start, open - start), false);
			if (open == std::string_view::npos) {
				break;
			}
			Emit(OVR_BEGIN);
			Project(source.substr(open + 1, close - open - 1), true);
			if (close == std::string_view::npos) {
				break;
			}
			Emit(OVR_END);
			start = close + 1;
		}
		return std::move(tokens);
	}
};
}

std::vector<DialogueToken> ProjectDialogue(std::string const& text, DialogueView view, bool templater) {
	auto tokens = DialogueProjection(templater).Read(text);
	if (view == DialogueView::Display) {
		MarkDrawings(text, tokens);
	}
	return tokens;
}

std::vector<DialogueToken> TokenizeDialogueBody(std::string const& text, bool templater) {
	return ProjectDialogue(text, DialogueView::Raw, templater);
}

std::vector<DialogueToken> SyntaxHighlight(std::string const& text, std::vector<DialogueToken> const& tokens) {
	return SyntaxHighlighter(text).Highlight(tokens);
}

void MarkDrawings(std::string const& str, std::vector<DialogueToken> &tokens) {
	if (tokens.empty()) return;

	size_t last_ovr_end = 0;
	for (size_t i = tokens.size(); i > 0; --i) {
		if (tokens[i - 1].type == dt::OVR_END) {
			last_ovr_end = i;
			break;
		}
	}

	size_t pos = 0;
	bool in_drawing = false;

	for (size_t i = 0; i < last_ovr_end; ++i) {
		size_t len = tokens[i].length;
		switch (tokens[i].type) {
			case dt::TEXT:
				if (in_drawing)
					tokens[i].type = dt::DRAWING;
				break;
			case dt::TAG_NAME:
				TryMarkVectorClipDrawing(str, tokens, i, pos, last_ovr_end);

				if (len != 1 || i + 1 >= tokens.size() || str[pos] != 'p')
					break;

				{
					auto raw = std::string_view(str).substr(pos + len);
					in_drawing = DrawingLevel(raw.substr(0, raw.find_first_of("\\}"))).value_or(0) > 0;
				}
				break;
			default: break;
		}

		pos += len;
	}

	// VSFilter treats unclosed override blocks as plain text, so merge all
	// the tokens after the last override block into a single TEXT (or DRAWING)
	// token
	for (size_t i = last_ovr_end; i < tokens.size(); ++i) {
		switch (tokens[i].type) {
			case dt::KARAOKE_TEMPLATE: break;
			case dt::KARAOKE_VARIABLE: break;
			case dt::LINE_BREAK: break;
			default:
				tokens[i].type = in_drawing ? dt::DRAWING : dt::TEXT;
				if (i > 0 && tokens[i - 1].type == tokens[i].type) {
					tokens[i - 1].length += tokens[i].length;
					tokens.erase(tokens.begin() + i);
					--i;
				}
		}
	}
}

void SplitWords(std::string const& str, std::vector<DialogueToken> &tokens) {
	MarkDrawings(str, tokens);
	SplitWordsInMarkedText(str, tokens);
}

void SplitWordsInMarkedText(std::string const& str, std::vector<DialogueToken> &tokens) {
	WordSplitter(str, tokens).SplitWords();
}

}
}
