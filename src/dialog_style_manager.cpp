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

#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_parse_error.h"
#include "ass_style.h"
#include "ass_style_resolution.h"
#include "ass_style_storage.h"
#include "charset_detect.h"
#include "compat.h"
#include "dialog_manager.h"
#include "dialog_style_editor.h"
#include "dialogs.h"
#include "format.h"
#include "help_button.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "libresrc/libresrc.h"
#include "font_family_catalog_ui.h"
#include "options.h"
#include "perf_trace.h"
#include "persist_location.h"
#include "selection_controller.h"
#include "ui_services.h"

#include <libaegisub/string_utils.h>
#include "subtitle_format.h"

#include <libaegisub/fs.h>
#include <libaegisub/make_unique.h>
#include <libaegisub/path.h>
#include <libaegisub/signal.h>
#include <libaegisub/split.h>
#include <libaegisub/vfr.h>

#include <algorithm>
#include <chrono>
#include <functional>
#include <memory>
#include <vector>
#include <wx/bmpbuttn.h>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/combobox.h>
#include <wx/combobox.h>
#include <wx/filename.h>
#include <wx/intl.h>
#include <wx/listbox.h>
#include <wx/radiobox.h>
#include <wx/sizer.h>
#include <wx/spinctrl.h>
#include <wx/textctrl.h>
#include <wx/textdlg.h>
#include <wx/choicdlg.h> // Keep this last so wxUSE_CHOICEDLG is set.

namespace {
class DialogStyleManager final : public wxDialog {
	agi::Context *c; ///< Project context
	std::unique_ptr<PersistLocation> persist;

	agi::signal::Connection commit_connection;
	agi::signal::Connection active_line_connection;

	/// Styles in the current subtitle file
	std::vector<AssStyle*> styleMap;
	aegisub::ass_style_resolution::StyleResolutionGraph style_resolution;
	std::vector<std::string> current_style_tooltips;

	/// Style storage manager
	AssStyleStorage Store;

	wxComboBox *CatalogList;
	wxListBox *StorageList;
	wxListBox *CurrentList;

	wxButton *CatalogDelete;

	wxButton *MoveToLocal;
	wxButton *MoveToStorage;

	wxButton *StorageNew;
	wxButton *StorageEdit;
	wxButton *StorageCopy;
	wxButton *StorageDelete;
	wxButton *StorageMoveUp;
	wxButton *StorageMoveDown;
	wxButton *StorageMoveTop;
	wxButton *StorageMoveBottom;
	wxButton *StorageSort;

	wxButton *CurrentNew;
	wxButton *CurrentEdit;
	wxButton *CurrentCopy;
	wxButton *CurrentDelete;
	wxButton *CurrentClean;
	wxButton *CurrentMoveUp;
	wxButton *CurrentMoveDown;
	wxButton *CurrentMoveTop;
	wxButton *CurrentMoveBottom;
	wxButton *CurrentSort;

	/// Load the list of available storages
	void LoadCatalog();
	/// Load the style list from the subtitles file
	void LoadCurrentStyles(int commit_type);
	/// Enable/disable all of the buttons as appropriate
	void UpdateButtons();
	wxString CurrentStyleDisplayName(size_t index) const;
	bool SelectCurrentStyleName(std::string const& name, bool select = true);
	/// Move styles up or down
	/// @param storage Storage or current file styles
	/// @param type 0: up; 1: top; 2: down; 3: bottom; 4: sort
	void MoveStyles(bool storage, int type);

	/// Open the style editor for the given style on the script
	/// @param style Style to edit, or nullptr for new
	/// @param new_name Default new name for copies
	void ShowCurrentEditor(AssStyle *style, std::string const& new_name = "");

	/// Open the style editor for the given style in the storage
	/// @param index Storage row to edit, or -1 for new
	/// @param new_name Default new name for copies
	void ShowStorageEditor(int index, std::string const& new_name = "");

	void RefreshStorage();
	bool CommitStorage(AssStyleStorage& pending);
	void CreateCatalog(std::string const& name, bool with_default);

	void OnChangeCatalog();
	void OnCatalogNew();
	void OnCatalogDelete();

	void OnCopyToCurrent();
	void OnCopyToStorage();

	void OnCurrentCopy();
	void OnCurrentDelete();
	void OnCurrentEdit();
	void OnCurrentImport();
	void OnCurrentNew();
	void OnCurrentClean();
	void OnCurrentListMouseMove(wxMouseEvent &event);

	void OnStorageCopy();
	void OnStorageDelete();
	void OnStorageEdit();
	void OnStorageNew();

	void OnKeyDown(wxKeyEvent &event);
	void PasteToCurrent();
	void PasteToStorage();

	template<class T>
	void CopyToClipboard(wxListBox *list, T const& v);

	void OnActiveLineChanged(AssDialogue *new_line);

public:
	DialogStyleManager(agi::Context *context);
};

wxBitmapButton *add_bitmap_button(wxWindow *parent, wxSizer *sizer, wxBitmapBundle const& img, wxString const& tooltip) {
	wxBitmapButton *btn = new wxBitmapButton(parent, -1, wxNullBitmap);
	btn->SetBitmap(img);
	btn->SetToolTip(tooltip);
	sizer->Add(btn, wxSizerFlags().Expand());
	return btn;
}

wxSizer *make_move_buttons(wxWindow *parent, wxButton **up, wxButton **down, wxButton **top, wxButton **bottom, wxButton **sort) {
	wxSizer *sizer = new wxBoxSizer(wxVERTICAL);
	sizer->AddStretchSpacer(1);

#if defined(__WXMSW__)
	*up     = add_bitmap_button(parent, sizer, CMD_ICON_BUNDLE_GET(arrow_up, wxLayout_Default), _("Move style up"));
	*down   = add_bitmap_button(parent, sizer, CMD_ICON_BUNDLE_GET(arrow_down, wxLayout_Default), _("Move style down"));
	*top    = add_bitmap_button(parent, sizer, CMD_ICON_BUNDLE_GET(arrow_up_stop, wxLayout_Default), _("Move style to top"));
	*bottom = add_bitmap_button(parent, sizer, CMD_ICON_BUNDLE_GET(arrow_down_stop, wxLayout_Default), _("Move style to bottom"));
	*sort   = add_bitmap_button(parent, sizer, CMD_ICON_BUNDLE_GET(arrow_sort, wxLayout_Default), _("Sort styles alphabetically"));
#else
	*up     = add_bitmap_button(parent, sizer, wxBitmapBundle::FromBitmap(GETIMAGE(arrow_up_24)), _("Move style up"));
	*down   = add_bitmap_button(parent, sizer, wxBitmapBundle::FromBitmap(GETIMAGE(arrow_down_24)), _("Move style down"));
	*top    = add_bitmap_button(parent, sizer, wxBitmapBundle::FromBitmap(GETIMAGE(arrow_up_stop_24)), _("Move style to top"));
	*bottom = add_bitmap_button(parent, sizer, wxBitmapBundle::FromBitmap(GETIMAGE(arrow_down_stop_24)), _("Move style to bottom"));
	*sort   = add_bitmap_button(parent, sizer, wxBitmapBundle::FromBitmap(GETIMAGE(arrow_sort_24)), _("Sort styles alphabetically"));
#endif

	sizer->AddStretchSpacer(1);
	return sizer;
}

wxSizer *make_edit_buttons(wxWindow *parent, wxString move_label, wxButton **move, wxButton **nw, wxButton **edit, wxButton **copy, wxButton **del) {
	wxSizer *sizer = new wxBoxSizer(wxHORIZONTAL);

	*move = new wxButton(parent, -1, move_label);
	*nw = new wxButton(parent, -1, _("&New"));
	*edit = new wxButton(parent, -1, _("&Edit"));
	*copy = new wxButton(parent, -1, _("&Copy"));
	*del = new wxButton(parent, -1, _("&Delete"));

	sizer->Add(*nw, wxSizerFlags(1).Expand().Border(wxRIGHT));
	sizer->Add(*edit, wxSizerFlags(1).Expand().Border(wxRIGHT));
	sizer->Add(*copy, wxSizerFlags(1).Expand().Border(wxRIGHT));
	sizer->Add(*del, wxSizerFlags(1).Expand());

	return sizer;
}

template<class Func>
std::string unique_name(Func name_checker, std::string const& source_name) {
	if (name_checker(source_name)) {
		std::string name = agi::format(_("%s - Copy"), source_name);
		for (int i = 2; name_checker(name); ++i)
			name = agi::format(_("%s - Copy (%d)"), source_name, i);
		return name;
	}
	return source_name;
}

struct PasteResult {
	int added = 0;
	int failed = 0;
};

template<class Func1, class Func2>
PasteResult add_styles(Func1 name_checker, Func2 style_adder) {
	auto cb = GetClipboard();
	PasteResult result;
	for (auto tok : agi::Split(cb, '\n')) {
		auto text = agi::util::strings::trim_copy(agi::str(tok));
		if (text.empty()) continue;
		std::unique_ptr<AssStyle> style;
		try {
			style = std::make_unique<AssStyle>(text);
		}
		catch (SubtitleFormatParseError const&) {
			++result.failed;
			continue;
		}
		style->name = unique_name(name_checker, style->name);
		style->UpdateData();
		style_adder(std::move(style));
		++result.added;
	}
	return result;
}

bool confirm_action(agi::Context *context, wxString const& title, wxString const& message, agi::InteractionIcon icon = agi::InteractionIcon::Question) {
	return context->RequestInteraction({
		from_wx(title),
		from_wx(message),
		agi::InteractionButtons::YesNo,
		icon
	}) == agi::InteractionResult::Yes;
}

bool confirm_copyable_action(wxWindow *parent, wxString const& title, wxString const& message) {
	wxDialog dialog(parent, -1, title, wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
	auto *sizer = new wxBoxSizer(wxVERTICAL);
	auto *text = new wxTextCtrl(
		&dialog,
		-1,
		message,
		wxDefaultPosition,
		dialog.FromDIP(wxSize(680, 360)),
		wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP);
	sizer->Add(text, wxSizerFlags(1).Expand().Border(wxALL, 5));

	auto *buttons = dialog.CreateStdDialogButtonSizer(wxOK | wxCANCEL);
	if (auto *ok = buttons->GetAffirmativeButton())
		ok->SetLabel(_("Clean"));
	sizer->Add(buttons, wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM, 5));

	dialog.SetSizerAndFit(sizer);
	dialog.SetMinSize(dialog.GetSize());
	return dialog.ShowModal() == wxID_OK;
}

bool confirm_delete(int n, agi::Context *context, wxString const& title) {
	return n > 0 && confirm_action(
		context,
		title,
		fmt_plural(n, "Are you sure you want to delete this style?", "Are you sure you want to delete these %d styles?", n),
		agi::InteractionIcon::Warning);
}

int get_single_sel(wxListBox *lb) {
	wxArrayInt selections;
	int n = lb->GetSelections(selections);
	return n == 1 ? selections[0] : -1;
}

DialogStyleManager::DialogStyleManager(agi::Context *context)
: wxDialog(context->GetUI().parent, -1, _("Styles Manager"))
, c(context)
, commit_connection(context->GetCore().ass->AddCommitListener(&DialogStyleManager::LoadCurrentStyles, this))
, active_line_connection(context->GetCore().selectionController->AddActiveLineListener(&DialogStyleManager::OnActiveLineChanged, this))
{
	using std::bind;
	auto duration_ms = [](auto const& started) {
		return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
	};
	auto observe_phase = [&](char const* phase, auto&& callback) {
		auto const started = std::chrono::steady_clock::now();
		callback();
		perf_trace::ObserveWindowOpenPhase("style_manager", phase, duration_ms(started));
	};
	SetIcon(GETICON(style_toolbutton_16));
	auto const create_controls_started = std::chrono::steady_clock::now();

	// Catalog
	wxSizer *CatalogBox = new wxStaticBoxSizer(wxHORIZONTAL,this,_("Catalog of available storages"));
	CatalogList = new wxComboBox(this,-1, wxEmptyString, wxDefaultPosition, wxSize(-1,-1), 0, nullptr, wxCB_READONLY);
	wxButton *CatalogNew = new wxButton(this, -1, _("New"));
	CatalogDelete = new wxButton(this, -1, _("Delete"));
	CatalogBox->Add(CatalogList,1,wxEXPAND | wxRIGHT,5);
	CatalogBox->Add(CatalogNew,0,wxRIGHT,5);
	CatalogBox->Add(CatalogDelete,0,0,0);

	// Storage styles list
	wxSizer *StorageButtons = make_edit_buttons(this, _("Copy to &current script ->"), &MoveToLocal, &StorageNew, &StorageEdit, &StorageCopy, &StorageDelete);

	wxSizer *StorageListSizer = new wxBoxSizer(wxHORIZONTAL);
	StorageList = new wxListBox(this, -1, wxDefaultPosition, FromDIP(wxSize(240, 250)), 0, nullptr, wxLB_EXTENDED);
	StorageListSizer->Add(StorageList,1,wxEXPAND | wxRIGHT,0);
	StorageListSizer->Add(make_move_buttons(this, &StorageMoveUp, &StorageMoveDown, &StorageMoveTop, &StorageMoveBottom, &StorageSort), wxSizerFlags().Expand());

	wxSizer *StorageBox = new wxStaticBoxSizer(wxVERTICAL, this, _("Storage"));
	StorageBox->Add(StorageListSizer,1,wxEXPAND | wxBOTTOM,5);
	StorageBox->Add(MoveToLocal,0,wxEXPAND | wxBOTTOM,5);
	StorageBox->Add(StorageButtons,0,wxEXPAND | wxBOTTOM,0);

	// Local styles list
	wxButton *CurrentImport = new wxButton(this, -1, _("&Import from script..."));
	CurrentClean = new wxButton(this, -1, _("&Clean"));
	wxSizer *CurrentButtons = make_edit_buttons(this, _("<- Copy to &storage"), &MoveToStorage, &CurrentNew, &CurrentEdit, &CurrentCopy, &CurrentDelete);

	wxSizer *MoveImportSizer = new wxBoxSizer(wxHORIZONTAL);
	MoveImportSizer->Add(MoveToStorage,1,wxEXPAND | wxRIGHT,5);
	MoveImportSizer->Add(CurrentImport,1,wxEXPAND | wxRIGHT,5);
	MoveImportSizer->Add(CurrentClean,0,wxEXPAND,0);

	wxSizer *CurrentListSizer = new wxBoxSizer(wxHORIZONTAL);
	CurrentList = new wxListBox(this, -1, wxDefaultPosition, FromDIP(wxSize(240, 250)), 0, nullptr, wxLB_EXTENDED);
	CurrentListSizer->Add(CurrentList,1,wxEXPAND | wxRIGHT,0);
	CurrentListSizer->Add(make_move_buttons(this, &CurrentMoveUp, &CurrentMoveDown, &CurrentMoveTop, &CurrentMoveBottom, &CurrentSort), wxSizerFlags().Expand());

	wxSizer *CurrentBox = new wxStaticBoxSizer(wxVERTICAL, this, _("Current script"));
	CurrentBox->Add(CurrentListSizer,1,wxEXPAND | wxBOTTOM,5);
	CurrentBox->Add(MoveImportSizer,0,wxEXPAND | wxBOTTOM,5);
	CurrentBox->Add(CurrentButtons,0,wxEXPAND | wxBOTTOM,0);

	// Buttons
	wxStdDialogButtonSizer *buttonSizer = CreateStdDialogButtonSizer(wxCANCEL | wxHELP);
	buttonSizer->GetCancelButton()->SetLabel(_("Close"));
	Bind(wxEVT_BUTTON, bind(&HelpButton::OpenPage, "Styles Manager"), wxID_HELP);

	// General layout
	wxSizer *StylesSizer = new wxBoxSizer(wxHORIZONTAL);
	StylesSizer->Add(StorageBox,0,wxRIGHT | wxEXPAND,5);
	StylesSizer->Add(CurrentBox,0,wxLEFT | wxEXPAND,0);
	wxSizer *MainSizer = new wxBoxSizer(wxVERTICAL);
	MainSizer->Add(CatalogBox,0,wxEXPAND | wxLEFT | wxRIGHT | wxTOP,5);
	MainSizer->Add(StylesSizer,1,wxEXPAND | wxALL,5);
	MainSizer->Add(buttonSizer,0,wxBOTTOM | wxEXPAND,5);

	perf_trace::ObserveWindowOpenPhase("style_manager", "create_controls", duration_ms(create_controls_started));

	observe_phase("dialog_fit", [&] {
		SetSizerAndFit(MainSizer);
	});

	// Position window
	observe_phase("persist_location", [&] {
		persist = agi::make_unique<PersistLocation>(this, "Tool/Style Manager");
	});

	// Populate lists
	observe_phase("load_catalog", [&] {
		LoadCatalog();
	});
	observe_phase("load_current_styles", [&] {
		LoadCurrentStyles(AssFile::COMMIT_STYLES | AssFile::COMMIT_DIAG_META);
	});

	//Set key handlers for lists
	observe_phase("bind_events", [&] {
		CatalogList->Bind(wxEVT_KEY_DOWN, &DialogStyleManager::OnKeyDown, this);
		StorageList->Bind(wxEVT_KEY_DOWN, &DialogStyleManager::OnKeyDown, this);
		CurrentList->Bind(wxEVT_KEY_DOWN, &DialogStyleManager::OnKeyDown, this);

		StorageMoveUp->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { MoveStyles(true, 0); });
		StorageMoveTop->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { MoveStyles(true, 1); });
		StorageMoveDown->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { MoveStyles(true, 2); });
		StorageMoveBottom->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { MoveStyles(true, 3); });
		StorageSort->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { MoveStyles(true, 4); });

		CurrentMoveUp->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { MoveStyles(false, 0); });
		CurrentMoveTop->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { MoveStyles(false, 1); });
		CurrentMoveDown->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { MoveStyles(false, 2); });
		CurrentMoveBottom->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { MoveStyles(false, 3); });
		CurrentSort->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { MoveStyles(false, 4); });

		CatalogNew->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { OnCatalogNew(); });
		CatalogDelete->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { OnCatalogDelete(); });

		StorageNew->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { OnStorageNew(); });
		StorageEdit->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { OnStorageEdit(); });
		StorageCopy->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { OnStorageCopy(); });
		StorageDelete->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { OnStorageDelete(); });

		CurrentNew->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { OnCurrentNew(); });
		CurrentEdit->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { OnCurrentEdit(); });
		CurrentCopy->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { OnCurrentCopy(); });
		CurrentDelete->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { OnCurrentDelete(); });

		CurrentImport->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { OnCurrentImport(); });
		CurrentClean->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { OnCurrentClean(); });
		CurrentList->Bind(wxEVT_MOTION, &DialogStyleManager::OnCurrentListMouseMove, this);

		MoveToLocal->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { OnCopyToCurrent(); });
		MoveToStorage->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { OnCopyToStorage(); });
	});

	CatalogList->Bind(wxEVT_COMBOBOX, [=](wxCommandEvent&) { OnChangeCatalog(); });

	StorageList->Bind(wxEVT_LISTBOX, [=](wxCommandEvent&) { UpdateButtons(); });
	StorageList->Bind(wxEVT_LISTBOX_DCLICK, [=](wxCommandEvent&) { OnStorageEdit(); });

	CurrentList->Bind(wxEVT_LISTBOX, [=](wxCommandEvent&) { UpdateButtons(); });
	CurrentList->Bind(wxEVT_LISTBOX_DCLICK, [=](wxCommandEvent&) { OnCurrentEdit(); });
}

wxString DialogStyleManager::CurrentStyleDisplayName(size_t index) const {
	if (index >= styleMap.size())
		return {};

	auto name = to_wx(styleMap[index]->name);
	if (index < current_style_tooltips.size() && !current_style_tooltips[index].empty())
		return wxString::FromUTF8("\xE2\x9A\xA0 ") + name;
	return name;
}

bool DialogStyleManager::SelectCurrentStyleName(std::string const& name, bool select) {
	auto *resolved = c->GetCore().ass->GetStyle(name);
	if (resolved) {
		for (size_t i = 0; i < styleMap.size(); ++i) {
			if (styleMap[i] == resolved) {
				CurrentList->SetSelection(static_cast<int>(i), select);
				return true;
			}
		}
	}

	for (size_t i = 0; i < styleMap.size(); ++i) {
		if (styleMap[i]->name == name) {
			CurrentList->SetSelection(static_cast<int>(i), select);
			return true;
		}
	}

	return false;
}

void DialogStyleManager::LoadCurrentStyles(int commit_type) {
	auto core = c->GetCore();
	bool reload_styles = commit_type & AssFile::COMMIT_STYLES || commit_type == AssFile::COMMIT_NEW;
	bool refresh_resolution = reload_styles || (commit_type & (AssFile::COMMIT_DIAG_META | AssFile::COMMIT_DIAG_TEXT));

	if (refresh_resolution)
		style_resolution = aegisub::ass_style_resolution::BuildStyleResolutionGraph(*core.ass);

	if (reload_styles) {
		CurrentList->Clear();
		styleMap.clear();
		current_style_tooltips.clear();

		size_t index = 0;
		for (auto& style : core.ass->Styles) {
			styleMap.push_back(&style);
			current_style_tooltips.push_back(aegisub::ass_style_resolution::BuildStyleIssueTooltip(style_resolution, static_cast<int>(index)));
			CurrentList->Append(CurrentStyleDisplayName(index));
			++index;
		}
	}
	else if (refresh_resolution) {
		current_style_tooltips.clear();
		for (size_t i = 0; i < styleMap.size(); ++i) {
			current_style_tooltips.push_back(aegisub::ass_style_resolution::BuildStyleIssueTooltip(style_resolution, static_cast<int>(i)));
			CurrentList->SetString(i, CurrentStyleDisplayName(i));
		}
	}

	if (commit_type & AssFile::COMMIT_DIAG_META) {
		AssDialogue *dia = core.selectionController->GetActiveLine();
		CurrentList->DeselectAll();
		if ((!dia || commit_type == AssFile::COMMIT_NEW || !SelectCurrentStyleName(dia->Style.get())) && CurrentList->GetCount())
			CurrentList->SetSelection(0);
	}

	UpdateButtons();
}

void DialogStyleManager::OnActiveLineChanged(AssDialogue *new_line) {
	if (new_line) {
		CurrentList->DeselectAll();
		SelectCurrentStyleName(new_line->Style.get());
		UpdateButtons();
	}
}

bool DialogStyleManager::CommitStorage(AssStyleStorage& pending) {
	try {
		pending.Save();
	}
	catch (agi::Exception const& err) {
		c->ShowError(err.GetMessage(), from_wx(_("Could not save style storage")));
		return false;
	}
	Store = std::move(pending);
	RefreshStorage();
	return true;
}

void DialogStyleManager::RefreshStorage() {
	StorageList->Clear();
	StorageList->Append(to_wx(Store.GetNames()));

	UpdateButtons();
}

void DialogStyleManager::OnChangeCatalog() {
	auto core = c->GetCore();
	std::string catalog(from_wx(CatalogList->GetStringSelection()));
	try {
		Store.LoadCatalog(catalog);
		core.ass->Properties.style_storage = catalog;
	}
	catch (agi::Exception const& err) {
		Store = AssStyleStorage{};
		c->ShowError(err.GetMessage(), from_wx(_("Could not load style storage")));
	}
	RefreshStorage();
	if (Store.IsPartial())
		c->ShowWarning(from_wx(_("Some lines could not be loaded. This storage is read-only to protect the original file.")), from_wx(_("Style storage")));
}

void DialogStyleManager::CreateCatalog(std::string const& name, bool with_default) {
	AssStyleStorage pending;
	try {
		pending.LoadCatalog(name);
	}
	catch (agi::Exception const& err) {
		c->ShowError(err.GetMessage());
		return;
	}
	if (with_default) pending.push_back(std::make_unique<AssStyle>());
	if (!CommitStorage(pending)) return;
	CatalogList->Append(to_wx(name));
	CatalogList->SetStringSelection(to_wx(name));
	c->GetCore().ass->Properties.style_storage = name;
	UpdateButtons();
}

void DialogStyleManager::LoadCatalog() {
	CatalogList->Clear();

	// Get saved style catalogs
	auto catalogs = AssStyleStorage::GetCatalogs();
	for (auto const& c : catalogs)
		CatalogList->Append(to_wx(c));

	// Create a default storage if there are none
	if (CatalogList->IsListEmpty()) {
		CreateCatalog("Default", true);
		return;
	}

	// Set to default if available
	std::string pickStyle = c->GetCore().ass->Properties.style_storage;
	if (pickStyle.empty())
		pickStyle = "Default";

	int opt = CatalogList->FindString(to_wx(pickStyle), false);
	CatalogList->SetSelection(opt == wxNOT_FOUND ? 0 : opt);

	OnChangeCatalog();
}

void DialogStyleManager::OnCatalogNew() {
	wxString name = wxGetTextFromUser(_("New storage name:"), _("New catalog entry"), wxEmptyString, this);
	if (!name) return;

	// Remove bad characters from the name
	wxString badchars = wxFileName::GetForbiddenChars(wxPATH_DOS);
	int badchars_removed = 0;
	for (wxUniCharRef chr : name) {
		if (badchars.find(chr) != badchars.npos) {
			chr = '_';
			++badchars_removed;
		}
	}

	// Make sure that there is no storage with the same name (case insensitive search since Windows filenames are case insensitive)
	if (CatalogList->FindString(name, false) != wxNOT_FOUND) {
		c->ShowError(
			from_wx(_("A catalog with that name already exists.")),
			from_wx(_("Catalog name conflict")));
		return;
	}

	// Warn about bad characters
	if (badchars_removed) {
		c->ShowWarning(
			from_wx(fmt_tl("The specified catalog name contains one or more illegal characters. They have been replaced with underscores instead.\nThe catalog has been renamed to \"%s\".", name)),
			from_wx(_("Invalid characters")));
	}

	CreateCatalog(from_wx(name), false);
}

void DialogStyleManager::OnCatalogDelete() {
	if (CatalogList->GetCount() == 1) return;

	wxString name = CatalogList->GetStringSelection();
	wxString message = fmt_tl("Are you sure you want to delete the storage \"%s\" from the catalog?", name);
	if (confirm_action(c, _("Confirm delete"), message, agi::InteractionIcon::Warning)) {
		agi::fs::Remove(AssStyleStorage::GetCatalogPath(from_wx(name)));
		CatalogList->Delete(CatalogList->GetSelection());
		CatalogList->SetSelection(0);
		OnChangeCatalog();
	}
}

void DialogStyleManager::OnCopyToStorage() {
	auto pending = Store;
	wxArrayInt selections;
	int n = CurrentList->GetSelections(selections);
	wxArrayString copied;
	copied.reserve(n);
	for (int i = 0; i < n; i++) {
		AssStyle *current = styleMap.at(selections[i]);
		wxString styleName = to_wx(current->name);

		if (AssStyle *style = pending.GetStyle(current->name)) {
			if (confirm_action(c, _("Style name collision"), fmt_tl("There is already a style with the name \"%s\" in the current storage. Overwrite?", styleName))) {
				*style = *current;
				copied.push_back(styleName);
			}
		}
		else {
			pending.push_back(agi::make_unique<AssStyle>(*current));
			copied.push_back(styleName);
		}
	}

	if (copied.empty() || !CommitStorage(pending)) return;
	for (auto const& style_name : copied)
		StorageList->SetStringSelection(style_name, true);

	UpdateButtons();
}

void DialogStyleManager::OnCopyToCurrent() {
	auto core = c->GetCore();
	wxArrayInt selections;
	int n = StorageList->GetSelections(selections);
	wxArrayString copied;
	copied.reserve(n);
	for (int i = 0; i < n; i++) {
		wxString styleName = StorageList->GetString(selections[i]);

		if (AssStyle *style = core.ass->GetStyle(from_wx(styleName))) {
			if (confirm_action(c, _("Style name collision"), fmt_tl("There is already a style with the name \"%s\" in the current script. Overwrite?", styleName))) {
				*style = *Store[selections[i]];
				copied.push_back(styleName);
			}
		}
		else {
			core.ass->Styles.push_back(*new AssStyle(*Store[selections[i]]));
			copied.push_back(styleName);
		}
	}

	if (copied.empty()) return;
	core.ass->Commit(from_wx(_("style copy")), AssFile::COMMIT_STYLES);

	CurrentList->DeselectAll();
	for (auto const& style_name : copied)
		SelectCurrentStyleName(from_wx(style_name), true);
	UpdateButtons();
}

template<class T>
void DialogStyleManager::CopyToClipboard(wxListBox *list, T const& v) {
	wxArrayInt selections;
	list->GetSelections(selections);

	std::string data;
	for(size_t i = 0; i < selections.size(); ++i) {
		if (i) data += "\r\n";
		AssStyle *s = v[selections[i]];
		s->UpdateData();
		data += s->GetEntryData();
	}

	SetClipboard(data);
}

void DialogStyleManager::PasteToCurrent() {
	auto core = c->GetCore();
	auto result = add_styles(
		[=](std::string const& str) { return core.ass->GetStyle(str); },
		[&](std::unique_ptr<AssStyle> style) {
			core.ass->Styles.push_back(*style);
			style.release();
		});
	if (result.failed)
		c->ShowWarning(from_wx(_("Could not parse style")), from_wx(_("Could not parse style")));

	if (!result.added) return;
	core.ass->Commit(from_wx(_("style paste")), AssFile::COMMIT_STYLES);
}

void DialogStyleManager::PasteToStorage() {
	if (!Store.CanSave()) return;
	auto pending = Store;
	auto result = add_styles(
		[&](std::string const& str) { return pending.GetStyle(str); },
		[&](std::unique_ptr<AssStyle> style) { pending.push_back(std::move(style)); });
	if (result.failed)
		c->ShowWarning(from_wx(_("Could not parse style")), from_wx(_("Could not parse style")));

	if (!result.added || !CommitStorage(pending)) return;
	StorageList->SetSelection(static_cast<int>(Store.size() - 1));
	UpdateButtons();
}

void DialogStyleManager::ShowStorageEditor(int index, std::string const& new_name) {
	if (!Store.CanSave()) return;
	auto font_model = BuildFontFamilyCatalogUiModel();
	auto pending = Store;
	// The editor keeps pointers into its working copy across successive Apply clicks.
	DialogStyleEditor editor(this, index < 0 ? nullptr : pending[index], c, &pending, new_name, font_model, [&] {
		auto snapshot = pending;
		if (!CommitStorage(snapshot)) return false;
		StorageList->SetSelection(new_name.empty() && index >= 0 ? index : static_cast<int>(Store.size() - 1));
		UpdateButtons();
		return true;
	});
	editor.ShowModal();
}

void DialogStyleManager::OnStorageNew() {
	ShowStorageEditor(-1);
}

void DialogStyleManager::OnStorageEdit() {
	int sel = get_single_sel(StorageList);
	if (sel == -1) return;
	ShowStorageEditor(sel);
}

void DialogStyleManager::OnStorageCopy() {
	int sel = get_single_sel(StorageList);
	if (sel == -1) return;

	ShowStorageEditor(sel, unique_name(
		[=](std::string const& str) { return Store.GetStyle(str); }, Store[sel]->name));
}

void DialogStyleManager::OnStorageDelete() {
	wxArrayInt selections;
	int n = StorageList->GetSelections(selections);

	if (Store.CanSave() && confirm_delete(n, c, _("Confirm delete from storage"))) {
		auto pending = Store;
		for (int i = 0; i < n; i++)
			pending.Delete(selections[i] - i);
		CommitStorage(pending);
	}
}

void DialogStyleManager::ShowCurrentEditor(AssStyle *style, std::string const& new_name) {
	auto font_model = BuildFontFamilyCatalogUiModel();
	DialogStyleEditor editor(this, style, c, nullptr, new_name, font_model);
	if (editor.ShowModal()) {
		CurrentList->DeselectAll();
		SelectCurrentStyleName(editor.GetStyleName());
		UpdateButtons();
	}
}

void DialogStyleManager::OnCurrentNew() {
	ShowCurrentEditor(nullptr);
}

void DialogStyleManager::OnCurrentEdit() {
	int sel = get_single_sel(CurrentList);
	if (sel == -1) return;
	ShowCurrentEditor(styleMap[sel]);
}

void DialogStyleManager::OnCurrentCopy() {
	auto core = c->GetCore();
	int sel = get_single_sel(CurrentList);
	if (sel == -1) return;

	ShowCurrentEditor(styleMap[sel], unique_name(
		[=](std::string const& str) { return core.ass->GetStyle(str); },
		styleMap[sel]->name));
}

void DialogStyleManager::OnCurrentDelete() {
	auto core = c->GetCore();
	wxArrayInt selections;
	int n = CurrentList->GetSelections(selections);

	if (confirm_delete(n, c, _("Confirm delete from current"))) {
		for (int i = 0; i < n; i++) {
			delete styleMap.at(selections[i]);
		}
		core.ass->Commit(from_wx(_("style delete")), AssFile::COMMIT_STYLES);
	}
}

void DialogStyleManager::OnCurrentImport() {
	auto core = c->GetCore();
	auto filename = c->RequestOpenFile({
		from_wx(_("Open subtitles file")),
		"Path/Last/Subtitles",
		"",
		"",
		SubtitleFormat::GetWildcards(0)
	});
	if (filename.empty()) return;

	std::string charset;
	try {
		charset = CharSetDetect::GetEncoding(filename, c->GetSingleChoiceInteractionSink());
	}
	catch (agi::UserCancelException const&) {
		return;
	}

	AssFile temp;
	try {
		auto reader = SubtitleFormat::GetReader(filename, charset);
		reader->ReadFile(&temp, filename, 0, charset, c->GetSingleChoiceInteractionSink(), core.backgroundRunnerFactory);
	}
	catch (agi::UserCancelException const&) {
		return;
	}
	catch (agi::Exception const& err) {
		c->ShowError(err.GetMessage());
		return;
	}
	catch (...) {
		c->ShowError("Unknown error");
		return;
	}

	// A renderer lookup by name may select a different definition or none at all.
	std::vector<AssStyle const *> definitions;
	wxArrayString names;
	for (auto const& style : temp.Styles) {
		definitions.push_back(&style);
		names.Add(to_wx(style.name));
	}
	if (definitions.empty()) {
		c->ShowError(from_wx(_("The selected file has no available styles.")), from_wx(_("Error Importing Styles")));
		return;
	}

	// Get selection
	wxArrayInt selections;
	int res = GetSelectedChoices(this, selections, _("Choose styles to import:"), _("Import Styles"), names);
	if (res == -1 || selections.empty()) return;
	bool modified = false;

	// Loop through selection
	for (auto const& sel : selections) {
		auto const& selected = *definitions.at(sel);
		if (AssStyle *existing = core.ass->GetStyle(selected.name)) {
			if (confirm_action(c, _("Style name collision"), fmt_tl("There is already a style with the name \"%s\" in the current script. Overwrite?", selected.name))) {
				modified = true;
				*existing = selected;
			}
			continue;
		}

		// Copy
		modified = true;
		core.ass->Styles.push_back(*new AssStyle(selected));
	}

	// Update
	if (modified)
		core.ass->Commit(from_wx(_("style import")), AssFile::COMMIT_STYLES);
}

void DialogStyleManager::OnCurrentClean() {
	auto core = c->GetCore();
	style_resolution = aegisub::ass_style_resolution::BuildStyleResolutionGraph(*core.ass);
	auto plan = aegisub::ass_style_resolution::BuildStyleCleanPlan(style_resolution);

	if (plan.empty()) {
		c->ShowWarning(from_wx(_("No style conflicts can be cleaned automatically.")), from_wx(_("Clean styles")));
		return;
	}

	auto preview = to_wx(aegisub::ass_style_resolution::BuildStyleCleanPreview(plan));
	if (!confirm_copyable_action(this, _("Clean styles"), preview))
		return;

	aegisub::ass_style_resolution::ApplyStyleCleanPlan(plan);
	core.ass->Commit(from_wx(_("style clean")), AssFile::COMMIT_STYLES | AssFile::COMMIT_DIAG_FULL);
}

void DialogStyleManager::OnCurrentListMouseMove(wxMouseEvent &event) {
	int item = CurrentList->HitTest(event.GetPosition());
	if (item >= 0 && item < static_cast<int>(current_style_tooltips.size()) && !current_style_tooltips[item].empty())
		CurrentList->SetToolTip(to_wx(current_style_tooltips[item]));
	else
		CurrentList->SetToolTip(wxEmptyString);
	event.Skip();
}

void DialogStyleManager::UpdateButtons() {
	CatalogDelete->Enable(CatalogList->GetCount() > 1);

	// Get storage selection
	wxArrayInt sels;
	int n = StorageList->GetSelections(sels);

	bool const writable = Store.CanSave();
	StorageNew->Enable(writable);
	StorageEdit->Enable(writable && n == 1);
	StorageCopy->Enable(writable && n == 1);
	StorageDelete->Enable(writable && n > 0);
	MoveToLocal->Enable(n > 0);

	int firstStor = -1;
	int lastStor = -1;
	if (n) {
		firstStor = sels[0];
		lastStor = sels[n-1];
	}

	// Check if selection is continuous
	bool contStor = true;
	for (int i = 1; i < n; ++i) {
		if (sels[i] != sels[i-1]+1) {
			contStor = false;
			break;
		}
	}

	int itemsStor = StorageList->GetCount();
	StorageMoveUp->Enable(writable && contStor && firstStor > 0);
	StorageMoveTop->Enable(writable && contStor && firstStor > 0);
	StorageMoveDown->Enable(writable && contStor && lastStor != -1 && lastStor < itemsStor-1);
	StorageMoveBottom->Enable(writable && contStor && lastStor != -1 && lastStor < itemsStor-1);
	StorageSort->Enable(writable && itemsStor > 1);

	// Get current selection
	n = CurrentList->GetSelections(sels);

	CurrentEdit->Enable(n == 1);
	CurrentCopy->Enable(n == 1);
	CurrentDelete->Enable(n > 0);
	MoveToStorage->Enable(writable && n > 0);

	int firstCurr = -1;
	int lastCurr = -1;
	if (n) {
		firstCurr = sels[0];
		lastCurr = sels[n-1];
	}

	// Check if selection is continuous
	bool contCurr = true;
	for (int i = 1; i < n; ++i) {
		if (sels[i] != sels[i-1]+1) {
			contCurr = false;
			break;
		}
	}

	int itemsCurr = CurrentList->GetCount();
	CurrentMoveUp->Enable(contCurr && firstCurr > 0);
	CurrentMoveTop->Enable(contCurr && firstCurr > 0);
	CurrentMoveDown->Enable(contCurr && lastCurr != -1 && lastCurr < itemsCurr-1);
	CurrentMoveBottom->Enable(contCurr && lastCurr != -1 && lastCurr < itemsCurr-1);
	CurrentSort->Enable(itemsCurr > 1);

	auto clean_plan = aegisub::ass_style_resolution::BuildStyleCleanPlan(style_resolution);
	CurrentClean->Enable(!clean_plan.empty());
	CurrentClean->SetToolTip(clean_plan.empty()
		? _("No style conflicts can be cleaned automatically.")
		: to_wx(aegisub::ass_style_resolution::BuildStyleCleanPreview(clean_plan)));
}

struct cmp_name {
	template<typename T>
	bool operator()(T const& lft, T const& rgt) const { return lft->name < rgt->name; }
};

template<class Cont>
static bool do_move(Cont& styls, int type, int& first, int& last, bool storage, agi::Context *context) {
	auto begin = styls.begin();

	// Move up
	if (type == 0) {
		if (first == 0) return false;
		rotate(begin + first - 1, begin + first, begin + last + 1);
		first--;
		last--;
	}
	// Move to top
	else if (type == 1) {
		rotate(begin, begin + first, begin + last + 1);
		last = last - first;
		first = 0;
	}
	// Move down
	else if (type == 2) {
		if (static_cast<size_t>(last + 1) == styls.size()) return false;
		rotate(begin + first, begin + last + 1, begin + last + 2);
		first++;
		last++;
	}
	// Move to bottom
	else if (type == 3) {
		rotate(begin + first, begin + last + 1, styls.end());
		first = styls.size() - (last - first + 1);
		last = styls.size() - 1;
	}
	// Sort
	else if (type == 4) {
		if (std::is_sorted(styls.begin(), styls.end(), cmp_name())) return false;
		if (storage && !confirm_action(context, _("Sort styles"), _("Are you sure? This cannot be undone!"), agi::InteractionIcon::Warning))
			return false;

		sort(styls.begin(), styls.end(), cmp_name());

		first = 0;
		last = 0;
	}
	return true;
}

void DialogStyleManager::MoveStyles(bool storage, int type) {
	wxListBox *list = storage ? StorageList : CurrentList;

	// Get selection
	wxArrayInt sels;
	int n = list->GetSelections(sels);
	if (n == 0 && type != 4) return;

	int first = 0, last = 0;
	if (n) {
		first = sels.front();
		last = sels.back();
	}

	if (storage) {
		auto pending = Store;
		if (!do_move(pending, type, first, last, true, c)) return;
		if (!CommitStorage(pending)) return;
	}
	else {
		auto core = c->GetCore();
		if (!do_move(styleMap, type, first, last, false, c)) return;

		// Replace styles
		size_t curn = 0;
		for (auto it = core.ass->Styles.begin(); it != core.ass->Styles.end(); ++it) {
			auto new_style_at_pos = core.ass->Styles.iterator_to(*styleMap[curn]);
			EntryList<AssStyle>::node_algorithms::swap_nodes(it.pointed_node(), new_style_at_pos.pointed_node());
			if (++curn == styleMap.size()) break;
			it = new_style_at_pos;
		}

		core.ass->Commit(from_wx(_("style move")), AssFile::COMMIT_STYLES);
	}

	for (int i = 0 ; i < (int)list->GetCount(); ++i) {
		if (i < first || i > last)
			list->Deselect(i);
		else
			list->Select(i);
	}

	UpdateButtons();
}

void DialogStyleManager::OnKeyDown(wxKeyEvent &event) {
	wxWindow *focus = wxWindow::FindFocus();

	switch(event.GetKeyCode()) {
		case WXK_DELETE :
			if (focus == StorageList)
				OnStorageDelete();
			else if (focus == CurrentList)
				OnCurrentDelete();
			break;

		case 'C' :
		case 'c' :
			if (event.CmdDown()) {
				if (focus == StorageList)
					CopyToClipboard(StorageList, Store);
				else if (focus == CurrentList)
					CopyToClipboard(CurrentList, styleMap);
			}
			break;

		case 'V' :
		case 'v' :
			if (event.CmdDown()) {
				if (focus == StorageList)
					PasteToStorage();
				else if (focus == CurrentList)
					PasteToCurrent();
			}
			break;
		default:
			event.Skip();
			break;
	}
}
}

void ShowStyleManagerDialog(agi::Context *c) {
	auto const open_started = std::chrono::steady_clock::now();
	perf_trace::TraceWindowOpenBegin("style_manager");
	try {
		c->GetUI().dialog->Show<DialogStyleManager>(c);
		auto const duration_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - open_started).count();
		perf_trace::TraceWindowOpenEnd("style_manager", duration_ms, true);
	}
	catch (...) {
		auto const duration_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - open_started).count();
		perf_trace::TraceWindowOpenEnd("style_manager", duration_ms, false);
		throw;
	}
}
