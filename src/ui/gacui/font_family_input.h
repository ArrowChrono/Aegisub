#pragma once

#include "font_family_selection_model.h"

#include <GacUI.h>
#include <optional>
#include <span>

namespace aegisub::gacui {
struct FontFamilyInputMatch {
	vl::vint first_match = -1;
	std::optional<FontFamilyId> exact_family_id;
};

FontFamilyInputMatch MatchFontFamilyInput(vl::WString const& text, std::span<FontFamilyChoice const> choices, bool contains);
void RevealFontFamilyInputMatch(vl::presentation::controls::GuiComboBoxListControl& combo,
								vl::presentation::controls::GuiTextList& list, vl::vint index, bool opening, bool auto_expand);
}
