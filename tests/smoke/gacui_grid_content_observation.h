#pragma once

#include "AegisubSubtitleGridRow.h"

#include <GacUI.h>

namespace aegisub::gacui::smoke {

inline bool IsSubtitleGridContentComposition(vl::presentation::compositions::GuiGraphicsComposition *composition) {
	return composition->GetVisible() && dynamic_cast<generated::SubtitleGridFoldGutter *>(composition) == nullptr;
}

}
