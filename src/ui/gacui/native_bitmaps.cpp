#include "native_bitmaps.h"
#include "options.h"

#include <AegisubToolbarIcon.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include <algorithm>
#include <map>
#include <cstdint>
#include <limits>

namespace aegisub::gacui {
namespace {

using vl::presentation::INativeImage;
using vl::presentation::compositions::GuiBoundsComposition;
using vl::presentation::compositions::GuiEventArgs;
using vl::presentation::compositions::GuiGraphicsComposition;
using vl::presentation::controls::GuiControl;
using vl::presentation::elements::GuiImageFrameElement;

// The widths NativeBitmapFrames lists, so a frame can be chosen by size.
constexpr int FrameWidths[] = {16, 24, 32, 48, 64};

// A frame decodes once per resource array and every control showing it shares
// that image, because the element only ever holds a reference to it. Controls
// are built on the UI thread, so the cache needs no lock.
std::map<unsigned char const *, vl::Ptr<INativeImage>> Decoded;

vl::Ptr<INativeImage> DecodeFrame(NativeBitmapFrames const& frames, vl::vint device_width) {
	auto slot = 4;
	for (auto i = 0; i < 5; i++) {
		if (FrameWidths[i] >= device_width) {
			slot = i;
			break;
		}
	}
	auto const [entry, inserted] = Decoded.try_emplace(frames.data[slot], nullptr);
	if (!inserted) {
		return entry->second;
	}
	if (auto *service = vl::presentation::GetCurrentController()->ImageService()) {
		entry->second = service->CreateImageFromMemory(const_cast<unsigned char *>(frames.data[slot]), static_cast<vl::vint>(frames.length[slot]));
	}
	return entry->second;
}
}

void SetBitmapImage(vl::presentation::elements::GuiImageFrameElement& image, NativeBitmapFrames const& frames, vl::vint logical_width) {
	auto const device_width = std::max<vl::vint>(1, static_cast<vl::vint>(logical_width * static_cast<double>(::GetDpiForSystem()) / 96.0));
	image.SetImage(DecodeFrame(frames, device_width));
}

void SetToolbarIconTemplate(vl::presentation::controls::GuiButton& button, bool selected_as_pressed) {
	auto const theme = button.GetControlThemeName();
	button.SetControlTemplate([theme, selected_as_pressed](vl::reflection::description::Value const& value) -> vl::presentation::templates::GuiControlTemplate * {
		auto *style = vl::presentation::theme::GetCurrentTheme()->CreateStyle(theme)(value);
		auto *button_style = dynamic_cast<vl::presentation::templates::GuiButtonTemplate *>(style);
		if (!button_style) {
			vl::presentation::compositions::SafeDeleteComposition(style);
			throw vl::Error(L"Toolbar icons require a button theme.");
		}
		auto *layout = new generated::ToolbarIconButtonTemplate;
		layout->InstallTheme(button_style, selected_as_pressed);
		return layout;
	});
}

vl::vint ToolbarIconSize() {
	return static_cast<vl::vint>(std::clamp<std::int64_t>((config::opt ? OPT_GET("App/Toolbar Icon Size")->GetInt() : 16), 0, std::numeric_limits<int>::max()));
}

void ApplyToolbarBitmap(GuiControl& button, GuiImageFrameElement& image, NativeBitmapFrames const& frames) {
	auto const icon_size = ToolbarIconSize();
	auto const button_size = icon_size + 8;
	button.GetBoundsComposition()->SetPreferredMinSize(vl::presentation::Size(button_size, button_size));
	image.GetOwnerComposition()->SetVisible(icon_size > 0);
	SetBitmapImage(image, frames, icon_size);
}

void SetControlBitmap(GuiControl& control, NativeBitmapFrames const& frames, vl::vint inset) {
	// GacUI measures compositions in 96-dpi units and lets the render target
	// scale them, so the frame that lands on whole device pixels is the one
	// sized for the box at the current scale rather than the box itself.
	auto const box = control.GetBoundsComposition()->GetPreferredMinSize();
	auto const icon = std::min(box.x, box.y) - (2 * inset);
	auto const device = std::max<vl::vint>(1, static_cast<vl::vint>(icon * static_cast<double>(::GetDpiForSystem()) / 96.0));

	control.SetText(L"");
	auto *composition = new GuiBoundsComposition;
	composition->SetAlignmentToParent({inset, inset, inset, inset});
	vl::Ptr<GuiImageFrameElement> element(GuiImageFrameElement::Create());
	element->SetStretch(true);
	element->SetEnabled(control.GetVisuallyEnabled());
	element->SetImage(DecodeFrame(frames, device));
	composition->SetOwnedElement(element);
	control.GetBoundsComposition()->AddChild(composition);
	// The event lives as long as the control, so the handler needs no detach.
	control.VisuallyEnabledChanged.AttachLambda([element, owner = &control](GuiGraphicsComposition *, GuiEventArgs&) {
		element->SetEnabled(owner->GetVisuallyEnabled());
	});
}

}
