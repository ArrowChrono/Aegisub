#include "appearance_host.h"
#include "theme_service.h"
#include "../compat.h"
#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>
#include <wx/app.h>
#include <wx/settings.h>
#include <wx/intl.h>
#include <wx/toplevel.h>
#include <wx/weakref.h>
#ifdef __WXMSW__
#include <windows.h>
#endif
namespace aegisub::theme {
namespace {
bool HighContrastEnabled() {
#ifdef __WXMSW__
	HIGHCONTRASTW state{};
	state.cbSize = sizeof state;
	if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof state, &state, 0))
		return (state.dwFlags & HCF_HIGHCONTRASTON) != 0;
	LOG_W("theme") << "SPI_GETHIGHCONTRAST failed: " << GetLastError();
#endif
	return false;
}
AppearanceState Capture() {
	auto color = [](wxSystemColour role) { return from_wx(wxSystemSettings::GetColour(role)); };
	AppearanceState result{};
#if defined(__WXMSW__) && !wxCHECK_VERSION(3, 3, 0)
	// wxMSW 3.2 reports the Windows app preference even when controls stay light.
	bool const dark = wxSystemSettings::GetAppearance().IsUsingDarkBackground();
#else
	bool const dark = wxSystemSettings::GetAppearance().IsDark();
#endif
	result.tone = dark ? ThemeTone::Dark : ThemeTone::Light;
	result.high_contrast = HighContrastEnabled();
	auto& system = result.system;
	system.window = color(wxSYS_COLOUR_WINDOW);
	system.text = color(wxSYS_COLOUR_WINDOWTEXT);
	system.button = color(wxSYS_COLOUR_BTNFACE);
	system.button_text = color(wxSYS_COLOUR_BTNTEXT);
	system.highlight = color(wxSYS_COLOUR_HIGHLIGHT);
	system.highlight_text = color(wxSYS_COLOUR_HIGHLIGHTTEXT);
	system.disabled = color(wxSYS_COLOUR_GRAYTEXT);
	system.workspace = color(wxSYS_COLOUR_APPWORKSPACE);
	system.shadow = color(wxSYS_COLOUR_3DSHADOW);
	system.dark_shadow = color(wxSYS_COLOUR_3DDKSHADOW);
	system.light = color(wxSYS_COLOUR_3DLIGHT);
	return result;
}
}
AppearancePreference ParseAppearance(std::string const& value) {
	if (value == "dark") return AppearancePreference::Dark;
	if (value == "light") return AppearancePreference::Light;
	return AppearancePreference::System;
}
AppearanceState AppearanceHost::ApplyRuntimeAppearance(wxApp& app, AppearancePreference preference) {
	if (applying) return Capture();
	applying = true;
	auto guard = agi::make_scope_exit([this] { applying = false; });
	requested = preference;
	failure.clear();
#if wxCHECK_VERSION(3, 3, 0)
	auto mode = wxApp::Appearance::System;
	if (preference == AppearancePreference::Light) mode = wxApp::Appearance::Light;
	if (preference == AppearancePreference::Dark) mode = wxApp::Appearance::Dark;
#ifdef __WXMSW__
	// Let Windows draw contrast themes. Forcing wx dark menus hides native labels.
	if (HighContrastEnabled()) mode = wxApp::Appearance::Light;
#endif
	auto result = app.SetAppearance(mode);
#ifdef __WXMSW__
	// wxMSW notifies only GetTopWindow() and its non-top-level children.
	// Native controls in other frames and modal dialogs need the same message.
	if (result == wxApp::AppearanceResult::Ok) {
		std::vector<wxWeakRef<wxWindow>> windows;
		for (auto *window : wxTopLevelWindows)
			if (window != app.GetTopWindow()) windows.emplace_back(window);
		for (auto const& window : windows) {
			if (window && !window->IsBeingDeleted() && window->GetHandle())
				::SendMessageW(static_cast<HWND>(window->GetHandle()), WM_SYSCOLORCHANGE, 0, 0);
		}
	}
#endif
	if (result != wxApp::AppearanceResult::Ok)
		failure = result == wxApp::AppearanceResult::CannotChange ? _("This platform cannot change the application appearance.") : _("The platform rejected the requested appearance.");
#else
	(void)app;
	if (preference != AppearancePreference::System)
		failure = _("This version of wxWidgets cannot change the application appearance.");
#endif
	auto state = Capture();
	if (!state.high_contrast && failure.empty() && preference != AppearancePreference::System &&
		(preference == AppearancePreference::Dark) != (state.tone == ThemeTone::Dark))
		failure = _("The system theme overrides this setting.");
	if (!failure.empty()) LOG_W("theme") << "SetAppearance(" << static_cast<int>(preference) << "): " << from_wx(failure);
	return state;
}
void AppearanceHost::RefreshSystemColors(ThemeService& service) {
	if (applying) return;
	auto state = Capture();
	if (state.high_contrast != service.Current().high_contrast)
		state = ApplyRuntimeAppearance(*wxTheApp, requested);
	service.RefreshSystemColors(state.tone, state.high_contrast, state.system);
}
wxString AppearanceHost::Description(ResolvedTheme const& current) const {
	if (current.high_contrast) return _("Using system high contrast colors.");
	auto text = current.tone == ThemeTone::Dark ? _("Current appearance: Dark") : _("Current appearance: Light");
	text += wxS(" — ") + to_wx(current.name);
	if (!failure.empty()) text += wxS("  ") + failure;
	return text;
}
}
