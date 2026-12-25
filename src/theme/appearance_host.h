#pragma once
#include "theme_palette.h"
#include <wx/string.h>
class wxApp;
namespace aegisub::theme {
class ThemeService;
struct AppearanceState {
	ThemeTone tone;
	bool high_contrast;
	SystemColorInputs system;
};
enum class AppearancePreference : unsigned char { System, Light, Dark };
AppearancePreference ParseAppearance(std::string const& value);
class AppearanceHost {
	bool applying = false;
	AppearancePreference requested = AppearancePreference::System;
	wxString failure;

	public:
	AppearanceState ApplyRuntimeAppearance(wxApp& app, AppearancePreference preference);
	[[nodiscard]] wxString Description(ResolvedTheme const& current) const;
	[[nodiscard]] bool IsApplying() const { return applying; }
	void RefreshSystemColors(ThemeService& service);
};
}
