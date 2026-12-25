#include "wx_theme_helpers.h"
#include "color_contrast.h"
#include "../compat.h"
#include <wx/anybutton.h>
#include <wx/propgrid/propgrid.h>
#include <wx/stc/stc.h>
namespace aegisub::theme {
void BindButtonIcon(wxAnyButton *button, std::function<wxBitmapBundle()> icon) {
	button->SetBitmap(icon());
	auto connection = std::make_shared<ThemeSubscription>(Themes().Subscribe(Domain::Icons, [button, icon = std::move(icon)] {
		if (!button->IsBeingDeleted()) button->SetBitmap(icon());
	}));
	button->Bind(wxEVT_DESTROY, [connection](wxWindowDestroyEvent& event) {
		connection->Disconnect();
		event.Skip();
	});
}
void ApplyPropertyGridTheme(wxPropertyGrid *grid, ResolvedTheme const& theme) {
	auto const& ui = theme.ui;
	auto const& pg = theme.property_grid;
	grid->SetBackgroundColour(to_wx(ui.window));
	grid->SetEmptySpaceColour(to_wx(ui.window));
	grid->SetCellBackgroundColour(to_wx(ui.window));
	grid->SetCellTextColour(to_wx(ui.text));
	grid->SetCellDisabledTextColour(to_wx(ui.disabled_fg));
	grid->SetMarginColour(to_wx(pg.margin));
	grid->SetLineColour(to_wx(pg.line));
	grid->SetCaptionBackgroundColour(to_wx(pg.caption));
	grid->SetCaptionTextColour(to_wx(pg.caption_text));
	grid->SetSelectionBackgroundColour(to_wx(ui.selection_bg));
	grid->SetSelectionTextColour(to_wx(ui.selection_fg));
	// wxPG copies colours into the active editor at creation. Keep its pending value and focus.
	if (auto *editor = grid->GetEditorControl()) {
		editor->SetForegroundColour(to_wx(ui.text));
		editor->SetBackgroundColour(to_wx(ui.window));
		editor->Refresh();
	}
	grid->Refresh();
}
void ApplyStcSelectionRendering(wxStyledTextCtrl *ctrl, EditorPalette const& editor) {
	// A selection foreground splits CJK shaping runs on MSW/GDI.
	ctrl->SetSelForeground(editor.selection_fg.has_value(), to_wx(editor.selection_fg.value_or(editor.caret)));
	if (editor.selection_fg) ctrl->SetAdditionalSelForeground(to_wx(*editor.selection_fg));
	ctrl->SetSelBackground(true, to_wx(editor.selection_bg));
	ctrl->SetAdditionalSelBackground(to_wx(editor.additional_selection_bg));
}
void ApplyStcBaseTheme(wxStyledTextCtrl *ctrl, EditorPalette const& editor) {
	ctrl->StyleSetBackground(wxSTC_STYLE_DEFAULT, to_wx(editor.bg));
	ctrl->StyleSetForeground(wxSTC_STYLE_DEFAULT, to_wx(editor.syntax.at("Normal").fg));
	ctrl->SetCaretForeground(to_wx(editor.caret));
	ctrl->CallTipSetBackground(to_wx(editor.tip_bg));
	ctrl->CallTipSetForeground(to_wx(editor.tip_fg));
	ctrl->CallTipSetForegroundHighlight(to_wx(editor.tip_highlight));
	ApplyStcSelectionRendering(ctrl, editor);
}
Color ResolveColourSwatchFrame(Color swatch, Color editor_bg, ResolvedTheme const& theme) { return ContrastRatio(swatch, editor_bg) < 3 ? theme.editor.swatch_frame_fallback : swatch; }
}
