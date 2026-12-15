// Copyright (c) 2005, Rodrigo Braz Monteiro, Niels Martin Hansen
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

#include "ass_exporter.h"
#include "ass_export_filter.h"
#include "ass_file.h"
#include "compat.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "help_button.h"
#include "libresrc/libresrc.h"
#include "subtitle_format.h"
#include "ui_services.h"
#include "utils.h"

#include <libaegisub/charset_conv.h>

#include <utility>
#include <filesystem>
#include <wx/button.h>
#include <wx/dialog.h>
#include <wx/checklst.h>
#include <wx/choice.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

namespace {
class DialogExport {
	agi::Context *c;

	/// The export transform engine
	AssExporter exporter;
	// Child validators borrow the models held by the exporter until destruction.
	wxDialog d;

	/// The description of the currently selected export filter
	wxTextCtrl *filter_description;

	/// A list of all registered export filters
	wxCheckListBox *filter_list;

	/// A list of available target charsets
	wxChoice *charset_list;

	wxSizer *opt_sizer;

	void OnProcess(wxCommandEvent &);
	void OnChange(wxCommandEvent &);

	/// Set all the checkboxes
	void SetAll(bool new_value);
	/// Update which options sizers are shown
	void RefreshOptions();

public:
	DialogExport(agi::Context *c);
	void Move(int direction);
	void ShowModal() { d.ShowModal(); }
};

void DialogExport::Move(int direction) {
	int const from = filter_list->GetSelection();
	int const to = from + direction;
	if (from == wxNOT_FOUND || to < 0 || std::cmp_greater_equal(to, exporter.entries.size())) return;

	std::swap(exporter.entries[from], exporter.entries[to]);
	filter_list->Freeze();
	for (int index : {from, to}) {
		auto const& entry = exporter.entries[index];
		filter_list->SetString(index, to_wx(entry.filter->GetName()));
		filter_list->Check(index, entry.checked);
	}
	filter_list->SetSelection(to);
	filter_list->Thaw();
}

DialogExport::DialogExport(agi::Context *c)
: c(c)
, exporter(c)
, d(c->GetUI().parent, -1, _("Export"), wxDefaultPosition, wxSize(200, 100), wxCAPTION | wxCLOSE_BOX)
{
	auto core = c->GetCore();
	d.SetSize(d.FromDIP(wxSize(200, 100)));
	d.SetIcon(GETICON(export_menu_16));
	d.SetExtraStyle(wxWS_EX_VALIDATE_RECURSIVELY);

	filter_list = new wxCheckListBox(&d, -1, wxDefaultPosition, d.FromDIP(wxSize(200, 100)));
	for (auto const& entry : exporter.entries) {
		int index = filter_list->Append(to_wx(entry.filter->GetName()));
		filter_list->Check(index, entry.checked);
	}
	filter_list->Bind(wxEVT_CHECKLISTBOX, [this](wxCommandEvent& event) {
		int index = event.GetInt();
		exporter.entries[index].checked = filter_list->IsChecked(index);
		RefreshOptions();
	});
	filter_list->Bind(wxEVT_LISTBOX, &DialogExport::OnChange, this);

	wxButton *btn_up = new wxButton(&d, -1, _("Move &Up"), wxDefaultPosition, d.FromDIP(wxSize(90, -1)));
	wxButton *btn_down = new wxButton(&d, -1, _("Move &Down"), wxDefaultPosition, d.FromDIP(wxSize(90, -1)));
	wxButton *btn_all = new wxButton(&d, -1, _("Select &All"), wxDefaultPosition, d.FromDIP(wxSize(80, -1)));
	wxButton *btn_none = new wxButton(&d, -1, _("Select &None"), wxDefaultPosition, d.FromDIP(wxSize(80, -1)));

	btn_up->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { Move(-1); });
	btn_down->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { Move(1); });
	btn_all->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { SetAll(true); });
	btn_none->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { SetAll(false); });

	wxSizer *top_buttons = new wxBoxSizer(wxHORIZONTAL);
	top_buttons->Add(btn_up, wxSizerFlags(1).Expand());
	top_buttons->Add(btn_down, wxSizerFlags(1).Expand().Border(wxRIGHT));
	top_buttons->Add(btn_all, wxSizerFlags(1).Expand());
	top_buttons->Add(btn_none, wxSizerFlags(1).Expand());

	filter_description = new wxTextCtrl(&d, -1, wxEmptyString, wxDefaultPosition, d.FromDIP(wxSize(200, 60)), wxTE_MULTILINE | wxTE_READONLY);

	// Charset dropdown list
	wxStaticText *charset_list_label = new wxStaticText(&d, -1, _("Text encoding:"));
	charset_list = new wxChoice(&d, -1, wxDefaultPosition, wxDefaultSize, to_wx(agi::charset::GetEncodingsList<std::vector<std::string>>()));
	wxSizer *charset_list_sizer = new wxBoxSizer(wxHORIZONTAL);
	charset_list_sizer->Add(charset_list_label, wxSizerFlags().Center().Border(wxRIGHT));
	charset_list_sizer->Add(charset_list, wxSizerFlags(1).Expand());
	if (!charset_list->SetStringSelection(to_wx(core.ass->Properties.export_encoding)))
		charset_list->SetStringSelection(wxS("Unicode (UTF-8)"));

	wxSizer *top_sizer = new wxStaticBoxSizer(wxVERTICAL, &d, _("Filters"));
	top_sizer->Add(filter_list, wxSizerFlags(1).Expand());
	top_sizer->Add(top_buttons, wxSizerFlags(0).Expand());
	top_sizer->Add(filter_description, wxSizerFlags(0).Expand().Border(wxTOP));
	top_sizer->Add(charset_list_sizer, wxSizerFlags(0).Expand().Border(wxTOP));

	auto btn_sizer = d.CreateStdDialogButtonSizer(wxOK | wxCANCEL | wxHELP);
	btn_sizer->GetAffirmativeButton()->SetLabelText(_("Export..."));
	d.Bind(wxEVT_BUTTON, &DialogExport::OnProcess, this, wxID_OK);
	d.Bind(wxEVT_BUTTON, std::bind(&HelpButton::OpenPage, "Export"), wxID_HELP);

	wxSizer *horz_sizer = new wxBoxSizer(wxHORIZONTAL);
	opt_sizer = new wxBoxSizer(wxVERTICAL);
	exporter.DrawSettings(&d, opt_sizer);
	horz_sizer->Add(top_sizer, wxSizerFlags().Expand().Border(wxALL & ~wxRIGHT));
	horz_sizer->Add(opt_sizer, wxSizerFlags(1).Expand().Border(wxALL & ~wxLEFT));

	wxSizer *main_sizer = new wxBoxSizer(wxVERTICAL);
	main_sizer->Add(horz_sizer, wxSizerFlags(1).Expand());
	main_sizer->Add(btn_sizer, wxSizerFlags().Expand().Border(wxALL & ~wxTOP));
	d.SetSizerAndFit(main_sizer);
	RefreshOptions();
	d.CenterOnParent();
}

void DialogExport::OnProcess(wxCommandEvent &) {
	if (!d.TransferDataFromWindow()) return;

	auto filename = c->RequestSaveFile({
		from_wx(_("Export subtitles file")),
		"",
		"",
		"",
		SubtitleFormat::GetWildcards(1)
	});
	if (filename.empty()) return;

	try {
		wxBusyCursor busy;
		exporter.Export(filename, from_wx(charset_list->GetStringSelection()), &d);
	}
	catch (agi::InvalidInputException const& err) {
		c->ShowError(err.GetMessage(), from_wx(_("Error exporting subtitles")));
		return;
	}
	catch (agi::UserCancelException const&) { }
	catch (agi::Exception const& err) {
		c->ShowError(err.GetMessage(), "Error exporting subtitles");
	}
	catch (std::exception const& err) {
		c->ShowError(err.what(), "Error exporting subtitles");
	}
	catch (...) {
		c->ShowError("Unknown error", "Error exporting subtitles");
	}

	d.EndModal(0);
}

void DialogExport::OnChange(wxCommandEvent &) {
	int index = filter_list->GetSelection();
	if (index != wxNOT_FOUND)
		filter_description->SetValue(to_wx(exporter.entries[index].filter->GetDescription()));
}

void DialogExport::SetAll(bool new_value) {
	filter_list->Freeze();
	for (size_t i = 0; i < exporter.entries.size(); ++i) {
		exporter.entries[i].checked = new_value;
		filter_list->Check(i, new_value);
	}
	filter_list->Thaw();
	RefreshOptions();
}

void DialogExport::RefreshOptions() {
	for (auto const& entry : exporter.entries) {
		if (entry.settings)
			opt_sizer->Show(entry.settings, entry.checked, true);
	}
	d.Layout();
	d.GetSizer()->Fit(&d);
}
}

void ShowExportDialog(agi::Context *c) {
	if (!AssExporter::IsActive())
		DialogExport(c).ShowModal();
}
