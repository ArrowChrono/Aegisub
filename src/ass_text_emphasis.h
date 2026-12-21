#pragma once

#include "ass/tag_definition.h"
#include "ass_compat.h"
#include "ass_dialogue.h"
#include "ass_style.h"
#include "ass_style_resolution.h"

namespace aegisub::ass {
// Static export and caret toggles share the effective switch slot.
inline bool ReadEmphasisSwitch(AssOverrideTag const& tag, bool baseline) {
	auto const raw = tag.Params.front().Get(std::string{});
	auto const value = FontNumberArgument(raw);
	if (value.empty()) {
		return baseline;
	}
	int number = 0;
	AssCompat::ParseInteger(value, number);
	return number != 0;
}

// Static export keeps the event baseline for empty switches. A named reset
// replaces all four attributes without changing the event's baseline.
struct TextEmphasis {
	bool bold = false;
	bool italic = false;
	bool strike = false;
	bool underline = false;

	explicit TextEmphasis(AssStyle const *style) {
		if (style) {
			bold = style->bold;
			italic = style->italic;
			strike = style->strikeout;
			underline = style->underline;
		}
	}

	void Apply(AssOverrideTag const& tag, AssFile const& file, AssStyle const *event) {
		if (auto name = tag.ResetStyleName()) {
			auto const *style = name->empty() ? nullptr : ass_style_resolution::ResolveResetStyle(file, *name);
			*this = TextEmphasis(style ? style : event);
			return;
		}
		if (!tag.IsValid() || tag.Name.size() != 2 || tag.Params.empty()) {
			return;
		}
		switch (tag.Name[1]) {
			case 'b': bold = ReadEmphasisSwitch(tag, event && event->bold); break;
			case 'i': italic = ReadEmphasisSwitch(tag, event && event->italic); break;
			case 's': strike = ReadEmphasisSwitch(tag, event && event->strikeout); break;
			case 'u': underline = ReadEmphasisSwitch(tag, event && event->underline); break;
		}
	}
};

template <class Emit>
void VisitStyledText(AssFile const& file, AssDialogue const& line, Emit emit) {
	auto const *style = ass_style_resolution::ResolveEventStyle(file, line.Style.get());
	TextEmphasis emphasis(style);
	for (auto const& block : line.ParseTags()) {
		if (block->GetType() == AssBlockType::OVERRIDE) {
			for (auto const& tag : static_cast<AssDialogueBlockOverride const&>(*block).Tags) {
				emphasis.Apply(tag, file, style);
			}
		}
		else if (block->GetType() == AssBlockType::PLAIN) {
			emit(block->GetRawText(), emphasis);
		}
	}
}
}
