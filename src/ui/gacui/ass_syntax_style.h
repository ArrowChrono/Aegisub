#pragma once

#include <GacUI.h>
#include <libaegisub/ass/dialogue_parser.h>

#include <array>

namespace aegisub::gacui {

using AssSyntaxPalette = std::array<vl::presentation::Color, agi::ass::SyntaxStyle::KARAOKE_VARIABLE + 1>;

void ApplyAssSyntaxStyle(vl::presentation::controls::GuiMultilineTextBox& editor, AssSyntaxPalette const& palette);

}
