#include "draft_dialog.h"

#include "../frame_main.h"
#include "../include/aegisub/context.h"
#include "../include/aegisub/context_ui.h"
#include "../video_controller.h"
#include <algorithm>
#include <utility>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/sizer.h>
#include <wx/spinctrl.h>
#include <wx/textctrl.h>

void PositionDraftDialog(wxDialog& dialog, agi::Context *context) {
	if (auto *frame = context->GetUI().frame)
		dialog.Move(wxRect(dialog.GetSize()).CentreIn(frame->GetScreenRect()).GetPosition());
	else
		dialog.CentreOnParent();
}

DraftDialog::DraftDialog(agi::Context *c, wxString const& title)
	: wxDialog(c->GetUI().parent, wxID_ANY, title), context(c) {}

void DraftDialog::AddActions(wxSizer& body, wxBoxSizer *buttons) {
	auto *row = new wxBoxSizer(wxHORIZONTAL);
	live = new wxCheckBox(this, wxID_ANY, _("Live preview"));
	live->SetValue(true);
	row->Add(live, 1, wxALIGN_CENTER_VERTICAL);
	auto *preview = new wxButton(this, wxID_ANY, _("Preview"));
	row->Add(preview, 0, wxLEFT, FromDIP(5));
	original = new wxButton(this, wxID_ANY, _("Hold original"));
	row->Add(original, 0, wxLEFT, FromDIP(5));
	body.Add(row, 0, wxALL | wxEXPAND, FromDIP(5));
	auto *actions = buttons ? buttons : new wxBoxSizer(wxHORIZONTAL);
	actions->AddStretchSpacer();
	apply = new wxButton(this, wxID_APPLY);
	actions->Add(apply);
	actions->Add(new wxButton(this, wxID_CANCEL, buttons ? _("Close") : wxString{}), 0, wxLEFT, FromDIP(5));
	body.Add(actions, 0, wxALL | wxEXPAND, FromDIP(5));
	apply->Disable();
	original->Disable();
	original->Bind(wxEVT_LEFT_DOWN, &DraftDialog::OnHold, this);
	original->Bind(wxEVT_LEFT_UP, &DraftDialog::OnRelease, this);
	original->Bind(wxEVT_MOUSE_CAPTURE_LOST, &DraftDialog::OnLost, this);
	Bind(wxEVT_ACTIVATE, &DraftDialog::OnActivate, this);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
		if (!closing && !held) RequestPreview(true); }, preview->GetId());
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
		if (closing || held || candidate != Candidate::Changed || !HasPreview()) return;
		DiscardCandidate(true);
		Publish(); }, wxID_APPLY);
	Bind(wxEVT_CHAR_HOOK, &DraftDialog::OnKey, this);
	Bind(wxEVT_CHILD_FOCUS, &DraftDialog::OnFocus, this);
	Bind(wxEVT_CHECKBOX, &DraftDialog::OnEdit, this);
	Bind(wxEVT_CHOICE, &DraftDialog::OnEdit, this);
	Bind(wxEVT_TEXT, &DraftDialog::OnEdit, this);
	Bind(wxEVT_SPINCTRLDOUBLE, &DraftDialog::OnEdit, this);
	TrackParameters({live});
	SyncParameters();
}

void DraftDialog::TrackParameters(std::initializer_list<wxWindow *> fields) {
	for (auto *field : fields) {
		parameters.push_back({.index = controls.size(), .text = {}});
		controls.push_back(field);
	}
}

bool DraftDialog::HasPreview() const {
	return lease.owner && context->GetCore().videoController->SubtitlePreviewLease(this) == lease;
}

void DraftDialog::CandidateShown(bool changed) {
	lease = context->GetCore().videoController->SubtitlePreviewLease(this);
	candidate = changed ? Candidate::Changed : Candidate::Unchanged;
	original->Enable(HasPreview());
	apply->Enable(changed && HasPreview());
}

void DraftDialog::ReleasePreview() {
	if (lease.owner) context->GetCore().videoController->ReleaseSubtitlePreview(std::exchange(lease, {}));
}

void DraftDialog::DiscardCandidate(bool keep_picture) {
	candidate = Candidate::None;
	EndComparison(false);
	apply->Disable();
	original->Disable();
	if (!keep_picture) ReleasePreview();
}

void DraftDialog::OnHold(wxMouseEvent&) {
	if (closing || held || candidate == Candidate::None || !HasPreview()) return;
	held = true;
	original->CaptureMouse();
	apply->Disable();
	ReleasePreview();
}

void DraftDialog::EndComparison(bool restore) {
	if (!std::exchange(held, false)) return;
	if (original->HasCapture()) original->ReleaseMouse();
	if (restore && !closing && candidate != Candidate::None) RestorePreview();
}
void DraftDialog::OnRelease(wxMouseEvent&) { EndComparison(true); }
void DraftDialog::OnLost(wxMouseCaptureLostEvent&) { EndComparison(true); }
void DraftDialog::OnActivate(wxActivateEvent& event) {
	if (!event.GetActive()) EndComparison(true);
	event.Skip();
}

void DraftDialog::Shutdown() {
	if (std::exchange(closing, true)) return;
	connections.clear();
	if (!original) return;
	Unbind(wxEVT_ACTIVATE, &DraftDialog::OnActivate, this);
	original->Unbind(wxEVT_LEFT_DOWN, &DraftDialog::OnHold, this);
	original->Unbind(wxEVT_LEFT_UP, &DraftDialog::OnRelease, this);
	original->Unbind(wxEVT_MOUSE_CAPTURE_LOST, &DraftDialog::OnLost, this);
	DiscardCandidate();
}

bool DraftDialog::Destroy() {
	// DialogManager unregisters immediately, but wx deletes the dialog at idle.
	StopRequests();
	Shutdown();
	return wxDialog::Destroy();
}

DraftDialog::~DraftDialog() {
	Shutdown();
#if defined(__WXMSW__) && wxUSE_ACCESSIBILITY
	// MSAA may query a checkbox while native focus moves during child destruction.
	// Release the typed adapter while its derived control is still alive.
	for (auto *child : GetChildren())
		if (auto *box = wxDynamicCast(child, wxCheckBox)) box->SetAccessible(nullptr);
#endif
}

void DraftDialog::Parameter::Read(wxWindow *field) {
	if (auto *box = dynamic_cast<wxCheckBox *>(field))
		option = box->IsChecked();
	else if (auto *choice = dynamic_cast<wxChoice *>(field))
		option = choice->GetSelection();
	else if (auto *spin = dynamic_cast<wxSpinCtrlDouble *>(field))
		text = spin->GetTextValue();
	else {
		auto& input = dynamic_cast<wxTextCtrl&>(*field);
		text = input.GetValue();
		modified = input.IsModified();
	}
}

void DraftDialog::Parameter::Write(wxWindow *field) const {
	if (auto *box = dynamic_cast<wxCheckBox *>(field))
		box->SetValue(option != 0);
	else if (auto *choice = dynamic_cast<wxChoice *>(field))
		choice->SetSelection(option);
	else if (auto *spin = dynamic_cast<wxSpinCtrlDouble *>(field))
		spin->SetValue(text);
	else {
		auto& input = dynamic_cast<wxTextCtrl&>(*field);
		input.ChangeValue(text);
		input.SetModified(modified);
	}
}

void DraftDialog::FinishTyping() {
	if (!typing) return;
	if (typing->text != parameters[typing->index].text) history.Record({*typing});
	typing.reset();
}

void DraftDialog::SyncParameters(std::initializer_list<wxWindow *> replaced) {
	FinishTyping();
	// A new sample supersedes edits to its fields on both sides of the history.
	if (replaced.size()) {
		history.EraseIf([&](Edit const& edit) {
			return std::ranges::any_of(edit, [&](Parameter const& value) {
				return std::ranges::find(replaced, controls[value.index]) != replaced.end();
			});
		});
	}
	for (auto& value : parameters) value.Read(controls[value.index]);
}

void DraftDialog::ResetHistory() {
	typing.reset();
	history.Clear();
	SyncParameters();
}

void DraftDialog::OnEdit(wxCommandEvent& event) {
	event.Skip();
	if (closing || restoring) return;
	Edit changes;
	for (auto& value : parameters) {
		auto before = value;
		value.Read(controls[value.index]);
		if (before.text != value.text || before.option != value.option)
			changes.push_back(std::move(before));
	}
	if (changes.empty()) return;
	auto *changed = changes.size() == 1 ? controls[changes.front().index] : nullptr;
	if (event.GetEventType() == wxEVT_TEXT && changes.size() == 1) {
		if (typing && typing->index != changes.front().index) FinishTyping();
		if (!typing) typing = std::move(changes.front());
	}
	else {
		FinishTyping();
		history.Record(std::move(changes));
	}
	ParametersChanged(changed);
}

void DraftDialog::OnFocus(wxChildFocusEvent& event) {
	if (typing && event.GetWindow() != controls[typing->index]) FinishTyping();
	event.Skip();
}

void DraftDialog::OnKey(wxKeyEvent& event) {
	for (auto *focus = FindFocus(); focus && focus != this; focus = focus->GetParent()) {
		auto *text = dynamic_cast<wxTextEntryBase *>(focus);
		if ((text && text->IsEditable()) || dynamic_cast<wxSpinCtrlDouble *>(focus)) return event.Skip();
	}
	if (!HandleHistoryKey(event)) event.Skip();
}

bool DraftDialog::CanStepHistory(bool forward) const {
	if (closing) return false;
	if (typing && typing->text != parameters[typing->index].text) return !forward;
	return history.CanStep(forward);
}

void DraftDialog::StepHistory(bool forward) {
	if (!CanStepHistory(forward)) return;
	FinishTyping();
	restoring = true;
	wxWindow *changed = nullptr;
	history.StepWith(forward, [this, &changed](Edit& saved) {
		if (saved.size() == 1) changed = controls[saved.front().index];
		for (auto& value : saved) {
			auto target = value;
			auto *field = controls[value.index];
			value.Read(field);
			target.Write(field);
		}
		return std::move(saved);
	});
	restoring = false;
	SyncParameters();
	ParametersChanged(changed);
}

wxString DraftDialog::HistoryLabel(bool forward) const {
	return forward ? _("Redo parameter change") : _("Undo parameter change");
}
