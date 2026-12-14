// Copyright (c) 2006, Rodrigo Braz Monteiro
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

#include "ass_attachment.h"
#include "ass_file.h"
#include "compat.h"
#include "help_button.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "libresrc/libresrc.h"
#include "options.h"
#include "ui_services.h"
#include "utils.h"

#include <libaegisub/fs.h>
#include <libaegisub/path.h>

#include <wx/button.h>
#include <wx/dialog.h>
#include <wx/listctrl.h>
#include <wx/sizer.h>

namespace {
struct DialogAttachments {
	wxDialog d;
	agi::Context *context;
	AssFile *ass;
	agi::Path &path_helper;

	wxListView *listView;
	wxButton *extractButton;
	wxButton *deleteButton;

	void OnExtract(wxCommandEvent &event);
	void OnDelete(wxCommandEvent &event);
	void OnListClick(wxListEvent &event);

	void UpdateList();
	void AttachFiles(AssEntryGroup group);
	[[nodiscard]] std::string AttachmentDirectory() const;
	void RememberDirectory(agi::fs::path const& directory);

public:
	DialogAttachments(agi::Context *c);
};

DialogAttachments::DialogAttachments(agi::Context *c)
: d(c->GetUI().parent, -1, _("Attachment List"))
, context(c)
, ass(c->GetCore().ass.get())
, path_helper(*c->GetCore().path)
{
	d.SetIcon(GETICON(attach_button_16));

	listView = new wxListView(&d, -1, wxDefaultPosition, d.FromDIP(wxSize(500, 200)));
	UpdateList();

	auto attachFont = new wxButton(&d, -1, _("Attach &Font"));
	auto attachGraphics = new wxButton(&d, -1, _("Attach &Graphics"));
	extractButton = new wxButton(&d, -1, _("E&xtract"));
	deleteButton = new wxButton(&d, -1, _("&Delete"));
	extractButton->Enable(false);
	deleteButton->Enable(false);

	auto buttonSizer = new wxBoxSizer(wxHORIZONTAL);
	buttonSizer->Add(attachFont, 1);
	buttonSizer->Add(attachGraphics, 1);
	buttonSizer->Add(extractButton, 1);
	buttonSizer->Add(deleteButton, 1);
	buttonSizer->Add(new HelpButton(&d, "Attachment Manager"), 1, wxLEFT, 5);
	buttonSizer->Add(new wxButton(&d, wxID_CANCEL, _("&Close")), 1);

	auto mainSizer = new wxBoxSizer(wxVERTICAL);
	mainSizer->Add(listView, 1, wxTOP | wxLEFT | wxRIGHT | wxEXPAND, 5);
	mainSizer->Add(buttonSizer, 0, wxALL | wxEXPAND, 5);
	d.SetSizerAndFit(mainSizer);
	d.CenterOnParent();

	attachFont->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { AttachFiles(AssEntryGroup::FONT); });
	attachGraphics->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { AttachFiles(AssEntryGroup::GRAPHIC); });
	extractButton->Bind(wxEVT_BUTTON, &DialogAttachments::OnExtract, this);
	deleteButton->Bind(wxEVT_BUTTON, &DialogAttachments::OnDelete, this);

	listView->Bind(wxEVT_LIST_ITEM_SELECTED, &DialogAttachments::OnListClick, this);
	listView->Bind(wxEVT_LIST_ITEM_DESELECTED, &DialogAttachments::OnListClick, this);
	listView->Bind(wxEVT_LIST_ITEM_FOCUSED, &DialogAttachments::OnListClick, this);
}

void DialogAttachments::UpdateList() {
	listView->ClearAll();

	listView->InsertColumn(0, _("Attachment name"), wxLIST_FORMAT_LEFT, 280);
	listView->InsertColumn(1, _("Size"), wxLIST_FORMAT_LEFT, 100);
	listView->InsertColumn(2, _("Group"), wxLIST_FORMAT_LEFT, 100);

	for (auto& attach : ass->Attachments) {
		int row = listView->GetItemCount();
		listView->InsertItem(row, to_wx(attach.GetFileName(true)));
		listView->SetItem(row, 1, PrettySize(attach.GetSize()));
		listView->SetItem(row, 2, to_wx(attach.GroupHeader()));
	}
}

std::string DialogAttachments::AttachmentDirectory() const {
	return agi::fs::PathToString(path_helper.Decode(OPT_GET("Path/Attachments")->GetString()));
}

void DialogAttachments::RememberDirectory(agi::fs::path const& directory) {
	if (!directory.empty())
		OPT_SET("Path/Attachments")->SetString(path_helper.Encode(directory));
}

std::string AttachmentFilter(AssEntryGroup group, std::string const& pattern) {
	auto label = group == AssEntryGroup::FONT ? _("Font Files") : _("Graphic Files");
	auto all = from_wx(_("All Files")) + " (*.*)|*.*";
	if (pattern.empty()) return all;
	return from_wx(label) + " (" + pattern + ")|" + pattern + "|" + all;
}

void DialogAttachments::AttachFiles(AssEntryGroup group) {
	bool font = group == AssEntryGroup::FONT;
	auto paths = context->RequestOpenFiles({
		.title = from_wx(_("Choose file to be attached")),
		.wildcard = AttachmentFilter(group, font ? "*.ttf;*.ttc;*.otf;*.pfb" : "*.bmp;*.gif;*.jpg;*.ico;*.wmf"),
		.default_path = AttachmentDirectory()
	});
	if (paths.empty()) return;

	try {
		ass->InsertAttachments(paths, from_wx(font ? _("attach font file") : _("attach graphics file")), group);
		RememberDirectory(paths.front().parent_path());
	}
	catch (agi::fs::FileSystemError const& error) {
		context->ShowError(error.GetMessage(), from_wx(_("Could not attach files")));
	}
	UpdateList();
}

void DialogAttachments::OnExtract(wxCommandEvent &) {
	int i = listView->GetFirstSelected();
	if (i == -1) return;

	agi::fs::path target_path;
	bool const fullPath = listView->GetNextSelected(i) == -1;
	if (fullPath) {
		auto const& attachment = ass->Attachments[i];
		auto name = AttachmentLeafName(attachment.GetFileName());
		auto extension = agi::fs::PathToString(agi::fs::PathFromString(name).extension());
		// Do not let a header supply additional wildcard patterns.
		if (extension.find(';') != std::string::npos) extension.clear();
		target_path = context->RequestSaveFile({
			.title = from_wx(_("Select the path to save the file to:")),
			.default_filename = name,
			.default_extension = extension,
			.wildcard = AttachmentFilter(attachment.Group(), extension.empty() ? "" : "*" + extension),
			.default_path = AttachmentDirectory()
		});
	}
	else {
		target_path = context->RequestSelectDirectory({
			.title = from_wx(_("Select the path to save the files to:")),
			.default_path = AttachmentDirectory()
		});
	}
	if (target_path.empty()) return;

	std::vector<agi::fs::path> targets;
	try {
		if (fullPath) targets.push_back(target_path);
		else {
			std::vector<std::string> names;
			for (auto row = i; row != -1; row = listView->GetNextSelected(row))
				names.push_back(ass->Attachments[row].GetFileName());
			targets = PlanAttachmentExtraction(target_path, names);
		}
	}
	catch (std::filesystem::filesystem_error const& error) {
		context->ShowError(error.what(), from_wx(_("Could not extract attachments")));
		return;
	}

	std::string errors;
	for (auto const& target : targets) {
		auto const& attach = ass->Attachments[i];
		try {
			if (fullPath) attach.Extract(target);
			else attach.ExtractNew(target);
		}
		catch (agi::Exception const& error) {
			errors += agi::fs::PathToString(target) + "\n" + error.GetMessage() + "\n";
		}
		catch (std::filesystem::filesystem_error const& error) {
			errors += agi::fs::PathToString(target) + "\n" + error.what() + "\n";
		}
		i = listView->GetNextSelected(i);
	}
	if (errors.empty())
		RememberDirectory(fullPath ? target_path.parent_path() : target_path);
	else
		context->ShowError(errors, from_wx(_("Could not extract attachments")));
}

void DialogAttachments::OnDelete(wxCommandEvent &) {
	std::vector<size_t> rows;
	for (auto i = listView->GetFirstSelected(); i != -1; i = listView->GetNextSelected(i))
		rows.push_back(i);
	if (rows.empty()) return;
	ass->RemoveAttachments(rows, from_wx(_("remove attachment")));

	UpdateList();
	extractButton->Enable(false);
	deleteButton->Enable(false);
}

void DialogAttachments::OnListClick(wxListEvent &) {
	bool hasSel = listView->GetFirstSelected() != -1;
	extractButton->Enable(hasSel);
	deleteButton->Enable(hasSel);
}
}

void ShowAttachmentsDialog(agi::Context *c) {
	DialogAttachments(c).d.ShowModal();
}
