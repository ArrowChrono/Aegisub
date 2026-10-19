// Copyright (c) 2011, Thomas Goyne <plorkyeran@aegisub.org>
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
// ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
//
// Aegisub Project http://www.aegisub.org/

#include "visual_tool_drag.h"

#include "compat.h"
#include "libresrc/libresrc.h"
#include "options.h"
#include "utils.h"

#include <wx/toolbar.h>

VisualToolDrag::VisualToolDrag(VideoDisplay *parent, agi::Context *context)
	: VisualToolEditAdapter(parent, context, aegisub::visual_edit::Mode::Drag) {}

void VisualToolDrag::SetToolbar(wxToolBar *tb) {
	if (toolbar)
		toolbar->Unbind(wxEVT_TOOL, &VisualToolDrag::OnSubTool, this);
	toolbar = tb;
	const int icon_size = GetVideoUiIconSize(toolbar, OPT_GET("App/Toolbar Icon Size")->GetInt());
	toolbar->SetToolBitmapSize(wxSize(icon_size, icon_size));
	toolbar->AddSeparator();
	move_pos_button = toolbar->AddTool(wxID_ANY, _("Toggle between \\move and \\pos"),
									   wxBitmapBundle::FromBitmap(CMD_ICON_GET(visual_move_conv_move, wxLayout_Default, icon_size)),
									   _("Toggle between \\move and \\pos"), wxITEM_CHECK)
						  ->GetId();
	button_is_move = true;
	UpdateToolbar();
	toolbar->Realize();
	toolbar->Show(true);
	toolbar->Bind(wxEVT_TOOL, &VisualToolDrag::OnSubTool, this);
}

void VisualToolDrag::UpdateToolbar() {
	if (!toolbar)
		return;
	bool to_move = !controller.ActiveLineHasMove();
	if (to_move != button_is_move) {
		const int icon_size = GetVideoUiIconSize(toolbar, OPT_GET("App/Toolbar Icon Size")->GetInt());
		if (to_move)
			toolbar->SetToolNormalBitmap(move_pos_button, wxBitmapBundle::FromBitmap(CMD_ICON_GET(visual_move_conv_move, wxLayout_Default, icon_size)));
		else
			toolbar->SetToolNormalBitmap(move_pos_button, wxBitmapBundle::FromBitmap(CMD_ICON_GET(visual_move_conv_pos, wxLayout_Default, icon_size)));
		button_is_move = to_move;
	}
	toolbar->ToggleTool(move_pos_button, !to_move);
}

void VisualToolDrag::OnSubTool(wxCommandEvent&) { ToggleMovePosition(); }
