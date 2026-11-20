#include "font_family_input.h"

#include <string>

namespace aegisub::gacui {
FontFamilyInputMatch MatchFontFamilyInput(vl::WString const& text, std::span<FontFamilyChoice const> choices, bool contains) {
	FontFamilyInputMatch result;
	auto query = vl::wlower(text);
	if (query.Length() == 0)
		return result;
	std::wstring needle(query.Buffer(), static_cast<std::size_t>(query.Length()));
	for (std::size_t index = 0; index < choices.size(); ++index) {
		auto const& choice = choices[index];
		auto wide = vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(choice.label.data()), static_cast<vl::vint>(choice.label.size())));
		auto folded = vl::wlower(wide);
		std::wstring label(folded.Buffer(), static_cast<std::size_t>(folded.Length()));
		if (!result.exact_family_id && label == needle)
			result.exact_family_id = choice.family_id;
		if (result.first_match < 0 && (contains ? label.find(needle) != std::wstring::npos : label.starts_with(needle)))
			result.first_match = static_cast<vl::vint>(index);
	}
	return result;
}

void RevealFontFamilyInputMatch(vl::presentation::controls::GuiComboBoxListControl& combo,
								vl::presentation::controls::GuiTextList& list, vl::vint index, bool opening, bool auto_expand) {
	// The combo's selected index commits a family and dismisses its menu.
	// Typing only changes the list's highlight.
	if (index < 0) {
		list.ClearSelection();
		if (!opening)
			combo.SetSubMenuOpening(false);
		return;
	}
	if (auto_expand && !opening)
		combo.SetSubMenuOpening(true);
	if (combo.GetSubMenuOpening()) {
		list.SetSelected(index, true);
		list.EnsureItemVisible(index);
	}
}
}
