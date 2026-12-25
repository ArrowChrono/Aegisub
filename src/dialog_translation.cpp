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

/// @file dialog_translation.cpp
/// @brief Translation Assistant dialogue box and logic
/// @ingroup tools_ui
///

#include "dialog_translation.h"

#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "include/aegisub/hotkey.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "command/command.h"
#include "compat.h"
#include "format.h"
#include "help_button.h"
#include "libresrc/libresrc.h"
#include "options.h"
#include "persist_location.h"
#include "project.h"
#include "theme/wx_theme_helpers.h"
#include "subs_edit_ctrl.h"
#include "subtitle_command_session.h"
#ifdef WITH_WXSTC
#include "subs_edit_ctrl_stc.h"
#endif
#include "selection_controller.h"
#include "video_controller.h"

#include <libaegisub/make_unique.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/string_utils.h>

#include <algorithm>
#include <iterator>
#include <wx/checkbox.h>
#include <wx/sizer.h>
#include <wx/settings.h>
#include <wx/stattext.h>
#include <wx/stc/stc.h>

static void add_hotkey(wxSizer *sizer, wxWindow *parent, const char *command, wxString const& text) {
	sizer->Add(new wxStaticText(parent, -1, text));
	sizer->Add(new wxStaticText(parent, -1, to_wx(hotkey::get_hotkey_str_first("Translation Assistant", command))));
}

// Skip over override blocks, comments, and whitespace between blocks
static bool bad_block(AssDialogueBlock const& block) {
	if (block.GetType() != AssBlockType::PLAIN) return true;
	auto const& text = block.GetRawText();
	return OPT_GET("Tool/Translation Assistant/Skip Whitespace")->GetBool() &&
		   std::ranges::all_of(text, agi::util::strings::is_space);
}

DialogTranslation::DialogTranslation(agi::Context *c)
: wxDialog(c->GetUI().parent, -1, _("Translation Assistant"), wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMINIMIZE_BOX)
, c(c)
, file_change_connection(c->GetCore().ass->AddCommitListener(&DialogTranslation::OnExternalCommit, this))
, active_line_connection(c->GetCore().selectionController->AddActiveLineListener(&DialogTranslation::OnActiveLineChanged, this))
, command_session(agi::make_unique<aegisub::SubtitleCommandSession>(c->GetCore().ass.get()))
, active_line(c->GetCore().selectionController->GetActiveLine())
#ifdef WITH_WXSTC
, use_stc(OPT_GET("Subtitle/Use STC")->GetBool())
#endif
{
	SetIcon(GETICON(translation_toolbutton));

	wxSizer *main_sizer = new wxBoxSizer(wxVERTICAL);

	wxSizer *translation_sizer = new wxBoxSizer(wxVERTICAL);
	{
		wxSizer *original_box = new wxStaticBoxSizer(wxVERTICAL, this, _("Original"));

		line_number_display = new wxStaticText(this, -1, wxEmptyString);
		original_box->Add(line_number_display, 0, wxBOTTOM, 5);

		original_text = new wxStyledTextCtrl(this, -1, wxDefaultPosition, FromDIP(wxSize(320, 80)));
		auto apply_theme = [this] {
			auto const& theme = aegisub::theme::Themes().Current();
			aegisub::theme::ApplyStcBaseTheme(original_text, theme.editor);
			original_text->StyleClearAll();
			original_text->StyleSetForeground(1, to_wx(theme.editor.info));
		};
		apply_theme();
		theme_connection = aegisub::theme::Themes().Subscribe(aegisub::theme::Domain::Editor, apply_theme);
		original_text->SetWrapMode(wxSTC_WRAP_WORD);
		original_text->SetMarginWidth(1, 0);
		original_text->SetReadOnly(true);
		original_box->Add(original_text, 1, wxEXPAND, 0);

		translation_sizer->Add(original_box, 1, wxEXPAND, 0);
	}

	{
#ifdef WITH_WXSTC
		if (use_stc) {
			translated_text_stc = new SubsStyledTextEditCtrl(this, FromDIP(wxSize(320, 80)), 0, nullptr);
			translated_text_stc->SetWrapMode(wxSTC_WRAP_WORD);
			translated_text_stc->SetMarginWidth(1, 0);
			editor = translated_text_stc;
		}
		else {
#endif
			translated_text_tc = new SubsTextEditCtrl(this, FromDIP(wxSize(320, 80)), 0, nullptr);
			editor = translated_text_tc;
#ifdef WITH_WXSTC
		}
#endif

		editor->Bind(wxEVT_CHAR_HOOK, &DialogTranslation::OnKeyDown, this);
		auto *translated_box = new wxStaticBoxSizer(wxVERTICAL, this, _("Translation"));
		translated_box->Add(editor, 1, wxEXPAND, 0);
		translation_sizer->Add(translated_box, 1, wxTOP|wxEXPAND, 5);
	}
	main_sizer->Add(translation_sizer, 1, wxALL | wxEXPAND, 5);

	wxSizer *right_box = new wxBoxSizer(wxHORIZONTAL);
	{
		wxSizer *hotkey_box = new wxStaticBoxSizer(wxVERTICAL, this, _("Keys"));

		wxSizer *hotkey_grid = new wxGridSizer(2, 0, 5);
		add_hotkey(hotkey_grid, this, "tool/translation_assistant/commit", _("Accept changes"));
		add_hotkey(hotkey_grid, this, "tool/translation_assistant/preview", _("Preview changes"));
		add_hotkey(hotkey_grid, this, "tool/translation_assistant/prev", _("Previous line"));
		add_hotkey(hotkey_grid, this, "tool/translation_assistant/next", _("Next line"));
		add_hotkey(hotkey_grid, this, "tool/translation_assistant/insert_original", _("Insert original"));
		add_hotkey(hotkey_grid, this, "video/play/line", _("Play video"));
		add_hotkey(hotkey_grid, this, "audio/play/selection", _("Play audio"));
		add_hotkey(hotkey_grid, this, "edit/line/delete", _("Delete line"));
		hotkey_box->Add(hotkey_grid, 0, wxEXPAND, 0);

		seek_video = new wxCheckBox(this, -1, _("Enable &preview"));
		seek_video->SetValue(true);
		hotkey_box->Add(seek_video, 0, wxTOP, 5);

		right_box->Add(hotkey_box, 1, wxRIGHT | wxEXPAND, 5);
	}

	{
		wxStaticBoxSizer *actions_box = new wxStaticBoxSizer(wxVERTICAL, this, _("Actions"));
		auto core = c->GetCore();

		wxButton *play_audio = new wxButton(this, -1, _("Play &Audio"));
		play_audio->Enable(!!core.project->AudioProvider());
		play_audio->Bind(wxEVT_BUTTON, &DialogTranslation::OnPlayAudioButton, this);
		actions_box->Add(play_audio, 0, wxALL, 5);

		wxButton *play_video = new wxButton(this, -1, _("Play &Video"));
		play_video->Enable(!!core.project->VideoProvider());
		play_video->Bind(wxEVT_BUTTON, &DialogTranslation::OnPlayVideoButton, this);
		actions_box->Add(play_video, 0, wxLEFT | wxRIGHT | wxBOTTOM, 5);

		right_box->Add(actions_box, 0);
	}
	main_sizer->Add(right_box, 0, wxLEFT | wxRIGHT | wxBOTTOM | wxEXPAND, 5);

	{
		auto standard_buttons = new wxStdDialogButtonSizer();
		standard_buttons->AddButton(new wxButton(this, wxID_CANCEL));
		standard_buttons->AddButton(new HelpButton(this, "Translation Assistant"));
		standard_buttons->Realize();
		main_sizer->Add(standard_buttons, 0, wxALIGN_RIGHT | wxLEFT | wxBOTTOM | wxRIGHT, 5);
	}

	SetSizerAndFit(main_sizer);

	persist = agi::make_unique<PersistLocation>(this, "Tool/Translation Assistant");

	Bind(wxEVT_KEY_DOWN, &DialogTranslation::OnKeyDown, this);

	if (!StartLine(active_line))
		throw NothingToTranslate();
}

DialogTranslation::~DialogTranslation() = default;

bool DialogTranslation::StartLine(AssDialogue *line) {
	if (!line) return false;
	active_line = line;
	blocks = line->ParseTags();
	cur_block = 0;
	if (bad_block(*blocks.front()))
		return NextBlock();
	UpdateDisplay(true);
	return true;
}

void DialogTranslation::OnActiveLineChanged(AssDialogue *new_line) {
	if (!StartLine(new_line)) {
		c->ShowInfo(from_wx(_("No more lines to translate.")));
		EndModal(1);
	}
}

void DialogTranslation::OnExternalCommit(int commit_type, AssDialogue const* changed) {
	if (command_session->IsLocalCommitInProgress() && !command_session->ShouldObserveLocalCommit())
		return;

	// History replacement and deletion publish before selection is restored.
	if (commit_type == AssFile::COMMIT_NEW || !active_line->is_linked())
		return;
	if ((commit_type & AssFile::COMMIT_DIAG_TEXT) && (!changed || changed == active_line))
		OnActiveLineChanged(active_line);
	else if (commit_type & (AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_ORDER))
		UpdateLineNumber();
}

bool DialogTranslation::NextBlock() {
	return MoveBlock(1);
}

bool DialogTranslation::PrevBlock() {
	return MoveBlock(-1);
}

bool DialogTranslation::MoveBlock(int step) {
	auto core = c->GetCore();
	auto line = core.ass->iterator_to(*active_line);
	auto const& events = core.ass->Events;
	decltype(blocks) candidate;
	auto index = static_cast<std::ptrdiff_t>(cur_block) + step;
	for (;;) {
		auto const& parsed = &*line == active_line ? blocks : candidate;
		for (; index >= 0 && index < std::ssize(parsed); index += step) {
			if (bad_block(*parsed[index])) continue;

			cur_block = index;
			if (&*line != active_line) {
				active_line = &*line;
				blocks = std::move(candidate);
				active_line_connection.Block();
				auto unblock = agi::make_scope_exit([this] { active_line_connection.Unblock(); });
				core.selectionController->SetSelectionAndActive({active_line}, active_line);
			}
			UpdateDisplay(true);
			return true;
		}

		if (step > 0) {
			if (++line == events.end()) return false;
		}
		else {
			if (line == events.begin()) return false;
			--line;
		}
		candidate = line->ParseTags();
		index = step > 0 ? 0 : std::ssize(candidate) - 1;
	}
}

void DialogTranslation::UpdateLineNumber() {
	line_number_display->SetLabel(fmt_tl("Current line: %d/%d", active_line->Row + 1, c->GetCore().ass->Events.size()));
}

size_t DialogTranslation::BlockOffset() const {
	size_t offset = 0;
	for (size_t i = 0; i < cur_block; ++i)
		offset += blocks[i]->GetRawLength();
	return offset;
}

void DialogTranslation::UpdateDisplay(bool reset_translation) {
	UpdateLineNumber();
	original_text->SetReadOnly(false);
	original_text->SetTextRaw(active_line->Text.get().c_str());
	original_text->StartStyling(BlockOffset());
	original_text->SetStyling(blocks[cur_block]->GetRawLength(), 1);
	original_text->SetReadOnly(true);

	if (seek_video->IsChecked())
		c->GetCore().videoController->JumpToTime(active_line->Start);

	if (reset_translation) {
#ifdef WITH_WXSTC
		if (use_stc)
			translated_text_stc->ClearAll();
		else
#endif
			translated_text_tc->Clear();
	}
	editor->SetFocus();
}

void DialogTranslation::Commit(bool next) {
	if (blocks[cur_block]->GetType() != AssBlockType::PLAIN) return;

	std::string new_value;
#ifdef WITH_WXSTC
	if (use_stc) {
		new_value = translated_text_stc->GetTextRaw().data();
	}
	else {
#endif
		new_value = translated_text_tc->GetValue().utf8_str();
#ifdef WITH_WXSTC
	}
#endif
	agi::util::strings::replace_all_inplace(new_value, "\r\n", "\\N");
	agi::util::strings::replace_all_inplace(new_value, "\r", "\\N");
	agi::util::strings::replace_all_inplace(new_value, "\n", "\\N");
	auto& block = blocks[cur_block];
	if (new_value != block->GetRawText()) {
		auto text = active_line->Text.get();
		text.replace(BlockOffset(), block->GetRawLength(), new_value);
		// Keep the edit slot even after an empty preview, and preserve surrounding ASS bytes.
		auto replacement = agi::make_unique<AssDialogueBlockPlain>(new_value);
		command_session->Run(from_wx(_("translation assistant")), AssFile::COMMIT_DIAG_TEXT, -1, active_line, [&] {
			active_line->Text = std::move(text);
			block = std::move(replacement);
		});
	}

	if (next) {
		if (!NextBlock()) {
			c->ShowInfo(from_wx(_("No more lines to translate.")));
			EndModal(1);
		}
	}
	else {
		UpdateDisplay(false);
	}
}

void DialogTranslation::InsertOriginal() {
	auto const& text = blocks[cur_block]->GetRawText();
#ifdef WITH_WXSTC
	if (use_stc) {
		translated_text_stc->AddTextRaw(text.data(), text.size());
	}
	else {
#endif
		long ins = translated_text_tc->GetInsertionPoint();
		wxString data_first_half = translated_text_tc->GetRange(0, ins) + to_wx(text);
		wxString data_full = data_first_half + translated_text_tc->GetRange(ins, translated_text_tc->GetLastPosition());
		translated_text_tc->Freeze();
		translated_text_tc->SetValue(data_first_half);
		ins = translated_text_tc->GetLastPosition();
		translated_text_tc->SetValue(data_full);
		translated_text_tc->SetSelection(ins, ins);
		translated_text_tc->Thaw();
#ifdef WITH_WXSTC
	}
#endif
}

void DialogTranslation::OnKeyDown(wxKeyEvent &evt) {
	hotkey::check("Translation Assistant", c, evt);
}

void DialogTranslation::OnPlayVideoButton(wxCommandEvent &) {
	c->GetCore().videoController->PlayLine();
	editor->SetFocus();
}

void DialogTranslation::OnPlayAudioButton(wxCommandEvent &) {
	cmd::call("audio/play/selection", c);
	editor->SetFocus();
}
