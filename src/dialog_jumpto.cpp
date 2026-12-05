// Copyright (c) 2005, Rodrigo Braz Monteiro
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
//   * Redistributions of source code must retain the above copyright notice,
//     this list of conditions and the following disclaimer.
//   * Redistributions in binary form must reproduce the above copyright notice,
//     this list of conditions and the following disclaimer in the documentation
//     and/or other materials provided with the distribution.
//   * Neither the name of the Aegisub Group nor the names of its contributors
//     may be used to endorse or promote products derived from this software
//     without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
// ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
// LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
// POSSIBILITY OF SUCH DAMAGE.
//
// Aegisub Project http://www.aegisub.org/

#include "dialogs.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "async_video_provider.h"
#include "base_grid.h"
#include "compat.h"
#include "format.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "libresrc/libresrc.h"
#include "project.h"
#include "selection_controller.h"
#include "timeedit_ctrl.h"
#include "validators.h"
#include "video_controller.h"

#include <libaegisub/util.h>

#include <iterator>
#include <wx/button.h>
#include <wx/dialog.h>
#include <wx/gbsizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

namespace {
struct DialogJumpTo {
	wxDialog d;
	agi::Context *c;
	int jump_frame;
	int line_count;
	JumpToTarget target;
	wxTextCtrl *frame;
	TimeEdit *time;
	wxTextCtrl *line;
	wxStaticText *hint;
	wxButton *submit;

	DialogJumpTo(agi::Context *c, JumpToTarget preferred);
	[[nodiscard]] int LineNumber() const;
	void UpdateHint();
	void SetTarget(JumpToTarget value);
	void OnOK(wxCommandEvent &);
};

DialogJumpTo::DialogJumpTo(agi::Context *c, JumpToTarget preferred)
: d(c->GetUI().parent, -1, _("Jump to"), wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxWANTS_CHARS)
, c(c)
, jump_frame(c->GetCore().videoController->GetFrameN())
, line_count(static_cast<int>(c->GetCore().ass->Events.size()))
{
	auto core = c->GetCore();
	auto *video = core.project->VideoProvider();
	d.SetIcon(GETICON(jumpto_button_16));

	auto frame_label = new wxStaticText(&d, -1, _("Frame: "));
	frame = new wxTextCtrl(&d, -1, wxString(), wxDefaultPosition, wxDefaultSize, wxTE_PROCESS_ENTER, IntValidator(jump_frame));
	auto time_label = new wxStaticText(&d, -1, _("Time: "));
	time = new TimeEdit(&d, -1, c);
	if (video) {
		frame->SetMaxLength(std::to_string(video->GetFrameCount() - 1).size());
		time->SetTime(core.videoController->TimeAtFrame(jump_frame));
	}
	else {
		frame_label->Disable();
		frame->Disable();
		time_label->Disable();
		time->Disable();
	}

	hint = new wxStaticText(&d, -1, fmt_tl("Enter a whole number from 1 to %d.", line_count), wxDefaultPosition, wxDefaultSize, wxST_NO_AUTORESIZE);
	hint->SetMinSize(hint->GetBestSize());
	auto line_label = new wxStaticText(&d, -1, _("Subtitle &line:"));
	line = new wxTextCtrl(&d, -1, wxString(), wxDefaultPosition, wxDefaultSize, wxTE_PROCESS_ENTER);
	if (line_count) {
		auto active = core.selectionController->GetActiveLine();
		line->ChangeValue(fmt_wx("%d", active ? active->Row + 1 : 1));
	}
	else {
		line_label->Disable();
		line->Disable();
	}

	auto fields = new wxGridBagSizer(5, 5);
	fields->Add(frame_label, {0, 0}, wxDefaultSpan, wxALIGN_CENTER_VERTICAL);
	fields->Add(frame, {0, 1}, wxDefaultSpan, wxEXPAND);
	fields->Add(time_label, {1, 0}, wxDefaultSpan, wxALIGN_CENTER_VERTICAL);
	fields->Add(time, {1, 1}, wxDefaultSpan, wxEXPAND);
	fields->Add(hint, {2, 0}, {1, 2}, wxEXPAND | wxTOP, 5);
	fields->Add(line_label, {3, 0}, wxDefaultSpan, wxALIGN_CENTER_VERTICAL);
	fields->Add(line, {3, 1}, wxDefaultSpan, wxEXPAND);
	fields->AddGrowableCol(1);

	auto buttons = d.CreateStdDialogButtonSizer(wxOK | wxCANCEL);
	submit = buttons->GetAffirmativeButton();
	submit->SetLabel(_("Jump to video position"));
	auto button_size = submit->GetBestSize();
	submit->SetLabel(_("Jump to subtitle line"));
	button_size.IncTo(submit->GetBestSize());
	submit->SetMinSize(button_size);
	bool use_line = !video || (line->IsEnabled() && preferred == JumpToTarget::SubtitleLine);
	SetTarget(use_line ? JumpToTarget::SubtitleLine : JumpToTarget::Video);

	auto layout = new wxBoxSizer(wxVERTICAL);
	layout->Add(fields, 0, wxEXPAND | wxALL, 5);
	layout->Add(buttons, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 5);
	d.SetSizerAndFit(layout);
	d.CenterOnParent();

	auto initial = target == JumpToTarget::Video ? frame : line;
	d.Bind(wxEVT_INIT_DIALOG, [this, initial](wxInitDialogEvent &) {
		d.TransferDataToWindow();
		initial->SetFocus();
		initial->SelectAll();
	});
	for (wxTextCtrl *field : {frame, static_cast<wxTextCtrl *>(time), line}) {
		field->Bind(wxEVT_SET_FOCUS, [this, field](wxFocusEvent &event) {
			SetTarget(field == line ? JumpToTarget::SubtitleLine : JumpToTarget::Video);
			if (field == line) line->SelectAll();
			event.Skip();
		});
	}
	line->Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent &event) {
		if (line->HasFocus()) event.Skip();
		else line->SetFocus();
	});
	line->Bind(wxEVT_TEXT, [this](wxCommandEvent &) { UpdateHint(); });
	if (video) {
		auto *controller = core.videoController.get();
		frame->Bind(wxEVT_TEXT, [this, controller](wxCommandEvent &) {
			if (agi::util::try_parse(from_wx(frame->GetValue()), &jump_frame))
				time->SetTime(controller->TimeAtFrame(jump_frame));
		});
		// Let TimeEdit process the edit before reading its updated time.
		d.Bind(wxEVT_TEXT, [this, controller](wxCommandEvent &) {
			jump_frame = controller->FrameAtTime(time->GetTime());
			frame->ChangeValue(fmt_wx("%d", jump_frame));
		}, time->GetId());
	}
	d.Bind(wxEVT_TEXT_ENTER, &DialogJumpTo::OnOK, this);
	d.Bind(wxEVT_BUTTON, &DialogJumpTo::OnOK, this, wxID_OK);
}

int DialogJumpTo::LineNumber() const {
	int number = 0;
	if (agi::util::try_parse(from_wx(line->GetValue()), &number) && number >= 1 && number <= line_count)
		return number;
	return 0;
}

void DialogJumpTo::UpdateHint() {
	bool valid = LineNumber() != 0;
	hint->SetLabel(valid || !line_count ? fmt_tl("Total lines: %d", line_count) : fmt_tl("Enter a whole number from 1 to %d.", line_count));
	submit->Enable(target == JumpToTarget::Video || valid);
}

void DialogJumpTo::SetTarget(JumpToTarget value) {
	target = value;
	submit->SetLabel(target == JumpToTarget::Video ? _("Jump to video position") : _("Jump to subtitle line"));
	UpdateHint();
}

void DialogJumpTo::OnOK(wxCommandEvent &) {
	auto core = c->GetCore();
	if (target == JumpToTarget::SubtitleLine) {
		auto &events = core.ass->Events;
		line_count = static_cast<int>(events.size());
		auto number = LineNumber();
		if (!number) {
			UpdateHint();
			return;
		}
		auto selected = &*std::next(events.begin(), number - 1);
		bool already_active = core.selectionController->GetActiveLine() == selected;
		core.selectionController->SetSelectionAndActive({selected}, selected);
		if (already_active)
			c->GetUI().subsGrid->MakeRowVisible(number - 1);
	}
	else {
		core.videoController->JumpToFrame(jump_frame);
	}
	d.EndModal(wxID_OK);
}
}

std::optional<JumpToTarget> ShowJumpToDialog(agi::Context *c, JumpToTarget preferred) {
	DialogJumpTo dialog(c, preferred);
	if (dialog.d.ShowModal() == wxID_OK)
		return dialog.target;
	return std::nullopt;
}
