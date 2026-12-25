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

/// @file dialog_styling_assistant.cpp
/// @brief Styling Assistant dialogue box and logic
/// @ingroup tools_ui
///

#include "theme/wx_theme_helpers.h"
#include "dialog_styling_assistant.h"

#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "include/aegisub/hotkey.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "dialogs.h"
#include "command/command.h"
#include "compat.h"
#include "help_button.h"
#include "libresrc/libresrc.h"
#include "persist_location.h"
#include "project.h"
#include "selection_controller.h"
#include "subtitle_command_session.h"
#include "video_controller.h"

#include <libaegisub/make_unique.h>

#include <algorithm>

#include <wx/checkbox.h>
#include <wx/colour.h>
#include <wx/event.h>
#include <wx/listbox.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

static void add_hotkey(wxSizer *sizer, wxWindow *parent, const char *command, wxString const& text) {
	sizer->Add(new wxStaticText(parent, -1, text));
	sizer->Add(new wxStaticText(parent, -1, to_wx(hotkey::get_hotkey_str_first("Styling Assistant", command))));
}

DialogStyling::DialogStyling(agi::Context *context)
: wxDialog(context->GetUI().parent, -1, _("Styling Assistant"), wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMINIMIZE_BOX)
, c(context)
, active_line_connection(context->GetCore().selectionController->AddActiveLineListener(&DialogStyling::OnActiveLineChanged, this))
, styles_connection(context->GetCore().ass->AddCommitListener(&DialogStyling::RefreshStyles, this))
, command_session(agi::make_unique<aegisub::SubtitleCommandSession>(context->GetCore().ass.get()))
{
	SetIcon(GETICON(styling_toolbutton));

	wxSizer *main_sizer = new wxBoxSizer(wxVERTICAL);
	wxSizer *bottom_sizer = new wxBoxSizer(wxHORIZONTAL);

	{
		wxSizer *cur_line_box = new wxStaticBoxSizer(wxHORIZONTAL, this, _("Current line"));
		current_line_text = new wxTextCtrl(this, -1, _("Current line"), wxDefaultPosition, FromDIP(wxSize(300, 60)), wxTE_MULTILINE | wxTE_READONLY);
		cur_line_box->Add(current_line_text, 1, wxEXPAND, 0);
		main_sizer->Add(cur_line_box, 0, wxEXPAND | wxALL, 5);
	}

	{
		wxSizer *styles_box = new wxStaticBoxSizer(wxVERTICAL, this, _("Styles available"));
		// The native list draws an unfocused dark selection white on white on Windows 11 26100.
		long list_style = wxLB_SINGLE;
#if defined(__WXMSW__) && wxUSE_OWNER_DRAWN
		list_style |= wxLB_OWNERDRAW;
#endif
		style_list = new wxListBox(this, -1, wxDefaultPosition, FromDIP(wxSize(150, 180)), wxArrayString{}, list_style);
		styles_box->Add(style_list, 1, wxEXPAND, 0);
		bottom_sizer->Add(styles_box, 1, wxEXPAND | wxRIGHT, 5);
	}

	wxSizer *right_sizer = new wxBoxSizer(wxVERTICAL);
	{
		wxSizer *style_text_box = new wxStaticBoxSizer(wxHORIZONTAL, this, _("Set style"));
		theme_connection = aegisub::theme::Themes().Subscribe(aegisub::theme::Domain::Ui, [this] { ApplyStyleColour(!typed_prefix.empty() && FindCompletion(typed_prefix) == wxNOT_FOUND); });
		style_name = new wxTextCtrl(this, -1, wxEmptyString, wxDefaultPosition, wxSize(180, -1), wxTE_PROCESS_ENTER);
		style_text_box->Add(style_name, 1, wxEXPAND);
		right_sizer->Add(style_text_box, 0, wxEXPAND | wxBOTTOM, 5);
		style_issue = new wxButton(this, -1, _("Inspect style..."));
		style_issue->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { ShowStyleManagerDialog(c); });
		style_issue->Hide();
		right_sizer->Add(style_issue, 0, wxEXPAND | wxBOTTOM, 5);
	}

	{
		wxSizer *hotkey_box = new wxStaticBoxSizer(wxVERTICAL, this, _("Keys"));

		wxSizer *hotkey_grid = new wxGridSizer(2, 0, 5);
		add_hotkey(hotkey_grid, this, "tool/styling_assistant/commit", _("Accept changes"));
		add_hotkey(hotkey_grid, this, "tool/styling_assistant/preview", _("Preview changes"));
		add_hotkey(hotkey_grid, this, "grid/line/prev", _("Previous line"));
		add_hotkey(hotkey_grid, this, "grid/line/next", _("Next line"));
		add_hotkey(hotkey_grid, this, "video/play/line", _("Play video"));
		add_hotkey(hotkey_grid, this, "audio/play/selection", _("Play audio"));
		hotkey_grid->Add(new wxStaticText(this, -1, _("Click on list")));
		hotkey_grid->Add(new wxStaticText(this, -1, _("Select style")));

		hotkey_box->Add(hotkey_grid, 0, wxEXPAND | wxBOTTOM, 5);

		auto_seek = new wxCheckBox(this, -1, _("&Seek video to line start time"));
		auto_seek->SetValue(true);
		hotkey_box->Add(auto_seek, 0, 0, 0);
		hotkey_box->AddStretchSpacer(1);

		right_sizer->Add(hotkey_box, 0, wxEXPAND | wxBOTTOM, 5);
	}

	{
		wxSizer *actions_box = new wxStaticBoxSizer(wxHORIZONTAL, this, _("Actions"));
		auto core = c->GetCore();
		actions_box->AddStretchSpacer(1);

		play_audio = new wxButton(this, -1, _("Play &Audio"));
		play_audio->Enable(!!core.project->AudioProvider());
		actions_box->Add(play_audio, 0, wxLEFT | wxRIGHT | wxBOTTOM, 5);

		play_video = new wxButton(this, -1, _("Play &Video"));
		play_video->Enable(!!core.project->VideoProvider());
		actions_box->Add(play_video, 0, wxBOTTOM | wxRIGHT, 5);

		actions_box->AddStretchSpacer(1);
		right_sizer->Add(actions_box, 0, wxEXPAND, 5);
	}
	bottom_sizer->Add(right_sizer);
	main_sizer->Add(bottom_sizer, 1, wxEXPAND | wxLEFT | wxBOTTOM | wxRIGHT, 5);

	{
		auto button_sizer = new wxStdDialogButtonSizer;
		button_sizer->AddButton(new wxButton(this, wxID_CANCEL));
		button_sizer->AddButton(new HelpButton(this, "Styling Assistant"));
		button_sizer->Realize();

		main_sizer->Add(button_sizer, 0, wxEXPAND | wxBOTTOM | wxLEFT | wxRIGHT, 5);
	}

	SetSizerAndFit(main_sizer);

	persist = agi::make_unique<PersistLocation>(this, "Tool/Styling Assistant");

	Bind(wxEVT_ACTIVATE, &DialogStyling::OnActivate, this);
	Bind(wxEVT_CHAR_HOOK, &DialogStyling::OnCharHook, this);
	style_name->Bind(wxEVT_CHAR_HOOK, &DialogStyling::OnCharHook, this);
	style_name->Bind(wxEVT_KEY_DOWN, &DialogStyling::OnKeyDown, this);
	play_video->Bind(wxEVT_BUTTON, &DialogStyling::OnPlayVideoButton, this);
	play_audio->Bind(wxEVT_BUTTON, &DialogStyling::OnPlayAudioButton, this);
	style_list->Bind(wxEVT_LISTBOX, &DialogStyling::OnListClicked, this);
	style_list->Bind(wxEVT_LISTBOX_DCLICK, &DialogStyling::OnListClicked, this);
	style_name->Bind(wxEVT_TEXT, &DialogStyling::OnStyleBoxModified, this);
	style_name->Bind(wxEVT_TEXT_PASTE, [this](wxClipboardTextEvent& evt) {
		long from, to;
		style_name->GetSelection(&from, &to);
		typed_prefix.Truncate(from);
		evt.Skip();
	});

	RefreshStyles(AssFile::COMMIT_NEW);
	OnActiveLineChanged(c->GetCore().selectionController->GetActiveLine());
}

DialogStyling::~DialogStyling () {
}

void DialogStyling::RetireSubtitleRowBorrows() noexcept {
	row_borrows_ready = false;
	active_line = nullptr;
}

void DialogStyling::RefreshStyles(int type) {
	if (type == AssFile::COMMIT_NEW || (type & AssFile::COMMIT_STYLES)) {
		definitions = aegisub::ass_style_resolution::BuildStyleDefinitions(*c->GetCore().ass);
		style_list->Set(to_wx(definitions.Choices()));
		style_list->SetSelection(style_list->FindString(style_name->GetValue(), true));
	}
	if (row_borrows_ready && active_line && (type & (AssFile::COMMIT_STYLES | AssFile::COMMIT_DIAG_META)))
		UpdateStyleFeedback();
}

void DialogStyling::OnActiveLineChanged(AssDialogue *new_line) {
	row_borrows_ready = false;
	active_line = nullptr;
	if (!new_line) return;
	active_line = new_line;

	current_line_text->SetValue(to_wx(active_line->Text));
	auto const& raw = active_line->Style.get();
	auto choice = definitions.Choice(raw);
	SetStyleName(to_wx(choice.empty() ? raw : choice));
	UpdateStyleFeedback();
	style_name->SelectAll();
	style_name->SetFocus();

	if (auto_seek->IsChecked() && IsActive())
		c->GetCore().videoController->JumpToTime(active_line->Start);
	row_borrows_ready = true;
}

void DialogStyling::UpdateStyleFeedback() {
	auto const& raw = active_line->Style.get();
	auto description = to_wx(raw + " — " + DescribeTargets(definitions.Event(raw)));
	style_name->SetToolTip(description);
	style_issue->SetToolTip(description);
	if (style_issue->Show(!definitions.Editable(raw))) Layout();
}

void DialogStyling::Commit(bool next) {
	if (!row_borrows_ready || !active_line) return;
	auto choice = from_wx(style_name->GetValue());
	if (!definitions.Matches(choice, choice)) return;

	if (!definitions.Matches(active_line->Style.get(), choice)) {
		command_session->Run(from_wx(_("styling assistant")), AssFile::COMMIT_DIAG_META, -1, active_line, [&] {
			active_line->Style = choice;
		});
	}

	if (next) cmd::call("grid/line/next", c);
}

void DialogStyling::OnActivate(wxActivateEvent &) {
	if (!row_borrows_ready || !active_line) return;
	if (!IsActive()) return;

	auto core = c->GetCore();
	play_video->Enable(!!core.project->VideoProvider());
	play_audio->Enable(!!core.project->AudioProvider());

	style_list->SetSelection(style_list->FindString(style_name->GetValue(), true));

	if (auto_seek->IsChecked())
		core.videoController->JumpToTime(active_line->Start);

	style_name->SetFocus();
}

void DialogStyling::ApplyStyleColour(bool error) {
	auto const& ui = aegisub::theme::Themes().Current().ui;
	style_name->SetBackgroundColour(error ? to_wx(ui.error_bg) : wxNullColour);
	style_name->SetForegroundColour(error ? to_wx(ui.error_fg) : wxNullColour);
	style_name->Refresh();
}

void DialogStyling::SetStyleName(wxString const& name) {
	typed_prefix.clear();
	style_name->ChangeValue(name);
	ApplyStyleColour(false);
	style_list->SetSelection(style_list->FindString(name, true));
}

int DialogStyling::FindCompletion(wxString const& prefix) const {
	if (prefix.empty()) return wxNOT_FOUND;
	auto exact = style_list->FindString(prefix, true);
	if (exact != wxNOT_FOUND) return exact;

	auto lower = prefix.Lower();
	for (unsigned i = 0; i < style_list->GetCount(); ++i) {
		if (style_list->GetString(i).Lower().StartsWith(lower))
			return i;
	}
	return wxNOT_FOUND;
}

void DialogStyling::OnStyleBoxModified(wxCommandEvent &) {
	if (!row_borrows_ready || !active_line) return;
	long from, to;
	style_name->GetSelection(&from, &to);
	auto prefix = style_name->GetRange(0, from);

	// A suggestion can change the case of letters already typed (f -> Foo).
	// Recover those letters when the next edit replaces the selected suffix.
	if (prefix.size() == typed_prefix.size() + 1 || typed_prefix.size() == prefix.size() + 1) {
		auto kept = std::min(prefix.size(), typed_prefix.size());
		if (prefix.Left(kept) == style_list->GetStringSelection().Left(kept))
			prefix = typed_prefix.Left(kept) + prefix.Mid(kept);
	}
	typed_prefix = prefix;

	auto match = FindCompletion(prefix);
	style_list->SetSelection(match);
	if (match != wxNOT_FOUND) {
		style_name->ChangeValue(style_list->GetString(match));
		style_name->SetSelection(from, style_name->GetLastPosition());
	}
	ApplyStyleColour(!prefix.empty() && match == wxNOT_FOUND);
}

void DialogStyling::OnListClicked(wxCommandEvent &evt) {
	if (!row_borrows_ready || !active_line) return;
	SetStyleName(style_list->GetString(evt.GetInt()));
	Commit(evt.GetEventType() == wxEVT_LISTBOX_DCLICK);
	style_name->SetFocus();
}

void DialogStyling::OnPlayVideoButton(wxCommandEvent &) {
	if (!row_borrows_ready || !active_line) return;
	c->GetCore().videoController->PlayLine();
	style_name->SetFocus();
}

void DialogStyling::OnPlayAudioButton(wxCommandEvent &) {
	if (!row_borrows_ready || !active_line) return;
	cmd::call("audio/play/selection", c);
	style_name->SetFocus();
}

void DialogStyling::OnCharHook(wxKeyEvent &evt) {
	if (!row_borrows_ready || !active_line) return;
	hotkey::check("Styling Assistant", c, evt);
}

void DialogStyling::OnKeyDown(wxKeyEvent &evt) {
	if (!row_borrows_ready || !active_line) return;
	long from, to;
	style_name->GetSelection(&from, &to);
	if (from == 0)
		typed_prefix.clear();
	// Delete the last typed character along with the suggested suffix.
	if (evt.GetKeyCode() == WXK_BACK && !evt.GetModifiers() && from > 0 && to == style_name->GetLastPosition())
		style_name->SetSelection(from - 1, to);
	evt.Skip();
}
