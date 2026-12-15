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

#include <libaegisub/signal.h>

#include <utility>

class wxStyledTextCtrl;
class wxStyledTextEvent;
class wxTextEntryBase;
class wxControl;
class wxEvent;
class wxTextCtrl;

class TextSelectionController {
	long selection_start = 0;
	long selection_end = 0;
	long insertion_point = 0;
	bool changing = false;

#ifdef WITH_WXSTC
	bool use_stc = false;
#endif
	wxTextEntryBase* ctrl_te = nullptr;
	wxControl* ctrl_ctl = nullptr;

	std::pair<long, long> ControlPositions(long start, long end) const;
	void UnbindControl();
	void UpdateUI(wxEvent& evt);

	agi::signal::Signal<> AnnounceSelectionChanged;

public:
	void SetSelection(long start, long end);
	void SetInsertionPoint(long point);

	long GetSelectionStart() const { return selection_start; }
	long GetSelectionEnd() const { return selection_end; }
	long GetInsertionPoint() const { return insertion_point; }

#ifdef WITH_WXSTC
	void SetControl(wxStyledTextCtrl* ctrl);
#endif
	void SetControl(wxTextCtrl* ctrl);
	~TextSelectionController();

	DEFINE_SIGNAL_ADDERS(AnnounceSelectionChanged, AddSelectionListener)
};
