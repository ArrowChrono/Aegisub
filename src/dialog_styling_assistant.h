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

#include <libaegisub/signal.h>
#include "ass_style_resolution.h"

#include <memory>
#include <wx/dialog.h>

class AssDialogue;
class PersistLocation;
class wxActivateEvent;
class wxButton;
class wxCheckBox;
class wxCommandEvent;
class wxKeyEvent;
class wxListBox;
class wxTextCtrl;
namespace agi { struct Context; }
namespace aegisub { class SubtitleCommandSession; }

class DialogStyling final : public wxDialog {
	friend class GuiTestWxBoundary;
	aegisub::ass_style_resolution::StyleResolutionGraph definitions;
	bool row_borrows_ready = true;
	agi::Context *c;
	agi::signal::Connection active_line_connection;
	agi::signal::Connection styles_connection, theme_connection;
	void ApplyStyleColour(bool error);
	void RefreshStyles(int type);
	void UpdateStyleFeedback();
	std::unique_ptr<aegisub::SubtitleCommandSession> command_session;

	wxButton *style_issue;
	wxButton *play_audio;
	wxButton *play_video;
	wxCheckBox *auto_seek;
	wxListBox *style_list;
	wxTextCtrl *current_line_text;
	wxTextCtrl *style_name;
	wxString typed_prefix;

	int FindCompletion(wxString const& prefix) const;
	void SetStyleName(wxString const& name);

	void OnActivate(wxActivateEvent &evt);
	void OnKeyDown(wxKeyEvent &evt);
	void OnCharHook(wxKeyEvent &evt);
	void OnListClicked(wxCommandEvent &evt);
	void OnPlayAudioButton(wxCommandEvent &evt);
	void OnPlayVideoButton(wxCommandEvent &evt);
	void OnStyleBoxModified(wxCommandEvent &evt);

	void OnActiveLineChanged(AssDialogue *);

	AssDialogue *active_line = nullptr;

	std::unique_ptr<PersistLocation> persist;

public:
	void RetireSubtitleRowBorrows() noexcept;

	void Commit(bool next);

	DialogStyling(agi::Context *context);
	~DialogStyling();
};
