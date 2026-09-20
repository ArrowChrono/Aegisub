#include "version.h"

#include <GacUI.h>

#include <memory>

void GuiMain() {
	using vl::presentation::Size;
	using vl::presentation::controls::GuiWindow;
	using vl::presentation::theme::ThemeName;

	auto window = std::make_unique<GuiWindow>(ThemeName::Window);
	// This wx-free core call verifies the native link without creating a session
	// or touching the production host's configuration and runtime services.
	window->SetText(L"AegisubGac | Core " + vl::atow(GetAegisubShortVersionString()));
	window->SetClientSize(Size(960, 640));
	window->GetBoundsComposition()->SetPreferredMinSize(Size(480, 320));
	window->SetSizeBox(true);
	window->MoveToScreenCenter();

	vl::presentation::controls::GetApplication()->Run(window.get());
}
