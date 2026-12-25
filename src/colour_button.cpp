// Copyright (c) 2013, Thomas Goyne <plorkyeran@aegisub.org>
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

#include "theme/wx_theme_helpers.h"
#include "compat.h"
#include "colour_button.h"

#include "dialogs.h"
#include "theme/color_contrast.h"

AGI_DEFINE_EVENT(EVT_COLOR, agi::Color)

namespace {
wxSize ScaleBitmapSize(wxWindow *parent, wxSize const& size) {
	return parent->FromDIP(size);
}

wxSize ScaleButtonSize(wxWindow *parent, wxSize const& size) {
	auto scaled = ScaleBitmapSize(parent, size);
	auto padding = parent->FromDIP(wxSize(6, 6));
	return wxSize(scaled.GetWidth() + padding.GetWidth(), scaled.GetHeight() + padding.GetHeight());
}
}

ColourButton::ColourButton(wxWindow *parent, wxSize const& size, bool alpha, agi::Color col, wxValidator const& validator)
: wxButton(parent, -1, wxEmptyString, wxDefaultPosition, ScaleButtonSize(parent, size), 0, validator)
, bmp(ScaleBitmapSize(parent, size))
, colour(std::move(col))
{
	theme_connection = aegisub::theme::Themes().Subscribe(aegisub::theme::Domain::Ui, [this] { UpdateBitmap(); });
	UpdateBitmap();
	Bind(wxEVT_BUTTON, [=](wxCommandEvent&) {
		GetColorFromUser(GetParent(), colour, alpha, [=](agi::Color new_color) {
			colour = new_color;
			UpdateBitmap();

			ValueEvent<agi::Color> evt(EVT_COLOR, GetId(), colour);
			evt.SetEventObject(this);
			AddPendingEvent(evt);
		});
	});
}

void ColourButton::UpdateBitmap() {
	wxRect area(bmp.GetSize());
	auto const& ui = aegisub::theme::Themes().Current().ui;
	if (aegisub::theme::ContrastRatio(colour, ui.surface) < 3 && area.width > 2 && area.height > 2) {
		bmp.SetRGB(area, ui.border.r, ui.border.g, ui.border.b);
		area.Deflate(1);
	}
	bmp.SetRGB(area, colour.r, colour.g, colour.b);
	SetBitmapLabel(bmp);
}
