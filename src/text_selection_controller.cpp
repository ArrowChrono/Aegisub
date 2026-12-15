// Copyright (c) 2014, Thomas Goyne <plorkyeran@aegisub.org>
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

#include "text_selection_controller.h"

#include <algorithm>
#include <unicode/utf8.h>
#include <unicode/utf16.h>
#include <wx/textctrl.h>

#ifdef WITH_WXSTC
#include <wx/stc/stc.h>

void TextSelectionController::SetControl(wxStyledTextCtrl* ctrl) {
	UnbindControl();
	this->ctrl_te = ctrl;
	this->ctrl_ctl = ctrl;
	if (ctrl)
		ctrl->Bind(wxEVT_STC_UPDATEUI, &TextSelectionController::UpdateUI, this);
	use_stc = true;
}
#endif

void TextSelectionController::SetControl(wxTextCtrl* ctrl) {
	UnbindControl();
	this->ctrl_te = ctrl;
	this->ctrl_ctl = ctrl;
	if (ctrl) {
		ctrl->Bind(wxEVT_KEY_UP, &TextSelectionController::UpdateUI, this);
		ctrl->Bind(wxEVT_LEFT_UP, &TextSelectionController::UpdateUI, this);
	}
#ifdef WITH_WXSTC
	use_stc = false;
#endif
}

TextSelectionController::~TextSelectionController() {
	UnbindControl();
}

void TextSelectionController::UnbindControl() {
	if (!ctrl_ctl) return;
#ifdef WITH_WXSTC
	if (use_stc) {
		ctrl_ctl->Unbind(wxEVT_STC_UPDATEUI, &TextSelectionController::UpdateUI, this);
		return;
	}
#endif
	ctrl_ctl->Unbind(wxEVT_KEY_UP, &TextSelectionController::UpdateUI, this);
	ctrl_ctl->Unbind(wxEVT_LEFT_UP, &TextSelectionController::UpdateUI, this);
}

void TextSelectionController::UpdateUI(wxEvent& evt) {
	evt.Skip();
	if (changing) return;

	bool changed = false;
	long tmp_insertion, tmp_start, tmp_end;
	tmp_insertion = ctrl_te->GetInsertionPoint();
	ctrl_te->GetSelection(&tmp_start, &tmp_end);
#ifdef WITH_WXSTC
	if (!use_stc) {
#endif
		// wxTextCtrl positions are native offsets, while bookmarks use UTF-8 bytes.
		tmp_insertion = ctrl_te->GetRange(0, tmp_insertion).utf8_str().length();
		tmp_start = ctrl_te->GetRange(0, tmp_start).utf8_str().length();
		tmp_end = ctrl_te->GetRange(0, tmp_end).utf8_str().length();
#ifdef WITH_WXSTC
	}
#endif
	if (tmp_insertion != insertion_point || tmp_start != selection_start || tmp_end != selection_end) {
		insertion_point = tmp_insertion;
		selection_start = tmp_start;
		selection_end = tmp_end;
		changed = true;
	}
	if (changed) AnnounceSelectionChanged();
}

std::pair<long, long> TextSelectionController::ControlPositions(long start, long end) const {
#ifdef WITH_WXSTC
	if (use_stc) return {start, end};
#endif
	if (start == 0 && end == 0) return {0, 0};

	auto const text = ctrl_te->GetValue();
	auto const utf8 = text.utf8_str();
#ifdef __WXMSW__
	// wx normalizes CRLF to LF in GetValue(), but plain edit controls count both units.
	bool const crlf = ctrl_te->GetLastPosition() > static_cast<long>(text.length());
#endif
	// Walk the two endpoints in byte order, rounding partial characters forward.
	size_t offset = 0;
	long position = 0;
	auto advance = [&](size_t target) {
		while (offset < target && offset < utf8.length()) {
			UChar32 c;
			U8_NEXT(utf8.data(), offset, utf8.length(), c);
#if defined(__WXMSW__) || defined(__WXOSX__)
			position += U16_LENGTH(c);
#else
			++position;
#endif
#ifdef __WXMSW__
			if (crlf && c == '\n') ++position;
#endif
		}
		return position;
	};
	auto const first = static_cast<size_t>(start);
	auto const last = static_cast<size_t>(end);
	long const low = advance(std::min(first, last));
	long const high = advance(std::max(first, last));
	return first <= last ? std::pair{low, high} : std::pair{high, low};
}

void TextSelectionController::SetInsertionPoint(long position) {
	changing = true;
	if (insertion_point != position) {
		insertion_point = position;
		if (ctrl_te)
			ctrl_te->SetInsertionPoint(ControlPositions(position, position).first);
	}
	changing = false;
	AnnounceSelectionChanged();
}

void TextSelectionController::SetSelection(long start, long end) {
	changing = true;
	selection_start = start;
	selection_end = end;
	if (ctrl_te) {
		auto const [from, to] = ControlPositions(start, end);
		ctrl_te->SetSelection(from, to);
	}
	changing = false;
	AnnounceSelectionChanged();
}
