#pragma once

#include <GacUI.h>
#include <libaegisub/ass/dialogue_parser.h>

#include <array>
#include <vector>

namespace aegisub::gacui {

using AssSyntaxPalette = std::array<vl::presentation::Color, agi::ass::SyntaxStyle::KARAOKE_VARIABLE + 1>;

struct AssSpellingRange {
	std::size_t start;
	std::size_t length;
};

std::vector<AssSpellingRange> ApplyAssSyntaxStyle(vl::presentation::controls::GuiDocumentViewer& editor, AssSyntaxPalette const& palette, bool underline_drawing_endpoints, agi::SpellChecker *spellchecker = nullptr);
}
