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

#include <libaegisub/exception.h>
#include <libaegisub/signal.h>

#include <memory>
#include <vector>
#include <wx/dialog.h>

namespace agi { struct Context; }
class AssDialogue;
class AssDialogueBlock;
class PersistLocation;
class SubsStyledTextEditCtrl;
class wxCheckBox;
class wxStaticText;
class wxStyledTextCtrl;
class wxTextCtrl;
namespace aegisub { class SubtitleCommandSession; }

/// Assistant for translating subtitles in one language to another language
class DialogTranslation final : public wxDialog {
	agi::Context *c;

	agi::signal::Connection file_change_connection;
	agi::signal::Connection active_line_connection;
	std::unique_ptr<aegisub::SubtitleCommandSession> command_session;

	/// The active line
	AssDialogue *active_line;
	/// The parsed dialogue blocks for the active line
	std::vector<std::unique_ptr<AssDialogueBlock>> blocks;
	/// Which dialogue block in the active line is currently being translated
	size_t cur_block = 0;

	wxWindow *editor;
	wxStaticText *line_number_display;
	wxStyledTextCtrl *original_text;
	agi::signal::Connection theme_connection;
#ifdef WITH_WXSTC
	const bool use_stc;
	SubsStyledTextEditCtrl *translated_text_stc;
#endif
	wxTextCtrl* translated_text_tc;
	wxCheckBox *seek_video;

	std::unique_ptr<PersistLocation> persist;

	void OnPlayAudioButton(wxCommandEvent &);
	void OnPlayVideoButton(wxCommandEvent &);
	void OnKeyDown(wxKeyEvent &evt);
	void OnExternalCommit(int commit_type, AssDialogue const* changed);

	bool StartLine(AssDialogue *line);
	bool MoveBlock(int step);
	size_t BlockOffset() const;
	void UpdateLineNumber();
	void UpdateDisplay(bool reset_translation);

	void OnActiveLineChanged(AssDialogue *new_line);

public:
	DialogTranslation(agi::Context *context);
	~DialogTranslation();

	bool NextBlock();
	bool PrevBlock();
	void Commit(bool next);
	void InsertOriginal();

	struct NothingToTranslate { };
};
