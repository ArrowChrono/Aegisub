#pragma once
#include "theme_service.h"
class wxAnyButton;
class wxBitmapBundle;
class wxPropertyGrid;
class wxStyledTextCtrl;
namespace aegisub::theme {
ThemeService& Themes();
void BindButtonIcon(wxAnyButton *button, std::function<wxBitmapBundle()> icon);
void ApplyPropertyGridTheme(wxPropertyGrid *grid, ResolvedTheme const& theme);
void ApplyStcSelectionRendering(wxStyledTextCtrl *ctrl, EditorPalette const& editor);
void ApplyStcBaseTheme(wxStyledTextCtrl *ctrl, EditorPalette const& editor);
Color ResolveColourSwatchFrame(Color swatch, Color editor_bg, ResolvedTheme const& theme);
}
