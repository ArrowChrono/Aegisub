#pragma once

#include <GacUI.h>

#include <vector>

namespace aegisub::gacui {

// wx hands every help string to the native tooltip control, which wraps it at its
// 300-pixel default maximum. GacUI instead sizes a tooltip popup to the minimum
// its content asks for, and an unwrapped label reports its whole first line as
// that minimum, so Aegisub's sentences reach well past the screen edge. Wrapping
// the label makes the popup take the requested width and grow vertically instead.
inline constexpr vl::vint TooltipContentWidth = 300;

// Give `owner` `content` as its tooltip, wrapped to TooltipContentWidth. The
// label's text element is the one the control template owns, and the wrap flags
// have to reach it because the control itself exposes no wrapping option.
inline void InstallTooltip(vl::presentation::controls::GuiControl *owner, vl::presentation::controls::GuiControl *content) {
	std::vector<vl::presentation::compositions::GuiGraphicsComposition *> pending{content->GetBoundsComposition()};
	while (!pending.empty()) {
		auto *node = pending.back();
		pending.pop_back();
		for (auto *child : node->Children())
			pending.push_back(child);
		if (auto element = node->GetOwnedElement()) {
			if (auto *text = dynamic_cast<vl::presentation::elements::GuiSolidLabelElement *>(element.Obj())) {
				text->SetWrapLine(true);
				text->SetWrapLineHeightCalculation(true);
			}
		}
	}
	owner->SetTooltipControl(content);
	owner->SetTooltipWidth(TooltipContentWidth);
}

}
