#pragma once

#include <GacUI.h>

#include <cstddef>

namespace aegisub::gacui {

// The five widths the resource pack carries for one control bitmap.
struct NativeBitmapFrames {
	unsigned char const *data[5];
	std::size_t length[5];
};

void SetToolbarIconTemplate(vl::presentation::controls::GuiButton& button, bool selected_as_pressed = false);
[[nodiscard]] vl::vint ToolbarIconSize();
void ApplyToolbarBitmap(vl::presentation::controls::GuiControl& button, vl::presentation::elements::GuiImageFrameElement& image, NativeBitmapFrames const& frames);

void SetBitmapImage(vl::presentation::elements::GuiImageFrameElement& image, NativeBitmapFrames const& frames, vl::vint logical_width);

// Replace a themed control's text with a resource pack bitmap that fills it,
// inset by the given number of pixels on every side. The control keeps the
// size it was given: the bitmap is stretched into the remaining box, and its
// enabled state decides whether the grayed form is shown.
void SetControlBitmap(vl::presentation::controls::GuiControl& control, NativeBitmapFrames const& frames, vl::vint inset);

}

#define AEGISUB_NATIVE_BITMAP(name)                                                                       \
	::aegisub::gacui::NativeBitmapFrames {                                                                \
		{name##_16, name##_24, name##_32, name##_48, name##_64},                                          \
		{ sizeof(name##_16), sizeof(name##_24), sizeof(name##_32), sizeof(name##_48), sizeof(name##_64) } \
	}
