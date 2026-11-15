#include "ass_syntax_style.h"
#include "subtitle_edit_ops.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace aegisub::gacui {

using namespace vl::presentation;

std::vector<AssSpellingRange> ApplyAssSyntaxStyle(controls::GuiDocumentViewer& editor, AssSyntaxPalette const& palette, bool underline_drawing_endpoints, agi::SpellChecker *spellchecker, AssSyntaxEmphasis const& emphasis) {
	struct Paragraph {
		vl::WString text;
		std::size_t begin;
		std::size_t end;
		vl::Ptr<DocumentParagraphRun> projection;
	};

	auto model = editor.GetDocument();
	std::string dialogue;
	std::vector<Paragraph> paragraphs;
	paragraphs.reserve(static_cast<std::size_t>(model->paragraphs.Count()));
	for (auto const& paragraph : model->paragraphs) {
		if (!paragraphs.empty())
			dialogue += "\\N";
		auto const text = paragraph->ConvertToText(true);
		auto const bytes = vl::wtou8(text);
		auto const begin = dialogue.size();
		dialogue.append(reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length()));
		paragraphs.push_back({.text = text, .begin = begin, .end = dialogue.size(), .projection = vl::Ptr(new DocumentParagraphRun)});
	}

	std::optional<std::pair<int, int>> bracket_pair;
	if (emphasis.highlight_brackets && !paragraphs.empty()) {
		auto const caret = editor.GetCaretEnd();
		if (caret.row < 0 || std::cmp_greater_equal(caret.row, paragraphs.size()))
			throw std::logic_error("ASS syntax caret is outside the native paragraphs");
		auto const& paragraph = paragraphs[static_cast<std::size_t>(caret.row)];
		if (caret.column < 0 || caret.column > paragraph.text.Length())
			throw std::logic_error("ASS syntax caret is outside the native paragraph");
		auto const prefix = vl::wtou8(paragraph.text.Left(caret.column));
		bracket_pair = subtitle_edit_ops::FindMatchingBrackets(dialogue, static_cast<int>(paragraph.begin + static_cast<std::size_t>(prefix.Length())));
	}

	auto tokens = agi::ass::TokenizeDialogueBody(dialogue);
	if (spellchecker)
		agi::ass::SplitWords(dialogue, tokens);
	else
		agi::ass::MarkDrawings(dialogue, tokens);
	auto const styles = agi::ass::SyntaxHighlight(dialogue, tokens, spellchecker);
	std::vector<AssSpellingRange> misspellings;
	std::size_t token_begin = 0;
	std::size_t paragraph_index = 0;
	for (auto const& token : styles) {
		if (token.length > dialogue.size() - token_begin)
			throw std::logic_error("ASS syntax ranges exceed the dialogue text");
		auto const token_end = token_begin + token.length;
		bool const spelling = token.type == agi::ass::SyntaxStyle::SPELLING;
		bool const endpoint = token.type == agi::ass::SyntaxStyle::DRAWING_ENDPOINT_X || token.type == agi::ass::SyntaxStyle::DRAWING_ENDPOINT_Y;
		if (spelling)
			misspellings.push_back({.start = token_begin, .length = token.length});
		while (paragraph_index < paragraphs.size() && paragraphs[paragraph_index].begin < token_end) {
			auto& paragraph = paragraphs[paragraph_index];
			auto begin = std::max(token_begin, paragraph.begin);
			auto const end = std::min(token_end, paragraph.end);
			while (begin < end) {
				auto next = end;
				bool matched = false;
				if (bracket_pair) {
					for (auto const position : {bracket_pair->first, bracket_pair->second}) {
						auto const offset = static_cast<std::size_t>(position);
						if (begin < offset)
							next = std::min(next, offset);
						else if (begin == offset) {
							next = std::min(next, offset + 1);
							matched = true;
						}
					}
				}
				auto text = vl::Ptr(new DocumentTextRun);
				text->text = vl::u8tow(vl::U8String::CopyFrom(
					reinterpret_cast<char8_t const *>(dialogue.data() + begin), static_cast<vl::vint>(next - begin)));
				auto run = vl::Ptr(new DocumentStylePropertiesRun);
				run->style = vl::Ptr(new DocumentStyleProperties);
				auto const role = static_cast<std::size_t>(spelling ? agi::ass::SyntaxStyle::NORMAL : token.type);
				run->style->color = palette.at(role);
				run->style->bold = emphasis.bold.at(role);
				// Direct2D coalesces equal-colour backgrounds across transparent gaps;
				// underline keeps the pair distinct without replacing the stock renderer.
				if (matched || spelling || endpoint)
					run->style->underline = matched || spelling || underline_drawing_endpoints;
				run->runs.Add(text);
				paragraph.projection->runs.Add(run);
				begin = next;
			}
			if (paragraph.end > token_end)
				break;
			++paragraph_index;
		}
		token_begin = token_end;
	}
	if (token_begin != dialogue.size())
		throw std::logic_error("ASS syntax ranges do not cover the dialogue text");
	for (auto& paragraph : paragraphs) {
		if (paragraph.text.Length() == 0)
			paragraph.projection->runs.Add(vl::Ptr(new DocumentTextRun));
		if (paragraph.projection->ConvertToText(true) != paragraph.text)
			throw std::logic_error("ASS syntax projection changed the native paragraph text");
	}
	for (std::size_t i = 0; i < paragraphs.size(); ++i)
		model->paragraphs[static_cast<vl::vint>(i)]->runs = std::move(paragraphs[i].projection->runs);
	if (!paragraphs.empty())
		editor.NotifyParagraphUpdated(0, model->paragraphs.Count(), model->paragraphs.Count(), false, true);
	return misspellings;
}
}
