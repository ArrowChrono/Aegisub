#include "ass_syntax_style.h"
#include "subtitle_edit_ops.h"
#include "text_offsets.h"

#include <algorithm>
#include <span>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace aegisub::gacui {

using namespace vl::presentation;

bool AssBodyAnalysis::Read(controls::GuiDocumentViewer& editor, std::string const *expected) {
	auto const model = editor.GetDocument();
	std::string text;
	std::vector<Paragraph> native;
	int bookmark = 0;
	native.reserve(static_cast<std::size_t>(model->paragraphs.Count()));
	for (auto const& paragraph : model->paragraphs) {
		if (!native.empty()) {
			text += "\\N";
			bookmark += 2;
		}
		auto const wide = paragraph->ConvertToText(true);
		auto const bytes = vl::wtou8(wide);
		auto const begin = text.size();
		text.append(reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length()));
		native.push_back({.text = wide, .begin = begin, .end = text.size(), .bookmark = bookmark});
		bookmark += static_cast<int>(wide.Length());
	}
	if (expected && text != *expected)
		return false;
	if (paragraphs.empty() || text != dialogue) {
		tokens = agi::ass::TokenizeDialogueBody(text);
		dialogue = std::move(text);
		InvalidateDiagnostics();
	}
	paragraphs = std::move(native);
	return true;
}

int AssBodyAnalysis::BookmarkOffset(TextPos caret) const {
	auto const& paragraph = paragraphs.at(static_cast<std::size_t>(caret.row));
	if (caret.column < 0 || caret.column > paragraph.text.Length())
		throw std::logic_error("ASS syntax caret is outside the native paragraph");
	// GacUI uses wchar_t columns, which are UTF-16 code units in this host.
	static_assert(sizeof(wchar_t) == sizeof(char16_t));
	return paragraph.bookmark + static_cast<int>(caret.column);
}

TextPos AssBodyAnalysis::CaretPosition(int bookmark) const {
	for (std::size_t row = 0; row < paragraphs.size(); ++row) {
		auto const& paragraph = paragraphs[row];
		auto const length = static_cast<int>(paragraph.text.Length());
		if (bookmark <= paragraph.bookmark + length || row + 1 == paragraphs.size())
			return TextPos(static_cast<vl::vint>(row), std::clamp(bookmark - paragraph.bookmark, 0, length));
	}
	throw std::logic_error("ASS body has no paragraph for its caret");
}

void AssBodyAnalysis::UpdateDiagnostics(agi::SpellChecker *checker) {
	if (!diagnostics_dirty && styled_checker == checker)
		return;
	// Word segmentation and drawing classification both change token boundaries.
	auto derived = tokens;
	if (checker)
		agi::ass::SplitWords(dialogue, derived);
	else
		agi::ass::MarkDrawings(dialogue, derived);
	styles = agi::ass::SyntaxHighlight(dialogue, derived, checker);
	misspellings.clear();
	std::size_t begin = 0;
	for (auto const& token : styles) {
		if (token.length > dialogue.size() - begin)
			throw std::logic_error("ASS syntax ranges exceed the dialogue text");
		if (token.type == agi::ass::SyntaxStyle::SPELLING)
			misspellings.push_back({.start = begin, .length = token.length});
		begin += token.length;
	}
	if (begin != dialogue.size())
		throw std::logic_error("ASS syntax ranges do not cover the dialogue text");
	styled_checker = checker;
	diagnostics_dirty = false;
}

void AssBodyAnalysis::Project(controls::GuiDocumentViewer& editor, AssSyntaxPalette const& palette, bool underline_drawing_endpoints, AssSyntaxEmphasis const& emphasis) {
	auto const model = editor.GetDocument();
	std::vector<vl::Ptr<DocumentParagraphRun>> projection;
	projection.reserve(paragraphs.size());
	for (std::size_t i = 0; i < paragraphs.size(); ++i)
		projection.push_back(vl::Ptr(new DocumentParagraphRun));
	brackets.clear();
	bracket_pair = emphasis.highlight_brackets && !paragraphs.empty()
		? subtitle_edit_ops::FindMatchingBrackets(dialogue, ByteOffsetOf(dialogue, BookmarkOffset(editor.GetCaretEnd())))
		: std::nullopt;
	std::size_t token_begin = 0;
	std::size_t row = 0;
	for (auto const& token : styles) {
		auto const token_end = token_begin + token.length;
		bool const spelling = token.type == agi::ass::SyntaxStyle::SPELLING;
		bool const endpoint = token.type == agi::ass::SyntaxStyle::DRAWING_ENDPOINT_X || token.type == agi::ass::SyntaxStyle::DRAWING_ENDPOINT_Y;
		auto const role = static_cast<std::size_t>(spelling ? agi::ass::SyntaxStyle::NORMAL : token.type);
		while (row < paragraphs.size() && paragraphs[row].begin < token_end) {
			auto const& paragraph = paragraphs[row];
			auto begin = std::max(token_begin, paragraph.begin);
			auto const end = std::min(token_end, paragraph.end);
			while (begin < end) {
				auto next = end;
				bool bracket = false;
				if (emphasis.highlight_brackets) {
					auto const pos = std::string_view(dialogue).substr(begin, end - begin).find_first_of("{}()");
					bracket = pos == 0;
					if (pos != std::string_view::npos)
						next = begin + (bracket ? 1 : pos);
				}
				auto text = vl::Ptr(new DocumentTextRun);
				text->text = vl::u8tow(vl::U8String::CopyFrom(
					reinterpret_cast<char8_t const *>(dialogue.data() + begin), static_cast<vl::vint>(next - begin)));
				auto run = vl::Ptr(new DocumentStylePropertiesRun);
				run->style = vl::Ptr(new DocumentStyleProperties);
				run->style->color = palette.at(role);
				run->style->bold = emphasis.bold.at(role);
				bool const underline = spelling || (endpoint && underline_drawing_endpoints);
				if (bracket) {
					auto const offset = static_cast<int>(begin);
					brackets.push_back({.offset = offset, .row = static_cast<vl::vint>(row), .style = run->style, .underline = underline});
					bool const matched = bracket_pair && (offset == bracket_pair->first || offset == bracket_pair->second);
					run->style->underline = underline || matched;
				}
				else if (spelling || endpoint)
					run->style->underline = underline;
				run->runs.Add(text);
				projection[row]->runs.Add(run);
				begin = next;
			}
			if (paragraph.end > token_end)
				break;
			++row;
		}
		token_begin = token_end;
	}
	for (std::size_t i = 0; i < paragraphs.size(); ++i) {
		if (paragraphs[i].text.Length() == 0)
			projection[i]->runs.Add(vl::Ptr(new DocumentTextRun));
		if (projection[i]->ConvertToText(true) != paragraphs[i].text)
			throw std::logic_error("ASS syntax projection changed the native paragraph text");
		model->paragraphs[static_cast<vl::vint>(i)]->runs = std::move(projection[i]->runs);
	}
	if (!paragraphs.empty())
		editor.NotifyParagraphUpdated(0, model->paragraphs.Count(), model->paragraphs.Count(), false, true);
}

void AssBodyAnalysis::UpdateBrackets(controls::GuiDocumentViewer& editor) {
	if (brackets.empty())
		return;
	auto const match = subtitle_edit_ops::FindMatchingBrackets(dialogue, ByteOffsetOf(dialogue, BookmarkOffset(editor.GetCaretEnd())));
	if (match == bracket_pair)
		return;
	// Only the old and new pair can change. Mutate the owned runs without
	// going through EditStyle, which would create a native undo step.
	std::array<vl::vint, 4> dirty_rows{};
	std::size_t count = 0;
	auto set_pair = [&](auto const& pair, bool matched) {
		if (!pair)
			return;
		for (auto offset : {pair->first, pair->second}) {
			auto const bracket = std::ranges::lower_bound(brackets, offset, {}, &Bracket::offset);
			if (bracket == brackets.end() || bracket->offset != offset)
				throw std::logic_error("Matched bracket has no native style run");
			bracket->style->underline = bracket->underline || matched;
			auto const rows = std::span(dirty_rows).first(count);
			if (std::ranges::find(rows, bracket->row) == rows.end())
				dirty_rows[count++] = bracket->row;
		}
	};
	set_pair(bracket_pair, false);
	set_pair(match, true);
	bracket_pair = match;
	for (auto row : std::span(dirty_rows).first(count))
		editor.NotifyParagraphUpdated(row, 1, 1, false, true);
}
}
