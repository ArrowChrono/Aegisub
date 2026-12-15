// Copyright (c) 2012, Thomas Goyne <plorkyeran@aegisub.org>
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

#include "compat.h"
#include "ass_parse_error.h"
#include "dialogs.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "subs_controller.h"
#include "subtitle_format.h"
#include "format.h"
#include "libresrc/libresrc.h"
#include "options.h"

#include <libaegisub/path.h>

#include <algorithm>
#include <map>
#include <string>
#include <vector>
#include <wx/button.h>
#include <wx/dialog.h>
#include <wx/dir.h>
#include <wx/filename.h>
#include <wx/listbox.h>
#include <wx/sizer.h>
#include <wx/string.h>

namespace {
using subtitle_recovery::Kind;
struct Version {
	wxString filename;
	wxDateTime date;
	wxString display;
	unsigned sequence;
};

struct AutosaveFile {
	wxString name;
	std::vector<Version> versions;
};

class DialogAutosave {
	wxDialog d;
	std::vector<AutosaveFile> files;

	wxListBox *file_list;
	wxListBox *version_list;

	void Populate(std::map<wxString, AutosaveFile> &files_map, agi::fs::path const& path, Kind kind, wxString const& name_fmt);
	void OnSelectFile(wxCommandEvent&);

public:
	DialogAutosave(agi::Context *context);
	std::string ChosenFile() const;

	int ShowModal() { return d.ShowModal(); }
};

DialogAutosave::DialogAutosave(agi::Context *context)
: d(context->GetUI().parent, -1, _("Open autosave file"), wxDefaultPosition, wxSize(800, 350), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
{
	d.SetSize(d.FromDIP(wxSize(800, 350)));
	d.SetIcon(GETICON(open_toolbutton_16));

	wxSizer *files_box = new wxStaticBoxSizer(wxVERTICAL, &d, _("Files"));
	file_list = new wxListBox(&d, -1);
	file_list->Bind(wxEVT_LISTBOX, &DialogAutosave::OnSelectFile, this);
	files_box->Add(file_list, wxSizerFlags(1).Expand().Border());

	wxSizer *versions_box = new wxStaticBoxSizer(wxVERTICAL, &d, _("Versions"));
	version_list = new wxListBox(&d, -1);
	version_list->Bind(wxEVT_LISTBOX_DCLICK, [=](wxCommandEvent&) { d.EndModal(wxID_OK); });
	versions_box->Add(version_list, wxSizerFlags(1).Expand().Border());

	wxSizer *boxes_sizer = new wxBoxSizer(wxHORIZONTAL);
	boxes_sizer->Add(files_box, wxSizerFlags(1).Expand().Border());
	boxes_sizer->Add(versions_box, wxSizerFlags(1).Expand().Border());

	auto *btn_sizer = d.CreateStdDialogButtonSizer(wxOK | wxCANCEL);
	btn_sizer->GetAffirmativeButton()->SetLabelText(_("Open"));

	wxSizer *main_sizer = new wxBoxSizer(wxVERTICAL);
	main_sizer->Add(boxes_sizer, wxSizerFlags(1).Expand().Border());
	main_sizer->Add(btn_sizer, wxSizerFlags().Expand().Border(wxALL & ~wxTOP));
	d.SetSizer(main_sizer);

	std::map<wxString, AutosaveFile> files_map;
	auto core = context->GetCore();
	auto source = core.subsController->HasFile() ? core.subsController->Filename() : agi::fs::path{};
	auto directory = [&](char const *option) {
		return subtitle_recovery::Directory(core.path->Decode(OPT_GET(option)->GetString()), source);
	};
	Populate(files_map, directory("Path/Auto/Save"), Kind::Periodic, wxS("%s"));
	Populate(files_map, directory("Path/Auto/Backup"), Kind::Original, _("%s [ORIGINAL BACKUP]"));
	Populate(files_map, core.path->Decode("?user/recovered"), Kind::Recovered, _("%s [RECOVERED]"));

	for (auto& [key, file] : files_map)
		files.emplace_back(std::move(file));

	for (auto& file : files) {
		std::ranges::sort(file.versions,
			[](Version const& a, Version const& b) { return a.date == b.date ? a.sequence > b.sequence : a.date > b.date; });
	}

	sort(begin(files), end(files),
		[](AutosaveFile const& a, AutosaveFile const& b) { return a.versions[0].date > b.versions[0].date; });

	for (auto const& file : files)
		file_list->Append(file.name);

	if (file_list->IsEmpty())
		btn_sizer->GetAffirmativeButton()->Disable();
	else {
		file_list->SetSelection(0);
		wxCommandEvent evt;
		OnSelectFile(evt);
	}
}

void DialogAutosave::Populate(std::map<wxString, AutosaveFile> &files_map, agi::fs::path const& path, Kind kind, wxString const& name_fmt) {
	wxString directory(path.wstring());
	wxDir dir;
	if (!dir.Open(directory)) return;

	wxString fn;
	if (!dir.GetFirst(&fn, wxEmptyString, wxDIR_FILES)) return;
	do {
		auto parsed = subtitle_recovery::Parse(from_wx(fn), kind);
		if (!parsed) continue;
		if (kind == Kind::Original) {
			try {
				SubtitleFormat::GetWriter(agi::fs::PathFromString(parsed->name));
			}
			catch (UnknownSubtitleFormatError const&) {
				continue;
			}
		}
		wxFileName file(directory, fn);
		wxDateTime date;
		if (parsed->timestamp.empty() || !date.ParseFormat(to_wx(parsed->timestamp), wxS("%Y-%m-%d-%H-%M-%S")))
			date = file.GetModificationTime();
		auto name = to_wx(parsed->name);
		auto display = agi::wxformat(name_fmt, date.Format());
		if (parsed->sequence != 0)
			display += wxString::Format(wxS(" (#%u)"), parsed->sequence);
		auto& group = files_map[name];
		group.name = name;
		group.versions.push_back({.filename = file.GetFullPath(), .date = date, .display = display, .sequence = parsed->sequence});
	} while (dir.GetNext(&fn));
}

void DialogAutosave::OnSelectFile(wxCommandEvent&) {
	version_list->Clear();
	int sel_file = file_list->GetSelection();
	if (sel_file < 0) return;

	for (auto const& version : files[sel_file].versions)
		version_list->Append(version.display);
	version_list->SetSelection(0);
}

std::string DialogAutosave::ChosenFile() const {
	int sel_file = file_list->GetSelection();
	if (sel_file < 0) return "";

	int sel_version = version_list->GetSelection();
	if (sel_version < 0) return "";

	return from_wx(files[sel_file].versions[sel_version].filename);
}
}

std::string PickAutosaveFile(agi::Context *context) {
	DialogAutosave dialog(context);
	if (dialog.ShowModal() == wxID_OK)
		return dialog.ChosenFile();
	return "";
}
