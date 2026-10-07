#pragma once
#include "time_display_mode.h"
#include <GacUI.h>
#include <optional>
namespace aegisub::gacui {
int ParseTimingText(vl::WString const& text, bool exact);
void HandleTimingCharacter(vl::presentation::controls::GuiSinglelineTextBox *control, vl::presentation::compositions::GuiCharEventArgs& args, SubtitleTimeDisplayMode mode);
std::optional<bool> HandleTimingClipboard(vl::presentation::controls::GuiSinglelineTextBox *control, vl::presentation::NativeWindowKeyInfo const& info, SubtitleTimeDisplayMode mode);
bool HandleTimingDelete(vl::presentation::controls::GuiSinglelineTextBox *control, vl::presentation::NativeWindowKeyInfo const& info, SubtitleTimeDisplayMode mode);
}
