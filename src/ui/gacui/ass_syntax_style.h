#pragma once

#include <GacUI.h>
#include <libaegisub/ass/dialogue_parser.h>

#include <array>
#include <optional>
#include <vector>

namespace aegisub::gacui {

using AssSyntaxPalette = std::array<vl::presentation::Color, agi::ass::SyntaxStyle::KARAOKE_VARIABLE + 1>;

struct AssSyntaxEmphasis {
	std::array<bool, agi::ass::SyntaxStyle::KARAOKE_VARIABLE + 1> bold{};
	bool highlight_brackets = false;
};

struct AssSpellingRange {
	std::size_t start;
	std::size_t length;
};

class AssBodyAnalysis {
	struct Paragraph {
		vl::WString text;
		std::size_t begin;
		std::size_t end;
		int bookmark;
	};
	struct Bracket {
		int offset;
		vl::vint row;
		vl::Ptr<vl::presentation::DocumentStyleProperties> style;
		bool underline;
	};
	std::string dialogue;
	std::vector<Paragraph> paragraphs;
	std::vector<agi::ass::DialogueToken> tokens;
	std::vector<agi::ass::DialogueToken> styles;
	std::vector<AssSpellingRange> misspellings;
	std::vector<Bracket> brackets;
	std::optional<std::pair<int, int>> bracket_pair;
	agi::SpellChecker *styled_checker = nullptr;
	bool diagnostics_dirty = true;

public:
	// Validate the full native projection before sharing its canonical byte offsets.
	bool Read(vl::presentation::controls::GuiDocumentViewer& editor, std::string const *expected = nullptr);
	void UpdateDiagnostics(agi::SpellChecker *checker);
	void InvalidateDiagnostics() { diagnostics_dirty = true; }
	void Project(vl::presentation::controls::GuiDocumentViewer& editor, AssSyntaxPalette const& palette,
				 bool underline_drawing_endpoints, AssSyntaxEmphasis const& emphasis);
	void UpdateBrackets(vl::presentation::controls::GuiDocumentViewer& editor);
	[[nodiscard]] int BookmarkOffset(vl::presentation::TextPos caret) const;
	[[nodiscard]] vl::presentation::TextPos CaretPosition(int bookmark) const;
	[[nodiscard]] std::string const& Text() const { return dialogue; }
	[[nodiscard]] std::vector<agi::ass::DialogueToken> const& Tokens() const { return tokens; }
	[[nodiscard]] std::vector<AssSpellingRange> const& Misspellings() const { return misspellings; }
};
}
