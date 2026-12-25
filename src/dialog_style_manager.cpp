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

#include "theme/wx_theme_helpers.h"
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
#include "subs_controller.h"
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
#include <wx/grid.h>
#include <wx/wupdlock.h>
#include <wx/ownerdrw.h>
#include <wx/renderer.h>
#include <wx/settings.h>
#include <wx/combobox.h>
#include <wx/choice.h>
#include <wx/menu.h>
#include <wx/stattext.h>
#include <wx/msgdlg.h>
#include <wx/dcclient.h>
#include <numeric>
#include <utility>
#include <set>
#include "ass_compat.h"
#include <wx/filename.h>
#include <wx/intl.h>
#include <wx/listbox.h>
#include <wx/listctrl.h>
#include <wx/radiobut.h>
#include <wx/scrolwin.h>
#include <wx/sizer.h>
#include <wx/spinctrl.h>
#include <wx/textctrl.h>
#include <wx/textdlg.h>
#include <wx/choicdlg.h> // Keep this last so wxUSE_CHOICEDLG is set.

namespace {
namespace sr = aegisub::ass_style_resolution;

wxString font_info(AssStyle const& row) {
	auto face = row.bold ? (row.italic ? _("Bold italic") : _("Bold")) : row.italic ? _("Italic") : _("Regular");
	return wxString::Format(wxS("%s · %s · %g"), to_wx(row.font), face, row.fontsize);
}

wxString display_name(AssStyle const& row) {
	return row.name.empty() ? _("(empty name)") : to_wx(row.name);
}

// Keep native list selection, type-ahead and accessible strings. The visual
// label can be shortened without losing the original list item text.
class StyleList final : public wxListBox {
	agi::signal::Connection theme_connection;
	struct Row {
		wxString name, reason, number;
		bool conflict;
		[[nodiscard]] wxString Label() const { return reason.empty() ? name : name + wxS(" · ") + reason; }
	};
	std::vector<Row> rows;
#if defined(__WXMSW__) && wxUSE_OWNER_DRAWN
	class Item final : public wxOwnerDrawn {
		StyleList& list;
		size_t index;
	public:
		Item(StyleList& list, size_t index) : list(list), index(index) { SetOwnerDrawn(); }
		[[nodiscard]] wxString GetName() const override { return list.GetString(index); }
		bool OnDrawItem(wxDC& dc, wxRect const& rect, wxODAction, wxODStatus state) override {
			bool selected = state & wxODSelected;
			dc.SetPen(*wxTRANSPARENT_PEN);
			dc.SetBrush(wxBrush(selected ? to_wx(aegisub::theme::Themes().Current().ui.selection_bg) : list.GetBackgroundColour()));
			dc.DrawRectangle(rect);
			list.LayoutRow(dc, rect, index, selected, true);
			if (state & wxODHasFocus) wxRendererNative::Get().DrawFocusRect(&list, dc, rect);
			return true;
		}
	};
	wxOwnerDrawn *CreateLboxItem(size_t n) override { return new Item(*this, n); }

	bool LayoutRow(wxDC& dc, wxRect rect, size_t index, bool selected, bool draw) const {
		auto const& row = rows.at(index);
		auto fg = selected ? to_wx(aegisub::theme::Themes().Current().ui.selection_fg) : GetForegroundColour();
		auto subtle = selected ? fg : to_wx(aegisub::theme::Themes().Current().ui.disabled_fg);
		auto warning = selected ? fg : row.conflict ? to_wx(aegisub::theme::Themes().Current().ui.warning) : subtle;
		int gap = FromDIP(5);
		rect.Deflate(gap, 0);
		dc.SetBackgroundMode(wxTRANSPARENT);
		dc.SetFont(GetFont().Smaller());
		auto show = [&](wxString const& text, wxColour const& colour, int x) {
			if (!draw) return;
			dc.SetTextForeground(colour);
			dc.DrawText(text, x, rect.y + (rect.height - dc.GetCharHeight()) / 2);
		};
		int right = rect.x + rect.width;
		show(row.number, subtle, right - dc.GetTextExtent(row.number).x);
		right -= dc.GetTextExtent(rows.back().number).x;
		if (!row.reason.empty()) {
			auto marker = row.conflict ? wxS("⚠") : wxS("ⓘ");
			right -= gap + dc.GetTextExtent(marker).x;
			show(marker, warning, right);
		}
		int left = rect.x;
		int available = std::max(1, right - gap - left);
		auto reason = wxControl::Ellipsize(row.reason, dc, wxELLIPSIZE_END, std::max(1, available / 2));
		if (!reason.empty()) available -= dc.GetTextExtent(reason).x + gap;
		dc.SetFont(GetFont());
		auto name = wxControl::Ellipsize(row.name, dc, wxELLIPSIZE_END, std::max(1, available));
		show(name, fg, left);
		if (!reason.empty()) {
			left += dc.GetTextExtent(name).x + gap;
			dc.SetFont(GetFont().Smaller());
			show(reason, warning, left);
		}
		return name != row.name || reason != row.reason;
	}
#endif
public:
	explicit StyleList(wxWindow *parent)
	: wxListBox(parent, -1, wxDefaultPosition, parent->FromDIP(wxSize(240, 250)), 0, nullptr, wxLB_EXTENDED
#if defined(__WXMSW__) && wxUSE_OWNER_DRAWN
		| wxLB_OWNERDRAW
#endif
	) { theme_connection = aegisub::theme::Themes().Subscribe(aegisub::theme::Domain::Ui, [this] { Refresh(); }); }
	void ResetRows() {
		Clear();
		rows.clear();
	}
	void AddRow(wxString name, wxString reason, int position, bool conflict = false) {
		auto const& row = rows.emplace_back(std::move(name), std::move(reason), wxString::Format(wxS("#%d"), position + 1), conflict);
		Append(row.Label() + wxS("  ") + row.number);
	}
	wxString Overflow(int index) {
		if (index < 0) return {};
#if defined(__WXMSW__) && wxUSE_OWNER_DRAWN
		wxClientDC dc(this);
		bool clipped = LayoutRow(dc, GetClientRect(), index, false, false);
#else
		bool clipped = GetTextExtent(GetString(index)).x > GetClientSize().x - FromDIP(8);
#endif
		return clipped ? rows.at(index).Label() : wxString();
	}
};

class DialogStyleManager final : public wxDialog {
	agi::Context *c; ///< Project context
	std::unique_ptr<PersistLocation> persist;

	agi::signal::Connection commit_connection;

	/// Styles in the current subtitle file
	std::vector<AssStyle*> styleMap;
	aegisub::ass_style_resolution::StyleResolutionGraph style_resolution;
	std::vector<int> visible;
	wxStaticText *feedback;
	wxButton *details_button, *locate, *show_all;
	bool filter = false;
	void SetFilter(bool enabled);
	void ShowListMenu(StyleList *list, wxPoint position);
	bool catalog_active = false;
	unsigned revision = 0;
	void RefreshRows();
	void ShowReferences();
	void SelectRows(std::vector<AssStyle *> const& selected);
	struct SourceRow { int number; AssStyle const *style; };
	void Transfer(std::vector<SourceRow> const& sources, bool storage, wxString const& source);
	bool ReviewRepair(AssFile const& base, std::vector<int> const& retained, wxString const& action, bool deleting);
	bool ReviewMove(AssFile& candidate, std::vector<int> const& origins);
	void ApplyCandidate(AssFile& candidate, wxString const& action);
	void InspectLine(wxWindow *parent, unsigned version, int number) const;

	/// Style storage manager
	AssStyleStorage Store;

	wxComboBox *CatalogList;
	StyleList *StorageList;
	StyleList *CurrentList;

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
	void UpdateFeedbackTooltip();
	[[nodiscard]] wxString RowReason(size_t index) const;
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
	bool CommitStorage(AssStyleStorage& pending, DialogStyleEditor *editor = nullptr);
	bool ReloadCatalog();
	std::string RequestCatalogName(wxWindow *parent);
	bool SaveNewCatalog(AssStyleStorage& pending, std::string const& name);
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
	void OnListFocus(wxFocusEvent& event);

	void OnStorageCopy();
	void OnStorageDelete();
	void OnStorageEdit();
	void OnStorageNew();

	void OnKeyDown(wxKeyEvent &event);
	void Paste(bool storage);

	template<class T>
	void CopyToClipboard(wxListBox *list, T const& v);

public:
	DialogStyleManager(agi::Context *context);
	~DialogStyleManager() override;
};

wxBitmapButton *add_bitmap_button(wxWindow *parent, wxSizer *sizer, std::function<wxBitmapBundle()> img, wxString const& tooltip) {
	wxBitmapButton *btn = new wxBitmapButton(parent, -1, wxNullBitmap);
	aegisub::theme::BindButtonIcon(btn, std::move(img));
	btn->SetToolTip(tooltip);
	btn->SetName(tooltip);
	sizer->Add(btn, wxSizerFlags().Expand());
	return btn;
}

wxSizer *make_move_buttons(wxWindow *parent, wxButton **up, wxButton **down, wxButton **top, wxButton **bottom, wxButton **sort) {
	wxSizer *sizer = new wxBoxSizer(wxVERTICAL);
	sizer->AddStretchSpacer(1);

	*up     = add_bitmap_button(parent, sizer, [] { return CMD_ICON_BUNDLE_GET(arrow_up, wxLayout_Default); }, _("Move style up"));
	*down   = add_bitmap_button(parent, sizer, [] { return CMD_ICON_BUNDLE_GET(arrow_down, wxLayout_Default); }, _("Move style down"));
	*top    = add_bitmap_button(parent, sizer, [] { return CMD_ICON_BUNDLE_GET(arrow_up_stop, wxLayout_Default); }, _("Move style to top"));
	*bottom = add_bitmap_button(parent, sizer, [] { return CMD_ICON_BUNDLE_GET(arrow_down_stop, wxLayout_Default); }, _("Move style to bottom"));
	*sort   = add_bitmap_button(parent, sizer, [] { return CMD_ICON_BUNDLE_GET(arrow_sort, wxLayout_Default); }, _("Sort styles alphabetically"));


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

bool confirm_action(agi::Context *context, wxString const& title, wxString const& message, agi::InteractionIcon icon = agi::InteractionIcon::Question) {
	return context->RequestInteraction({
		from_wx(title),
		from_wx(message),
		agi::InteractionButtons::YesNo,
		icon
	}) == agi::InteractionResult::Yes;
}

wxString reference_label(sr::ReferenceGroup const& group);

wxStaticText *section(wxWindow *parent, wxSizer *layout, wxString const& label) {
	auto *heading = new wxStaticText(parent, -1, label, wxDefaultPosition, wxDefaultSize, wxST_ELLIPSIZE_END | wxST_NO_AUTORESIZE);
	heading->SetFont(heading->GetFont().Bold());
	heading->SetMinSize(wxSize(1, heading->GetCharHeight() + parent->FromDIP(4)));
	layout->Add(heading, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, parent->FromDIP(7));
	return heading;
}

// Keep short tables readable at the initial size. Long names remain accessible
// by horizontal scrolling instead of being cut off in fixed-width columns.
class ReviewTable final : public wxListCtrl {
public:
	ReviewTable(wxWindow *parent, wxSizer *layout, int height, std::initializer_list<wxString> columns, int proportion = 1)
	: wxListCtrl(parent, -1, wxDefaultPosition, parent->FromDIP(wxSize(740, height)), wxLC_REPORT | wxLC_SINGLE_SEL) {
		for (auto const& title : columns) AppendColumn(title);
		layout->Add(this, proportion, wxEXPAND | wxALL, parent->FromDIP(6));
	}
	long Add(std::initializer_list<wxString> values) {
		auto row = InsertItem(GetItemCount(), *values.begin());
		int col = 0;
		for (auto const& value : values) {
			if (col) SetItem(row, col, value);
			++col;
		}
		return row;
	}
	void FitColumns() {
		int left = GetClientSize().x - FromDIP(6);
		for (int col = 0; col < GetColumnCount(); ++col) {
			wxListItem header;
			header.SetMask(wxLIST_MASK_TEXT);
			GetColumn(col, header);
			SetColumnWidth(col, wxLIST_AUTOSIZE);
			int width = std::max(GetColumnWidth(col), GetTextExtent(header.GetText()).x + FromDIP(24));
			SetColumnWidth(col, width);
			left -= width;
		}
		if (left > 0) {
			for (int col = 0; col < GetColumnCount(); ++col)
				SetColumnWidth(col, GetColumnWidth(col) + left / GetColumnCount());
		}
	}
};

class ImpactTable {
	agi::signal::Connection theme_connection;
	void ApplyTheme() {
		auto const& ui = aegisub::theme::Themes().Current().ui;
		table->SetDefaultCellBackgroundColour(to_wx(ui.window));
		table->SetDefaultCellTextColour(to_wx(ui.text));
		table->SetLabelBackgroundColour(to_wx(ui.surface));
		table->SetLabelTextColour(to_wx(ui.text));
		table->SetGridLineColour(to_wx(ui.border));
		for (int row = 0; row < table->GetNumberRows(); ++row) {
			for (int col : {3, 4}) {
				if (table->GetCellValue(row, col) == table->GetCellValue(row, col - 2)) continue;
				table->SetCellBackgroundColour(row, col, to_wx(ui.warning_bg));
				table->SetCellTextColour(row, col, to_wx(ui.warning_fg));
			}
		}
		table->ForceRefresh();
	}
	wxGrid *table;
	wxStaticText *page_label;
	wxButton *go;
	wxSpinCtrl *page;
	wxChoice *lines;
	size_t first = 0;
	std::vector<sr::ReferenceGroup> groups;

	void ShowPage(int row, int number) {
		if (row < 0 || std::cmp_greater_equal(row, groups.size())) return;
		auto const& all = groups[row].lines;
		page_label->Show(all.size() > 20);
		page->Show(all.size() > 20);
		page->SetRange(1, static_cast<int>((all.size() + 19) / 20));
		page->SetValue(std::clamp(number, 1, page->GetMax()));
		lines->Clear();
		first = (page->GetValue() - 1) * 20;
		for (size_t i = first; i < std::min(first + 20, all.size()); ++i)
			lines->Append(wxString::Format(_("Line %d"), all[i]));
		lines->SetSelection(0);
		table->GetParent()->Layout();
	}
public:
	ImpactTable(wxDialog *parent, wxSizer *sizer, std::function<void(int)> const& inspect) {
		table = new wxGrid(parent, -1, wxDefaultPosition, parent->FromDIP(wxSize(740, 146)));
		table->CreateGrid(0, 5);
		theme_connection = aegisub::theme::Themes().Subscribe(aegisub::theme::Domain::Ui, [this] { ApplyTheme(); });
		ApplyTheme();
		table->EnableEditing(false);
		// Treat the read-only preview as one tab stop. Arrow keys navigate its cells.
		table->Bind(wxEVT_GRID_TABBING, [this](wxGridEvent& e) {
			table->Navigate(e.ShiftDown() ? wxNavigationKeyEvent::IsBackward : wxNavigationKeyEvent::IsForward);
		});
		table->HideRowLabels();
		table->SetDefaultCellOverflow(false);
		table->SetDefaultCellAlignment(wxALIGN_LEFT, wxALIGN_CENTRE);
		table->SetName(_("References"));
		sizer->Add(table, 1, wxEXPAND | wxALL, parent->FromDIP(6));
		auto *navigation = new wxBoxSizer(wxHORIZONTAL);
		page_label = new wxStaticText(parent, -1, _("Page"));
		page = new wxSpinCtrl(parent, -1, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxSP_ARROW_KEYS | wxTE_PROCESS_ENTER);
		lines = new wxChoice(parent, -1);
		lines->SetName(_("References"));
		go = new wxButton(parent, -1, _("View original text"));
		navigation->Add(page_label, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 5);
		navigation->Add(page);
		navigation->Add(lines, 1, wxLEFT | wxRIGHT | wxEXPAND, 5);
		navigation->Add(go);
		sizer->Add(navigation, 0, wxEXPAND | wxALL, 5);
		table->Bind(wxEVT_GRID_SELECT_CELL, [this](wxGridEvent& e) {
			if (e.GetRow() != table->GetGridCursorRow()) ShowPage(e.GetRow(), 1);
			e.Skip();
		});
		page->Bind(wxEVT_SPINCTRL, [this](wxSpinEvent&) { ShowPage(table->GetGridCursorRow(), page->GetValue()); });
		page->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&) { ShowPage(table->GetGridCursorRow(), page->GetValue()); });
		go->Bind(wxEVT_BUTTON, [this, inspect](wxCommandEvent&) {
			int row = table->GetGridCursorRow();
			if (row < 0 || lines->GetSelection() == wxNOT_FOUND) return;
			inspect(groups.at(row).lines.at(first + lines->GetSelection()));
		});
	}

	void Update(std::vector<sr::ReferenceGroup> changes, sr::StyleResolutionGraph const& before,
		sr::StyleResolutionGraph const& after, std::vector<int> const& origins, std::set<int> const& replaced = {}) {
		wxGridUpdateLocker update(table);
		groups = std::move(changes);
		if (table->GetNumberRows() > 0) table->DeleteRows(0, table->GetNumberRows());
		table->Show(!groups.empty());
		go->Show(!groups.empty());
		lines->Show(!groups.empty());
		if (groups.empty()) {
			page_label->Hide();
			page->Hide();
			return;
		}
		bool split = std::ranges::any_of(groups, [](auto const& g) { return g.before.libass != g.before.xy || g.after.libass != g.after.xy; });
		table->SetColLabelSize(table->GetCharHeight() * (split ? 2 : 1) + table->FromDIP(8));
		table->SetColLabelValue(0, _("References"));
		for (int col : {1, 3}) {
			auto title = col == 1 ? _("Current style") : _("After");
			table->SetColLabelValue(col, split ? title + wxS("\nlibass") : title);
			table->SetColLabelValue(col + 1, title + wxS("\nxy-VSFilter"));
		}
		std::map<int, wxString> names;
		for (auto const& row : after.styles) names.emplace(origins.at(row.index), display_name(*row.style));
		auto label = [&](sr::Target target, bool proposed) {
			auto result = to_wx(sr::DescribeTarget(target, static_cast<int>(before.styles.size())));
			if (target.row >= 0) {
				auto name = proposed ? names.at(target.row) : display_name(*before.styles.at(target.row).style);
				result += (target.reason == sr::Reason::Direct ? wxS(" ") : wxS("\n")) + name;
			}
			return result;
		};
		table->AppendRows(static_cast<int>(groups.size()));
		for (int i = 0; i < table->GetNumberRows(); ++i) {
			auto const& group = groups[i];
			table->SetCellValue(i, 0, reference_label(group));
			auto compare = [&](int col, sr::Target from, sr::Target to) {
				auto old = label(from, false);
				auto next = label(to, true);
				table->SetCellValue(i, col, old);
				if (from == to && replaced.contains(to.row)) next += wxS("\n") + _("Style properties changed");
				if (old != next) {
					table->SetCellFont(i, col + 2, table->GetDefaultCellFont().Bold());
				}
				table->SetCellValue(i, col + 2, next);
			};
			compare(1, group.before.libass, group.after.libass);
			if (split) compare(2, group.before.xy, group.after.xy);
		}
		ApplyTheme();
		table->ShowCol(2);
		table->ShowCol(4);
		table->AutoSizeColumns(false);
		if (!split) {
			table->HideCol(2);
			table->HideCol(4);
		}
		int spare = table->GetClientSize().x - table->FromDIP(24);
		for (int col = 0; col < 5; ++col) spare -= table->GetColSize(col);
		if (spare > 0) {
			for (int col = 0; col < 5; ++col)
				if (table->IsColShown(col)) table->SetColSize(col, table->GetColSize(col) + spare / (split ? 5 : 3));
		}
		table->AutoSizeRows(false);
		table->SetGridCursor(0, 0);
		table->Scroll(0, 0);
		ShowPage(0, 1);
	}
};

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

// Cancel keeps the safe keyboard default, and focus must follow it: wx's standard button
// factory leaves the affirmative button focused, so merely opening a confirmation would let
// Enter approve the pending change. A focused button handles Enter even when it is not the
// default, so only moving the default is not enough.
void FocusCancelOnOpen(wxDialog& dialog) {
	auto *cancel = static_cast<wxButton *>(dialog.FindWindow(wxID_CANCEL));
	cancel->SetDefault();
	dialog.Bind(wxEVT_INIT_DIALOG, [cancel](wxInitDialogEvent& event) {
		cancel->SetFocus();
		event.Skip();
	});
}

DialogStyleManager::DialogStyleManager(agi::Context *context)
: wxDialog(context->GetUI().parent, -1, _("Styles Manager"), wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
, c(context)
, commit_connection(context->GetCore().ass->AddCommitListener(&DialogStyleManager::LoadCurrentStyles, this))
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
	SetIcon(GETICON(style_toolbutton));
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
	StorageList = new StyleList(this);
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
	CurrentList = new StyleList(this);
	CurrentListSizer->Add(CurrentList,1,wxEXPAND | wxRIGHT,0);
	CurrentListSizer->Add(make_move_buttons(this, &CurrentMoveUp, &CurrentMoveDown, &CurrentMoveTop, &CurrentMoveBottom, &CurrentSort), wxSizerFlags().Expand());

	auto *CurrentBox = new wxStaticBoxSizer(wxVERTICAL, this, _("Current script"));
	CurrentBox->Add(CurrentListSizer,1,wxEXPAND | wxBOTTOM,5);
	CurrentBox->Add(MoveImportSizer,0,wxEXPAND | wxBOTTOM,5);
	CurrentBox->Add(CurrentButtons,0,wxEXPAND | wxBOTTOM,0);

	// Buttons
	wxStdDialogButtonSizer *buttonSizer = CreateStdDialogButtonSizer(wxCANCEL | wxHELP);
	buttonSizer->GetCancelButton()->SetLabel(_("Close"));
	buttonSizer->GetHelpButton()->SetLabel(_("&Help"));
	Bind(wxEVT_BUTTON, bind(&HelpButton::OpenPage, "Styles Manager"), wxID_HELP);

	// General layout
	wxSizer *StylesSizer = new wxBoxSizer(wxHORIZONTAL);
	StylesSizer->Add(StorageBox, 1, wxEXPAND);
	StylesSizer->AddSpacer(FromDIP(5));
	StylesSizer->Add(CurrentBox, 1, wxEXPAND);
	wxSizer *MainSizer = new wxBoxSizer(wxVERTICAL);
	MainSizer->Add(CatalogBox,0,wxEXPAND | wxLEFT | wxRIGHT | wxTOP,5);
	MainSizer->Add(StylesSizer,1,wxEXPAND | wxALL,5);
	details_button = new wxButton(this, -1, _("Details"));
	locate = new wxButton(this, -1, _("Locate effective definition"));
	show_all = new wxButton(this, -1, _("Show all"));
	feedback = new wxStaticText(this, -1, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxST_NO_AUTORESIZE | wxST_ELLIPSIZE_END);
	feedback->SetMinSize(wxSize(FromDIP(32), feedback->GetCharHeight()));
	feedback->Bind(wxEVT_SIZE, [this](wxSizeEvent& event) {
		UpdateFeedbackTooltip();
		event.Skip();
	});
	auto *footer = new wxBoxSizer(wxHORIZONTAL);
	footer->Add(feedback, 1, wxALIGN_CENTER_VERTICAL | wxLEFT | wxRIGHT, 5);
	for (auto *item : {locate, show_all, details_button}) {
		footer->Add(item, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(8));
		item->Show(item == details_button);
	}
	footer->Add(buttonSizer, 0, wxALIGN_CENTER_VERTICAL);
	MainSizer->Add(footer,0,wxBOTTOM | wxEXPAND,5);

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
		if (auto *line = c->GetCore().selectionController->GetActiveLine()) {
			if (auto *target = style_resolution.Editable(line->Style.get()))
				CurrentList->SetSelection(std::ranges::find(styleMap, target) - styleMap.begin());
		}
		UpdateButtons();
	});

	//Set key handlers for lists
	observe_phase("bind_events", [&] {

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
		for (auto *list : {CurrentList, StorageList}) {
			list->Bind(wxEVT_MOTION, &DialogStyleManager::OnCurrentListMouseMove, this);
			list->Bind(wxEVT_LEAVE_WINDOW, [list](wxMouseEvent& e) { list->UnsetToolTip(); e.Skip(); });
			list->Bind(wxEVT_MOUSEWHEEL, [list](wxMouseEvent& e) { list->UnsetToolTip(); e.Skip(); });
			list->Bind(wxEVT_SET_FOCUS, &DialogStyleManager::OnListFocus, this);
			list->Bind(wxEVT_SIZE, [list](wxSizeEvent& e) {
				list->UnsetToolTip();
				list->Refresh();
				e.Skip();
			});
			list->Bind(wxEVT_RIGHT_DOWN, [list](wxMouseEvent& e) {
				int i = list->HitTest(e.GetPosition());
				if (i < 0 || !list->IsSelected(i)) e.Skip();
			});
			list->Bind(wxEVT_CONTEXT_MENU, [this, list](wxContextMenuEvent& e) { ShowListMenu(list, e.GetPosition()); });
		}
		show_all->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { SetFilter(false); });
		details_button->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { ShowReferences(); });
		locate->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
			int i = get_single_sel(CurrentList);
			if (i >= 0) SelectRows({style_resolution.styles[style_resolution.styles[visible[i]].group_winner].style});
		});

		MoveToLocal->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { OnCopyToCurrent(); });
		MoveToStorage->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) { OnCopyToStorage(); });
	});

	CatalogList->Bind(wxEVT_COMBOBOX, [=](wxCommandEvent&) { OnChangeCatalog(); });

	StorageList->Bind(wxEVT_LISTBOX, [this](wxCommandEvent&) { catalog_active = true; UpdateButtons(); });
	StorageList->Bind(wxEVT_LISTBOX_DCLICK, [=](wxCommandEvent&) { OnStorageEdit(); });

	CurrentList->Bind(wxEVT_LISTBOX, [this](wxCommandEvent&) { catalog_active = false; UpdateButtons(); });
	CurrentList->Bind(wxEVT_LISTBOX_DCLICK, [=](wxCommandEvent&) { OnCurrentEdit(); });
}

DialogStyleManager::~DialogStyleManager() {
	// Native focus can move to a list while wx destroys its sibling controls.
	for (auto *list : {CurrentList, StorageList})
		list->Unbind(wxEVT_SET_FOCUS, &DialogStyleManager::OnListFocus, this);
}

void DialogStyleManager::OnListFocus(wxFocusEvent& event) {
	catalog_active = event.GetEventObject() == StorageList;
	UpdateButtons();
	event.Skip();
}

void DialogStyleManager::SetFilter(bool enabled) {
	filter = enabled;
	RefreshRows();
	CurrentList->SetFocus();
	UpdateButtons();
}

void DialogStyleManager::ShowListMenu(StyleList *list, wxPoint position) {
	bool storage = list == StorageList;
	list->SetFocus();
	if (position != wxDefaultPosition) {
		int i = list->HitTest(list->ScreenToClient(position));
		if (i >= 0 && !list->IsSelected(i)) {
			list->DeselectAll();
			list->SetSelection(i);
		}
	}
	catalog_active = storage;
	UpdateButtons();
	wxMenu menu;
	auto add = [&](wxString const& label, bool enabled, auto callback) {
		auto *item = menu.Append(wxID_ANY, label);
		item->Enable(enabled);
		menu.Bind(wxEVT_MENU, [callback](wxCommandEvent&) { callback(); }, item->GetId());
	};
	auto command = [&](wxButton *button) {
		auto label = button->GetLabelText();
		add(label.empty() ? button->GetName() : label, button->IsEnabled(), [button] {
			wxCommandEvent click(wxEVT_BUTTON, button->GetId());
			button->GetEventHandler()->ProcessEvent(click);
		});
	};
	command(storage ? StorageNew : CurrentNew);
	command(storage ? StorageEdit : CurrentEdit);
	command(storage ? StorageCopy : CurrentCopy);
	command(storage ? StorageDelete : CurrentDelete);
	menu.AppendSeparator();
	command(storage ? MoveToLocal : MoveToStorage);
	wxArrayInt selection;
	add(_("Copy to clipboard"), list->GetSelections(selection) > 0, [this, storage] {
		if (storage) CopyToClipboard(StorageList, Store);
		else CopyToClipboard(CurrentList, styleMap);
	});
	add(_("Paste"), !storage || Store.CanSave(), [this, storage] { Paste(storage); });
	if (!storage) add(_("Import from script..."), true, [this] { OnCurrentImport(); });
	if (!storage) {
		menu.AppendSeparator();
		add(_("Details"), details_button->IsEnabled(), [this] { ShowReferences(); });
		add(_("Locate effective definition"), locate->IsShown(), [this] {
			int i = get_single_sel(CurrentList);
			if (i >= 0) SelectRows({style_resolution.styles[style_resolution.styles[visible[i]].group_winner].style});
		});
		add(_("Review conflicts"), CurrentClean->IsEnabled(), [this] { OnCurrentClean(); });
		auto *only = menu.AppendCheckItem(wxID_ANY, _("Issues only"));
		only->Check(filter);
		only->Enable(filter || CurrentClean->IsEnabled());
		menu.Bind(wxEVT_MENU, [this](wxCommandEvent& e) { SetFilter(e.IsChecked()); }, only->GetId());
	}
	menu.AppendSeparator();
	command(storage ? StorageMoveUp : CurrentMoveUp);
	command(storage ? StorageMoveDown : CurrentMoveDown);
	command(storage ? StorageMoveTop : CurrentMoveTop);
	command(storage ? StorageMoveBottom : CurrentMoveBottom);
	command(storage ? StorageSort : CurrentSort);
	list->PopupMenu(&menu);
}

wxString DialogStyleManager::RowReason(size_t index) const {
	auto const& row = style_resolution.styles[visible[index]];
	if (row.shadowed) return wxString::Format(_("Shadowed by #%d"), row.group_winner + 1);
	for (auto const& other : style_resolution.styles)
		if (other.shadowed && other.group_winner == row.index)
			return wxString::Format(_("Effective - overrides #%d"), other.index + 1);
	if (row.has_default_case_confusion) return _("Named resets only");
	if (row.has_compatibility_prefix) return wxString::Format(_("Selectable as %s"), to_wx(row.definition_key));
	return {};
}

void DialogStyleManager::SelectRows(std::vector<AssStyle *> const& selected) {
	CurrentList->DeselectAll();
	for (size_t i = 0; i < styleMap.size(); ++i)
		if (std::ranges::find(selected, styleMap[i]) != selected.end()) CurrentList->SetSelection(i);
	CurrentList->SetFocus();
	UpdateButtons();
}

void DialogStyleManager::RefreshRows() {
	std::vector<AssStyle *> keep;
	wxArrayInt selected;
	CurrentList->GetSelections(selected);
	for (int i : selected) keep.push_back(styleMap[i]);
	CurrentList->ResetRows();
	styleMap.clear();
	visible.clear();
	for (auto const& row : style_resolution.styles) {
		if (filter && sr::BuildStyleIssueTooltip(style_resolution, row.index).empty()) continue;
		visible.push_back(row.index);
		styleMap.push_back(row.style);
		CurrentList->AddRow(display_name(*row.style), RowReason(visible.size() - 1), row.index,
			row.shadowed || std::ranges::any_of(style_resolution.styles, [&](auto const& other) { return other.shadowed && other.group_winner == row.index; }));
		if (std::ranges::find(keep, row.style) != keep.end()) CurrentList->SetSelection(visible.size() - 1);
	}
}

void DialogStyleManager::LoadCurrentStyles(int type) {
	++revision;
	bool reload = type == AssFile::COMMIT_NEW || (type & AssFile::COMMIT_STYLES);
	if (!reload && !(type & (AssFile::COMMIT_ORDER | AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_META | AssFile::COMMIT_DIAG_TEXT))) return;
	auto core = c->GetCore();
	style_resolution = sr::BuildStyleResolutionGraph(*core.ass);
	if (reload) {
		if (type == AssFile::COMMIT_NEW) CurrentList->DeselectAll();
		RefreshRows();
	}
	UpdateButtons();
}

bool DialogStyleManager::CommitStorage(AssStyleStorage& pending, DialogStyleEditor *editor) {
	auto *parent = editor ? static_cast<wxWindow *>(editor) : this;
	for (;;) {
		try {
			pending.Save();
			break;
		}
		catch (AssStyleStorage::Conflict const& err) {
			wxMessageDialog dialog(parent,
				_("This storage changed on disk or could not be verified. Reloading will discard your pending changes.") + wxS("\n\n") + to_wx(err.GetMessage()),
				_("Style storage conflict"), wxYES_NO | wxCANCEL | wxICON_WARNING);
			dialog.SetYesNoCancelLabels(_("Save as new storage..."), _("Reload and discard changes"), _("Cancel"));
			auto choice = dialog.ShowModal();
			if (choice == wxID_NO) {
				if (ReloadCatalog() && editor) editor->EndModal(wxID_CANCEL);
				return false;
			}
			if (choice != wxID_YES) return false;
			auto name = RequestCatalogName(parent);
			if (name.empty() || !SaveNewCatalog(pending, name)) return false;
			break;
		}
		catch (agi::Exception const& err) {
			c->ShowError(err.GetMessage(), from_wx(_("Could not save style storage")));
			if (editor || !confirm_action(c, _("Style storage"), _("Retry saving these changes?"))) return false;
		}
	}
	// The editor borrows rows across Apply clicks. Keep its updated baseline and rows together.
	Store = editor ? AssStyleStorage(pending) : std::move(pending);
	RefreshStorage();
	return true;
}

void DialogStyleManager::RefreshStorage() {
	StorageList->ResetRows();
	for (size_t i = 0; i < Store.size(); ++i)
		StorageList->AddRow(display_name(*Store[i]), {}, i);

	UpdateButtons();
}

bool DialogStyleManager::ReloadCatalog() {
	auto catalog = from_wx(CatalogList->GetStringSelection());
	try {
		Store.LoadCatalog(catalog);
	}
	catch (agi::Exception const& err) {
		c->ShowError(err.GetMessage(), from_wx(_("Could not load style storage")));
		return false;
	}
	c->GetCore().ass->Properties.style_storage = catalog;
	RefreshStorage();
	if (Store.IsPartial())
		c->ShowWarning(from_wx(_("Some lines could not be loaded. This storage is read-only to protect the original file.")), from_wx(_("Style storage")));
	return true;
}

void DialogStyleManager::OnChangeCatalog() {
	if (ReloadCatalog()) return;
	Store = AssStyleStorage{};
	RefreshStorage();
}

bool DialogStyleManager::SaveNewCatalog(AssStyleStorage& pending, std::string const& name) {
	try {
		pending.SaveNew(AssStyleStorage::GetCatalogPath(name));
	}
	catch (AssStyleStorage::Conflict const&) {
		c->ShowError(from_wx(_("A catalog with that name already exists.")), from_wx(_("Catalog name conflict")));
		return false;
	}
	catch (agi::Exception const& err) {
		c->ShowError(err.GetMessage(), from_wx(_("Could not save style storage")));
		return false;
	}
	CatalogList->Append(to_wx(name));
	CatalogList->SetStringSelection(to_wx(name));
	c->GetCore().ass->Properties.style_storage = name;
	return true;
}

void DialogStyleManager::CreateCatalog(std::string const& name, bool with_default) {
	AssStyleStorage pending;
	if (with_default) pending.push_back(std::make_unique<AssStyle>());
	if (!SaveNewCatalog(pending, name)) return;
	Store = std::move(pending);
	RefreshStorage();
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

std::string DialogStyleManager::RequestCatalogName(wxWindow *parent) {
	wxString name = wxGetTextFromUser(_("New storage name:"), _("New catalog entry"), wxEmptyString, parent);
	if (!name) return {};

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
		return {};
	}

	// Warn about bad characters
	if (badchars_removed) {
		c->ShowWarning(
			from_wx(fmt_tl("The specified catalog name contains one or more illegal characters. They have been replaced with underscores instead.\nThe catalog has been renamed to \"%s\".", name)),
			from_wx(_("Invalid characters")));
	}

	return from_wx(name);
}

void DialogStyleManager::OnCatalogNew() {
	auto name = RequestCatalogName(this);
	if (!name.empty()) CreateCatalog(name, false);
}

void DialogStyleManager::OnCatalogDelete() {
	if (CatalogList->GetCount() <= 1) return;
	auto message = fmt_tl("Are you sure you want to delete the storage \"%s\" from the catalog?", CatalogList->GetStringSelection());
	while (Store.CanSave() && confirm_action(c, _("Confirm delete"), message, agi::InteractionIcon::Warning)) {
		try {
			Store.RemoveCatalog();
		}
		catch (AssStyleStorage::Conflict const&) {
			if (!confirm_action(c, _("Style storage conflict"), _("This storage changed on disk or could not be verified. Reload it before confirming deletion again?")) || !ReloadCatalog()) return;
			continue;
		}
		catch (agi::Exception const& err) {
			c->ShowError(err.GetMessage(), from_wx(_("Could not delete style storage")));
			return;
		}
		CatalogList->Delete(CatalogList->GetSelection());
		CatalogList->SetSelection(0);
		OnChangeCatalog();
		return;
	}
}

void DialogStyleManager::OnCopyToStorage() {
	wxArrayInt selected;
	CurrentList->GetSelections(selected);
	std::vector<SourceRow> rows;
	for (int i : selected) rows.push_back({.number = visible[i] + 1, .style = styleMap[i]});
	Transfer(rows, true, _("Current script"));
}

void DialogStyleManager::OnCopyToCurrent() {
	wxArrayInt selected;
	StorageList->GetSelections(selected);
	std::vector<SourceRow> rows;
	for (int i : selected) rows.push_back({.number = i + 1, .style = Store[i]});
	Transfer(rows, false, _("Storage"));
}

void append_differences(ReviewTable *table, int dest, AssStyle const& old, AssStyle const& incoming) {
	auto label = wxString::Format(wxS("#%d  %s"), dest + 1, display_name(old));
	auto add = [&](wxString const& field, wxString const& from, wxString const& to) {
		if (from != to) table->Add({label, field, from, to});
	};
	auto number = [&](wxString const& field, double from, double to) {
		add(field, wxString::Format(wxS("%.15g"), from), wxString::Format(wxS("%.15g"), to));
	};
	auto toggle = [&](wxString const& field, bool from, bool to) {
		add(field, from ? _("Yes") : _("No"), to ? _("Yes") : _("No"));
	};
	auto color = [&](wxString const& field, agi::Color const& from, agi::Color const& to) {
		add(field, to_wx(from.GetHexFormatted(true)), to_wx(to.GetHexFormatted(true)));
	};
	add(_("Font"), to_wx(old.font), to_wx(incoming.font));
	number(_("Font size"), old.fontsize, incoming.fontsize);
	toggle(_("Bold"), old.bold, incoming.bold);
	toggle(_("Italic"), old.italic, incoming.italic);
	toggle(_("Underline"), old.underline, incoming.underline);
	toggle(_("Strikeout"), old.strikeout, incoming.strikeout);
	color(_("Primary color"), old.primary, incoming.primary);
	color(_("Secondary color"), old.secondary, incoming.secondary);
	color(_("Outline color"), old.outline, incoming.outline);
	color(_("Shadow color"), old.shadow, incoming.shadow);
	number(_("Scale X"), old.scalex, incoming.scalex);
	number(_("Scale Y"), old.scaley, incoming.scaley);
	number(_("Spacing"), old.spacing, incoming.spacing);
	number(_("Rotation"), old.angle, incoming.angle);
	number(_("Border style"), old.borderstyle, incoming.borderstyle);
	number(_("Outline"), old.outline_w, incoming.outline_w);
	number(_("Shadow"), old.shadow_w, incoming.shadow_w);
	number(_("Alignment"), old.alignment, incoming.alignment);
	number(_("Left margin"), old.Margin[0], incoming.Margin[0]);
	number(_("Right margin"), old.Margin[1], incoming.Margin[1]);
	number(_("Vertical margin"), old.Margin[2], incoming.Margin[2]);
	number(_("Encoding"), old.encoding, incoming.encoding);
}

void DialogStyleManager::Transfer(std::vector<SourceRow> const& sources, bool storage, wxString const& source) {
	if (sources.empty() || (storage && !Store.CanSave())) return;
	auto version = revision;
	auto core = c->GetCore();
	struct Incoming {
		AssStyle style;
		wxString label;
		std::string name;
		wxStaticText *feedback = nullptr;
		wxChoice *action = nullptr;
		wxTextCtrl *entry = nullptr;
		std::vector<int> replacements;
		int destination = -1;
		bool skip = false;
	};
	std::vector<Incoming> batch;
	for (auto const& [number, item] : sources) {
		auto label = wxString::Format(wxS("#%d  %s\n%s"), number, display_name(*item), font_info(*item));
		batch.push_back({.style = *item, .label = label, .name = item->name, .replacements = {}});
	}
	auto title = storage ? _("Copy to storage") : _("Copy styles");
	wxDialog dialog(this, -1, title, wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
	auto *layout = new wxBoxSizer(wxVERTICAL);
	auto *panel = new wxScrolledWindow(&dialog, -1, wxDefaultPosition, FromDIP(wxSize(740, 170)), wxVSCROLL);
	panel->SetScrollRate(0, FromDIP(14));
	auto *grid = new wxFlexGridSizer(3, FromDIP(7), FromDIP(10));
	for (int col = 0; col < 3; ++col) grid->AddGrowableCol(col, 1);
	panel->SetSizer(grid);
	layout->Add(panel, 1, wxEXPAND | wxALL, FromDIP(10));
	for (auto const& title_text : {_("Source") + wxS(" · ") + source, _("Destination") + wxS(" · ") + (storage ? _("Storage") : _("Current script")), _("Action")}) {
		auto *header = new wxStaticText(panel, -1, title_text);
		header->SetFont(header->GetFont().Bold());
		grid->Add(header);
	}
	auto *differences = new ReviewTable(&dialog, layout, 106, {_("Replace"), _("Property"), _("Current"), _("After")});
	auto *status = new wxStaticText(&dialog, -1, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxST_NO_AUTORESIZE | wxST_ELLIPSIZE_END);
	layout->Add(status, 0, wxEXPAND | wxALL, 5);
	std::unique_ptr<ImpactTable> impact;
	if (!storage) {
		impact = std::make_unique<ImpactTable>(&dialog, layout, [&](int number) {
			InspectLine(&dialog, version, number);
		});
	}
	auto *buttons = dialog.CreateStdDialogButtonSizer(wxOK | wxCANCEL);
	buttons->GetAffirmativeButton()->SetLabel(title);
	FocusCancelOnOpen(dialog);
	layout->Add(buttons, 0, wxEXPAND | wxALL, 5);
	AssFile candidate;
	AssStyleStorage pending;
	std::vector<AssStyle *> rows;
	std::vector<int> origins;
	std::set<int> changed;
	auto matches = [&](std::string const& a, std::string const& b) {
		return storage ? agi::util::strings::iequals(a, b) : a == b || AssCompat::StyleNamesMatch(a, b);
	};
	for (auto& item : batch) {
		auto cell = [&](wxString const& text) {
			auto *value = new wxStaticText(panel, -1, wxEmptyString);
			value->SetLabelText(text);
			value->Wrap(FromDIP(215));
			value->SetToolTip(text);
			grid->Add(value, 0, wxEXPAND);
		};
		cell(item.label);
		wxString targets;
		auto *actions = new wxBoxSizer(wxVERTICAL);
		item.action = new wxChoice(panel, -1, wxDefaultPosition, FromDIP(wxSize(216, -1)));
		item.action->Append(_("Add or rename"));
		item.action->Append(_("Skip"));
		for (size_t i = 0; i < (storage ? Store.size() : style_resolution.styles.size()); ++i) {
			auto *row = storage ? Store[i] : style_resolution.styles[i].style;
			if (!matches(row->name, item.style.name)) continue;
			item.replacements.push_back(static_cast<int>(i));
			item.action->Append(wxString::Format(_("Replace #%d"), static_cast<int>(i + 1)));
			if (!targets.empty()) targets += wxS("\n");
			targets += wxString::Format(wxS("#%d  %s"), static_cast<int>(i + 1), display_name(*row));
			if (!storage && !style_resolution.styles[i].shadowed && !style_resolution.styles[i].has_default_case_confusion)
				targets += wxS(" · ") + _("Active");
			targets += wxS("\n") + font_info(*row);
		}
		cell(targets.empty() ? _("No matching name") : targets);
		item.action->SetSelection(0);
		item.action->SetName(item.label);
		actions->Add(item.action, 0, wxEXPAND);
		item.entry = new wxTextCtrl(panel, -1, to_wx(item.name));
		item.entry->SetName(_("Destination name"));
		actions->Add(item.entry, 0, wxEXPAND | wxTOP, 3);
		item.feedback = new wxStaticText(panel, -1, wxEmptyString, wxDefaultPosition, FromDIP(wxSize(216, 24)), wxST_ELLIPSIZE_END | wxST_NO_AUTORESIZE);
		actions->Add(item.feedback, 0, wxEXPAND | wxTOP, 3);
		grid->Add(actions, 0, wxEXPAND);
	}
	bool direct = true;
	auto refresh = [&] {
		if (version != revision) {
			buttons->GetAffirmativeButton()->Disable();
			status->SetLabel(_("The script changed. Review the updated definitions again."));
			return;
		}
		rows.clear();
		changed.clear();
		if (storage) {
			pending = AssStyleStorage(Store);
			for (auto const& item : pending) rows.push_back(item.get());
		}
		else {
			candidate = *core.ass;
			for (auto& style : candidate.Styles) rows.push_back(&style);
		}
		differences->DeleteAllItems();
		int additions = 0, replaced = 0, skipped = 0;
		bool valid = true;
		std::set<int> claimed;
		for (auto const& item : batch) {
			item.entry->Show(!item.skip && item.destination < 0);
			item.feedback->SetLabelText(wxEmptyString);
			if (item.skip) {
				++skipped;
				continue;
			}
			auto incoming = item.style;
			int dest = item.destination;
			if (dest >= 0) {
				if (!claimed.insert(dest).second) {
					item.feedback->SetLabelText(_("Destination already selected"));
					valid = false;
					continue;
				}
				incoming.name = rows.at(dest)->name;
			}
			else {
				incoming.name = item.name;
				bool invalid = incoming.name.empty() || incoming.name.find_first_of(",\r\n") != std::string::npos;
				if (!storage) {
					auto analysis = AssCompat::AnalyzeStyleName(incoming.name);
					auto reason = sr::BuildStyleDefinitions(candidate).Event(incoming.name).xy.reason;
					invalid |= analysis.has_default_case_mismatch || analysis.suggested_name.empty()
						|| reason == sr::Reason::Alias || reason == sr::Reason::Unknown;
				}
				auto clash = std::ranges::find_if(rows, [&](auto *row) { return matches(row->name, incoming.name); });
				if (invalid || clash != rows.end()) {
					item.feedback->SetLabelText(invalid ? _("Enter a unique name") : wxString::Format(_("Name conflicts with #%d"), static_cast<int>(clash - rows.begin()) + 1));
					valid = false;
					continue;
				}
			}
			incoming.UpdateData();
			if (dest >= 0) {
				auto const& old = *rows[dest];
				if (old == incoming) {
					item.feedback->SetLabelText(_("Identical style - skipped"));
					++skipped;
					continue;
				}
				append_differences(differences, dest, old, incoming);
				++replaced;
				*rows[dest] = incoming;
			}
			else {
				dest = static_cast<int>(rows.size());
				auto added = std::make_unique<AssStyle>(incoming);
				rows.push_back(added.get());
				if (storage) pending.push_back(std::move(added));
				else candidate.Styles.push_back(*added.release());
				item.feedback->SetLabelText(wxString::Format(_("Add as #%d"), dest + 1));
				++additions;
			}
			changed.insert(dest);
		}
		panel->Layout();
		panel->FitInside();
		differences->Show(differences->GetItemCount() > 0);
		differences->FitColumns();
		status->SetLabelText(valid ? wxString::Format(_("Add %d  |  Replace %d  |  Skip %d"), additions, replaced, skipped) : _("Resolve the marked name conflicts before copying"));
		direct = valid && std::cmp_equal(additions, batch.size());
		buttons->GetAffirmativeButton()->Enable(valid && !changed.empty());
		if (impact) {
			origins.resize(rows.size());
			std::iota(origins.begin(), origins.end(), 0);
			auto after = sr::BuildStyleResolutionGraph(candidate);
			auto groups = sr::CompareReferences(style_resolution, after, origins, false);
			std::erase_if(groups, [&](auto const& g) {
				return g.before == g.after && !changed.contains(g.after.libass.row) && !changed.contains(g.after.xy.row);
			});
			direct = direct && groups.empty();
			impact->Update(std::move(groups), style_resolution, after, origins, changed);
		}
		dialog.Layout();
	};
	for (auto& item : batch) {
		item.action->Bind(wxEVT_CHOICE, [&](wxCommandEvent& e) {
			item.skip = e.GetSelection() == 1;
			item.destination = e.GetSelection() >= 2 ? item.replacements.at(e.GetSelection() - 2) : -1;
			refresh();
		});
		item.entry->Bind(wxEVT_TEXT, [&](wxCommandEvent&) {
			item.name = from_wx(wxString(item.entry->GetValue()).Trim().Trim(false));
			refresh();
		});
	}
	refresh();
	if (!direct) {
		dialog.SetSizerAndFit(layout);
		dialog.SetSize(FromDIP(wxSize(800, storage ? 435 : 590)));
		if (dialog.ShowModal() != wxID_OK || changed.empty()) return;
	}
	else dialog.SetSizer(layout);
	if (version != revision) {
		c->ShowWarning(from_wx(_("The script changed. Review the updated definitions again.")), from_wx(title));
		return;
	}
	if (storage) {
		if (!CommitStorage(pending)) return;
		for (int i : changed) StorageList->SetSelection(i);
		StorageList->SetFocus();
		UpdateButtons();
	}
	else {
		ApplyCandidate(candidate, title);
		std::vector<AssStyle *> selected;
		selected.reserve(changed.size());
		for (int i : changed) selected.push_back(rows[i]);
		filter = false;
		RefreshRows();
		SelectRows(selected);
	}
}

template<class T>
void DialogStyleManager::CopyToClipboard(wxListBox *list, T const& v) {
	wxArrayInt selections;
	list->GetSelections(selections);

	std::string data;
	for(size_t i = 0; i < selections.size(); ++i) {
		if (i) data += "\r\n";
		AssStyle const& style = *v[selections[i]];
		data += style.GetEntryData();
	}

	SetClipboard(data);
}

void DialogStyleManager::Paste(bool storage) {
	if (storage && !Store.CanSave()) return;
	std::vector<std::unique_ptr<AssStyle>> parsed;
	std::vector<SourceRow> rows;
	auto cb = GetClipboard();
	for (auto tok : agi::Split(cb, '\n')) {
		auto text = agi::util::strings::trim_copy(agi::str(tok));
		if (text.empty()) continue;
		try {
			parsed.push_back(std::make_unique<AssStyle>(text));
			rows.push_back({.number = static_cast<int>(parsed.size()), .style = parsed.back().get()});
		}
		catch (SubtitleFormatParseError const&) {
			c->ShowWarning(from_wx(_("Could not parse style")), from_wx(_("Paste")));
			return;
		}
	}
	Transfer(rows, storage, _("Clipboard"));
}

void DialogStyleManager::ShowStorageEditor(int index, std::string const& new_name) {
	if (!Store.CanSave()) return;
	auto font_model = BuildFontFamilyCatalogUiModel();
	auto pending = Store;
	DialogStyleEditor editor(this, index < 0 ? nullptr : pending[index], c, &pending, new_name, font_model, [&] {
		if (!CommitStorage(pending, &editor)) return false;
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
	editor.ShowModal();
	if (auto *result = editor.GetStyle(); std::ranges::find(styleMap, result) != styleMap.end()) SelectRows({result});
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
	wxArrayInt selections;
	int count = CurrentList->GetSelections(selections);
	if (!count) return;
	AssFile candidate(*c->GetCore().ass);
	std::set<int> removed;
	for (int i : selections) removed.insert(visible[i]);
	std::vector<int> origins;
	int row = 0;
	for (auto it = candidate.Styles.begin(); it != candidate.Styles.end(); ++row) {
		auto *style = &*it++;
		if (removed.contains(row)) delete style;
		else origins.push_back(row);
	}
	if (ReviewRepair(candidate, origins, wxString::Format(wxPLURAL("Delete %d definition", "Delete %d definitions", count), count), true)) SelectRows({});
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
		names.Add(wxString::Format(wxS("#%d · %s · %s"), static_cast<int>(definitions.size()), display_name(style), font_info(style)));
	}
	if (definitions.empty()) {
		c->ShowError(from_wx(_("The selected file has no available styles.")), from_wx(_("Error Importing Styles")));
		return;
	}

	// Get selection
	wxArrayInt selections;
	int res = GetSelectedChoices(this, selections, _("Choose styles to import:"), _("Import Styles"), names);
	if (res == -1 || selections.empty()) return;
	std::vector<SourceRow> rows;
	for (int i : selections) rows.push_back({.number = i + 1, .style = definitions.at(i)});
	Transfer(rows, false, _("Import"));
}

wxString reference_label(sr::ReferenceGroup const& group) {
	auto name = to_wx(group.raw);
	if (group.proposed != group.raw) name += wxS(" → ") + to_wx(group.proposed);
	return wxString::Format(_("%s %s - %d lines - %d occurrences"),
		group.kind == sr::StyleUsageKind::EventStyle ? _("Event") : _("Reset"), name,
		static_cast<int>(group.lines.size()), static_cast<int>(group.uses.size())) + (group.comment ? _(" - Comment") : wxString());
}

void DialogStyleManager::ShowReferences() {
	wxArrayInt selected;
	CurrentList->GetSelections(selected);
	if (selected.empty()) return;
	auto version = revision;
	wxDialog dialog(this, -1, _("Style references"), wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
	auto *layout = new wxBoxSizer(wxVERTICAL);
	section(&dialog, layout, _("Selected definitions and active styles"));
	auto *definitions = new ReviewTable(&dialog, layout, 82, {_("Name"), _("Font and size"), _("Status"), _("Subtitle style")}, 0);
	std::set<int> rows;
	for (int i : selected) {
		auto const& record = style_resolution.styles[visible[i]];
		rows.insert(record.index);
		if (record.shadowed) rows.insert(record.group_winner);
		auto reason = RowReason(i);
		definitions->Add({wxString::Format(wxS("#%d  %s"), record.index + 1, display_name(*record.style)), font_info(*record.style),
			reason.empty() ? _("Active") : reason, record.shadowed || record.has_default_case_confusion ? wxString(wxS("—")) : to_wx(record.definition_key)});
	}
	for (int index : rows) {
		if (std::ranges::any_of(selected, [&](int i) { return visible[i] == index; })) continue;
		auto const& row = style_resolution.styles[index];
		definitions->Add({wxString::Format(wxS("#%d  %s"), index + 1, display_name(*row.style)), font_info(*row.style),
			_("Active"), row.has_default_case_confusion ? wxString(wxS("—")) : to_wx(row.definition_key)});
	}
	definitions->FitColumns();
	std::vector<int> origins(style_resolution.styles.size());
	std::iota(origins.begin(), origins.end(), 0);
	auto groups = sr::CompareReferences(style_resolution, style_resolution, origins, false);
	std::erase_if(groups, [&](auto const& g) { return !rows.contains(g.before.libass.row) && !rows.contains(g.before.xy.row); });
	section(&dialog, layout, groups.empty() ? _("No references") : _("Select a reference to see its subtitle lines"));
	auto *choice = new ReviewTable(&dialog, layout, 125, {_("References"), wxS("libass"), wxS("xy-VSFilter")});
	auto target = [&](sr::Target t) {
		auto label = to_wx(sr::DescribeTarget(t));
		if (t.row >= 0) label += wxS(" ") + display_name(*style_resolution.styles[t.row].style);
		return label;
	};
	for (auto const& g : groups) choice->Add({reference_label(g), target(g.before.libass), g.before.xy == g.before.libass ? _("Same as libass") : target(g.before.xy)});
	choice->FitColumns();
	auto *paging = new wxBoxSizer(wxHORIZONTAL);
	paging->Add(new wxStaticText(&dialog, -1, _("Page")), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
	auto *page = new wxSpinCtrl(&dialog, -1, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxSP_ARROW_KEYS | wxTE_PROCESS_ENTER);
	paging->Add(page);
	layout->Add(paging, 0, wxALL, 5);
	auto *lines = new wxListBox(&dialog, -1, wxDefaultPosition, FromDIP(wxSize(580, 75)), 0, nullptr, wxLB_HSCROLL);
	layout->Add(lines, 1, wxEXPAND | wxALL, 5);
	if (groups.empty()) {
		choice->Hide();
		lines->Hide();
		paging->ShowItems(false);
	}
	auto *buttons = dialog.CreateStdDialogButtonSizer(wxOK | wxCANCEL);
	buttons->GetAffirmativeButton()->SetLabel(_("Go to line"));
	layout->Add(buttons, 0, wxEXPAND | wxALL, 5);
	int shown_start = 0, current = 0;
	auto refresh = [&] {
		lines->Clear();
		buttons->GetAffirmativeButton()->Disable();
		if (groups.empty() || revision != version) return;
		auto const& group = groups[current];
		paging->ShowItems(group.lines.size() > 20);
		dialog.Layout();
		page->SetRange(1, static_cast<int>((group.lines.size() + 19) / 20));
		page->SetValue(std::clamp(page->GetValue(), 1, page->GetMax()));
		int first = (page->GetValue() - 1) * 20;
		shown_start = first;
		for (int i = first; i < first + 20 && std::cmp_less(i, group.lines.size()); ++i) {
			int number = group.lines[i];
			auto use = std::ranges::lower_bound(style_resolution.usages, number, {}, &sr::StyleUsage::line_number);
			lines->Append(wxString::Format(wxS("%d · %s"), number, to_wx(use->line->Text)));
		}
		lines->SetSelection(0);
		buttons->GetAffirmativeButton()->Enable();
	};
	if (!groups.empty()) choice->SetItemState(0, wxLIST_STATE_SELECTED, wxLIST_STATE_SELECTED);
	choice->Bind(wxEVT_LIST_ITEM_SELECTED, [&](wxListEvent& e) { current = e.GetIndex(); page->SetValue(1); refresh(); });
	lines->Bind(wxEVT_LISTBOX_DCLICK, [&](wxCommandEvent&) { dialog.EndModal(wxID_OK); });
	page->Bind(wxEVT_SPINCTRL, [&](wxSpinEvent&) { refresh(); });
	page->Bind(wxEVT_TEXT_ENTER, [&](wxCommandEvent&) { refresh(); });
	page->SetValue(1);
	refresh();
	dialog.SetSizerAndFit(layout);
	if (dialog.ShowModal() != wxID_OK || revision != version || lines->GetSelection() < 0) return;
	auto const& shown = groups.at(current).lines;
	int number = shown.at(shown_start + lines->GetSelection());
	auto *line = std::ranges::lower_bound(style_resolution.usages, number, {}, &sr::StyleUsage::line_number)->line;
	c->GetCore().selectionController->SetSelectionAndActive({line}, line);
	CurrentList->SetFocus();
}

void DialogStyleManager::InspectLine(wxWindow *parent, unsigned version, int number) const {
	if (version != revision) return;
	auto *line = std::ranges::lower_bound(style_resolution.usages, number, {}, &sr::StyleUsage::line_number)->line;
	wxMessageBox(to_wx(line->Text), wxString::Format(_("Line %d"), number), wxOK, parent);
}

bool DialogStyleManager::ReviewMove(AssFile& candidate, std::vector<int> const& origins) {
	auto version = revision;
	auto action = _("Move styles");
	auto after = sr::BuildStyleResolutionGraph(candidate);
	auto groups = sr::CompareReferences(style_resolution, after, origins);
	if (!groups.empty()) {
		wxDialog dialog(this, -1, action, wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
		auto *layout = new wxBoxSizer(wxVERTICAL);
		section(&dialog, layout, _("Changing the order changes which styles are used"));
		auto *moves = new ReviewTable(&dialog, layout, 100, {_("Name"), _("Font and size"), _("Position"), _("After")}, 0);
		for (auto const& row : after.styles) {
			int original = origins.at(row.index);
			if (original == row.index) continue;
			moves->Add({display_name(*row.style), font_info(*row.style), wxString::Format(wxS("#%d"), original + 1),
				wxString::Format(wxS("#%d"), row.index + 1) + (row.shadowed ? wxS(" · ") + _("Shadowed") : wxS(" · ") + _("Active"))});
		}
		moves->FitColumns();
		ImpactTable impact(&dialog, layout, [&](int number) { InspectLine(&dialog, version, number); });
		impact.Update(std::move(groups), style_resolution, after, origins);
		auto *buttons = dialog.CreateStdDialogButtonSizer(wxOK | wxCANCEL);
		buttons->GetAffirmativeButton()->SetLabel(action);
		FocusCancelOnOpen(dialog);
		layout->Add(buttons, 0, wxEXPAND | wxALL, 5);
		dialog.SetSizerAndFit(layout);
		if (dialog.ShowModal() != wxID_OK) return false;
		if (version != revision) {
			c->ShowWarning(from_wx(_("The script changed. Review the updated definitions again.")), from_wx(action));
			return false;
		}
	}
	ApplyCandidate(candidate, action);
	return true;
}

void DialogStyleManager::ApplyCandidate(AssFile& candidate, wxString const& action) {
	auto core = c->GetCore();
	// The preview owns detached styles. Keep the live dialogue objects and selection.
	auto original = core.ass->Events.begin();
	for (auto& line : candidate.Events) line.Id = (original++)->Id;
	int id = -1;
	auto message = from_wx(action);
	AssFileCommit commit{.message = message, .commit_id = &id, .single_line = nullptr,
		.type = AssFile::COMMIT_STYLES | AssFile::COMMIT_DIAG_META | AssFile::COMMIT_DIAG_TEXT, .changed_lines = {}};
	auto const& selected = core.selectionController->GetSelectedSet();
	auto history = core.subsController->PrepareMotionTrackHistory(candidate, commit, {selected.begin(), selected.end()}, core.selectionController->GetActiveLine());
	core.ass->Styles.swap(candidate.Styles);
	original = core.ass->Events.begin();
	for (auto const& line : candidate.Events) {
		original->Style = line.Style;
		original->Text = line.Text;
		++original;
	}
	auto generation = core.subsController->InstallMotionTrackHistory(std::move(history));
	core.ass->PublishCommit(commit, false);
	core.subsController->PublishMotionTrackAutosave(generation);
}

void DialogStyleManager::OnCurrentClean() {
	ReviewRepair(*c->GetCore().ass, {}, _("Clean styles"), false);
}

using IssueMembers = std::map<std::string, std::vector<int>>;

std::string issue_key(sr::StyleResolutionGraph const& graph, sr::StyleUsage const& use) {
	if (use.targets.xy.reason == sr::Reason::Alias && use.targets.xy.row >= 0)
		return graph.styles.at(use.targets.xy.row).definition_key;
	if (use.resolved) return graph.styles.at(use.resolved_style).definition_key;
	return use.raw_name;
}

IssueMembers issue_groups(sr::StyleResolutionGraph const& graph) {
	IssueMembers groups;
	for (auto const& row : graph.styles)
		if (row.shadowed || row.has_compatibility_prefix || row.has_default_case_confusion) groups.try_emplace(row.definition_key);
	for (auto const& row : graph.styles)
		if (auto it = groups.find(row.definition_key); it != groups.end()) it->second.push_back(row.index);
	for (auto const& use : graph.usages)
		if (use.targets.libass.reason != sr::Reason::BareReset && (!use.resolved || use.targets.libass != use.targets.xy))
			groups.try_emplace(issue_key(graph, use));
	return groups;
}

void prepare_clean(AssFile& candidate, std::vector<int>& origins, std::set<int>& skipped,
	IssueMembers const& members, std::vector<std::string> const& keys, std::vector<int> const& decisions) {
	auto graph = sr::BuildStyleResolutionGraph(candidate);
	auto plan = sr::BuildStyleCleanPlan(graph);
	std::set<std::string> picked;
	std::set<std::string> reserved;
	for (auto const& [name, target] : graph.xy) reserved.insert(name);
	for (auto const& use : graph.usages) reserved.insert(use.raw_name);
	for (auto const& rename : plan.renames) reserved.insert(rename.new_name);
	for (size_t k = 0; k < keys.size(); ++k) {
		if (!decisions[k]) continue;
		auto const& key = keys[k];
		picked.insert(key);
		auto const& rows = members.at(key);
		bool strict = graph.styles[rows.back()].has_default_case_confusion;
		if (decisions[k] == 1 && !strict) continue;
		for (int i : rows) {
			auto *style = graph.styles[i].style;
			std::erase(plan.deletions, style);
			std::erase_if(plan.renames, [&](auto const& item) { return item.style == style; });
			auto name = key;
			if (strict || i != rows.at(decisions[k] - 2)) {
				auto base = key + "_old";
				name = base;
				for (int suffix = 2; !reserved.insert(name).second; ++suffix) name = base + std::to_string(suffix);
			}
			if (name != style->name) plan.renames.push_back({.style = style, .new_name = name});
			if (strict && !graph.styles[i].shadowed) sr::UpdateStyleReferences(candidate, *style, &name);
		}
	}
	std::set<AssStyle *> keep;
	for (auto const& row : graph.styles) {
		if (!picked.contains(row.definition_key)) {
			keep.insert(row.style);
			if (members.contains(row.definition_key)) skipped.insert(row.index);
		}
		if (keep.contains(row.style) || std::ranges::find(plan.deletions, row.style) == plan.deletions.end()) origins.push_back(row.index);
	}
	std::erase_if(plan.renames, [&](auto const& rename) { return keep.contains(rename.style); });
	std::erase_if(plan.deletions, [&](auto *row) { return keep.contains(row); });
	std::erase_if(plan.event_updates, [&](auto const& update) {
		auto raw = AssCompat::StripStyleCompatibilityPrefix(update.old_name);
		return !picked.contains(update.new_name) && !picked.contains(std::string(raw.begin(), raw.end()));
	});
	sr::ApplyStyleCleanPlan(plan);
}

bool DialogStyleManager::ReviewRepair(AssFile const& base, std::vector<int> const& retained, wxString const& action, bool deleting) {
	auto version = revision;
	AssFile candidate;
	AssFile original(base);
	auto graph = sr::BuildStyleResolutionGraph(original);
	auto members = deleting ? IssueMembers{} : issue_groups(graph);
	if (!deleting && members.empty()) return false;
	std::vector<std::string> keys;
	for (auto const& [key, rows] : members) keys.push_back(key);
	wxDialog dialog(this, -1, action, wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
	auto *layout = new wxBoxSizer(wxVERTICAL);
	auto *navigation = new wxBoxSizer(wxHORIZONTAL);
	auto *previous = new wxButton(&dialog, -1, _("Previous"));
	auto *group = new wxChoice(&dialog, -1);
	auto *next = new wxButton(&dialog, -1, _("Next"));
	navigation->Add(previous);
	navigation->Add(group, 1, wxEXPAND | wxLEFT | wxRIGHT, 5);
	navigation->Add(next);
	layout->Add(navigation, 0, wxEXPAND | wxALL, 5);
	auto *heading = section(&dialog, layout, action);
	auto *details = new ReviewTable(&dialog, layout, 90, {_("Original name"), _("Font and size"), _("Status"), _("After")}, 0);
	auto *options = new wxScrolledWindow(&dialog, -1, wxDefaultPosition, FromDIP(wxSize(730, 100)), wxVSCROLL);
	options->SetScrollRate(0, FromDIP(12));
	auto *strategy = new wxBoxSizer(wxVERTICAL);
	options->SetSizer(strategy);
	options->Show(!deleting);
	layout->Add(options, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(8));
	auto *summary = new wxStaticText(&dialog, -1, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxST_ELLIPSIZE_END | wxST_NO_AUTORESIZE);
	layout->Add(summary, 0, wxEXPAND | wxALL, 5);
	if (keys.size() < 2) {
		previous->Hide();
		next->Hide();
		group->Hide();
	}
	if (deleting) summary->Hide();
	auto *question = section(&dialog, layout, _("Which styles should these references use?"));
	auto *references_panel = new wxScrolledWindow(&dialog, -1, wxDefaultPosition, FromDIP(wxSize(730, 70)), wxVSCROLL);
	references_panel->SetScrollRate(0, FromDIP(12));
	auto *fields = new wxFlexGridSizer(2, FromDIP(4), FromDIP(12));
	fields->AddGrowableCol(0, 1);
	fields->AddGrowableCol(1, 1);
	references_panel->SetSizer(fields);
	layout->Add(references_panel, 0, wxEXPAND | wxALL, FromDIP(6));
	ImpactTable impact(&dialog, layout, [&](int number) {
		InspectLine(&dialog, version, number);
	});
	auto *status = new wxStaticText(&dialog, -1, wxEmptyString, wxDefaultPosition, wxDefaultSize, wxST_NO_AUTORESIZE | wxST_ELLIPSIZE_END);
	layout->Add(status, 0, wxEXPAND | wxALL, 5);
	auto *buttons = dialog.CreateStdDialogButtonSizer(wxOK | wxCANCEL);
	buttons->GetAffirmativeButton()->SetLabel(action);
	FocusCancelOnOpen(dialog);
	layout->Add(buttons, 0, wxEXPAND | wxALL, 5);
	int current = 0;
	int row = get_single_sel(CurrentList);
	std::vector<int> decisions(keys.size());
	for (size_t i = 0; i < keys.size(); ++i) {
		group->Append(to_wx(keys[i]));
		if (row >= 0 && style_resolution.styles[visible[row]].definition_key == keys[i]) current = static_cast<int>(i);
	}
	std::vector<wxRadioButton *> strategies;
	// Entering the group backwards must not activate the last repair on Windows.
	options->Bind(wxEVT_NAVIGATION_KEY, [&](wxNavigationKeyEvent& e) {
		if (!strategies.empty() && !options->IsDescendant(wxWindow::FindFocus()))
			strategies.at(decisions[current])->SetFocus();
		else
			e.Skip();
	});
	std::function<void()> rebuild;
	auto show_group = [&] {
		if (deleting) return;
		auto const& key = keys[current];
		auto const& rows = members.at(key);
		previous->Enable(current > 0);
		next->Enable(std::cmp_less(current + 1, keys.size()));
		wxArrayString labels;
		if (!rows.empty()) {
			labels.Add(_("Skip this group"));
			bool merge = std::ranges::any_of(rows, [&](int i) { return graph.styles[i].same_as_winner; });
			labels.Add(merge ? _("Rename distinct styles and merge identical copies") : _("Give each style a unique name in the original order"));
			if (rows.size() > 1 && !graph.styles[rows.back()].has_default_case_confusion) {
				for (int i : rows)
					labels.Add(wxString::Format(_("Use #%d for %s and keep all definitions"), i + 1, to_wx(key)));
			}
		}
		for (size_t i = strategies.size(); i < labels.size(); ++i) {
			auto *radio = new wxRadioButton(options, -1, wxEmptyString, wxDefaultPosition, wxDefaultSize, i ? 0 : wxRB_GROUP);
			strategies.push_back(radio);
			strategy->Add(radio, 0, wxEXPAND | wxBOTTOM, FromDIP(3));
			radio->Bind(wxEVT_RADIOBUTTON, [&, i](wxCommandEvent&) {
				decisions[current] = static_cast<int>(i);
				rebuild();
			});
		}
		for (size_t i = 0; i < strategies.size(); ++i) {
			strategies[i]->Show(i < labels.size());
			if (i < labels.size()) strategies[i]->SetLabelText(labels[i]);
		}
		options->Show(!labels.empty());
		options->SetMinSize(wxSize(1, std::min(strategy->GetMinSize().y, FromDIP(110))));
		options->FitInside();
		if (!labels.empty()) strategies.at(decisions[current])->SetValue(true);
	};
	struct Choice {
		sr::ReferenceGroup group;
		wxArrayString labels;
		std::vector<std::string> targets;
		int selected = 0;
		bool confirmed = false;
		std::string key;
	};
	std::vector<Choice> choices;
	std::vector<int> origins;
	AssFile prepared;
	std::vector<int> prepared_origins;
	auto preview = [&] {
		if (revision != version) {
			status->SetLabel(_("The script changed. Review the updated definitions again."));
			buttons->GetAffirmativeButton()->Disable();
			return;
		}
		candidate = prepared;
		origins = prepared_origins;
		std::map<size_t, std::string> redirects;
		std::set<std::string> created;
		// A changed event can split or combine reset groups through fallback.
		// Usage indices stay stable across the candidate rewrite.
		std::vector<Choice const *> decision_for_use(style_resolution.usages.size());
		for (auto const& item : choices) {
			for (auto use : item.group.uses) decision_for_use.at(use) = &item;

			if (!item.selected) continue;
			if (std::cmp_less_equal(item.selected, item.targets.size())) {
				for (auto use : item.group.uses) redirects[use] = item.targets.at(item.selected - 1);
			}
			else if (created.insert(item.group.raw).second) {
				auto style = std::make_unique<AssStyle>();
				style->name = item.group.raw;
				style->UpdateData();
				candidate.Styles.push_back(*style.release());
				origins.push_back(static_cast<int>(style_resolution.styles.size() + created.size() - 1));
			}
		}
		if (!redirects.empty()) sr::RewriteReferences(sr::BuildStyleResolutionGraph(candidate), redirects);
		auto after = sr::BuildStyleResolutionGraph(candidate);
		auto changes = sr::CompareReferences(style_resolution, after, origins, false);
		std::set<int> lines;
		int count = 0, comments = 0;
		bool pending = false;
		std::set<std::string> waiting, chosen;
		for (size_t i = 0; i < keys.size(); ++i) if (decisions[i]) chosen.insert(keys[i]);
		for (auto const& item : choices) if (item.selected) chosen.insert(item.key);
		std::erase_if(changes, [&](auto const& g) {
			if (g.before == g.after && g.raw == g.proposed)
				return deleting || (issue_key(style_resolution, style_resolution.usages.at(g.uses.front())) != keys[current]
					&& std::ranges::none_of(g.uses, [&](size_t use) {
						auto const& usage = style_resolution.usages.at(use);
						return usage.resolved && style_resolution.styles[usage.resolved_style].definition_key == keys[current];
					}));
			for (auto use : g.uses) {
				auto *item = decision_for_use.at(use);
				if (item && !item->confirmed && !created.contains(g.raw)) {
					pending = true;
					waiting.insert(item->key);
				}
			}
			if (g.comment) comments += static_cast<int>(g.uses.size());
			else {
				lines.insert(g.lines.begin(), g.lines.end());
				count += static_cast<int>(g.uses.size());
			}
			return false;
		});
		std::ranges::stable_partition(changes, [](auto const& g) { return g.before != g.after || g.raw != g.proposed; });
		impact.Update(std::move(changes), style_resolution, after, origins);
		bool any = false;
		for (size_t i = 0; i < choices.size(); ++i) {
			auto const& item = choices[i];
			bool show = deleting || item.key == keys[current] || !members.contains(item.key);
			fields->Show(2 * i, show);
			fields->Show(2 * i + 1, show);
			any |= show;
		}
		question->Show(any);
		if (deleting) references_panel->SetMinSize(wxSize(1, std::min(fields->GetMinSize().y, FromDIP(150))));
		references_panel->Show(any);
		references_panel->FitInside();
		details->DeleteAllItems();
		if (deleting) {
			for (auto const& old : style_resolution.styles) {
				if (std::ranges::find(origins, old.index) != origins.end()) continue;
				details->Add({wxString::Format(wxS("#%d  %s"), old.index + 1, display_name(*old.style)), font_info(*old.style),
					old.shadowed ? _("Shadowed") : _("Active"), _("Delete")});
			}
			heading->SetLabelText(choices.empty() ? _("No reference targets will change") : _("Deleting these styles changes existing references"));
		}
		else {
			auto const& key = keys[current];
			auto const& rows = members.at(key);
			heading->SetLabelText(to_wx(key) + wxS("  ·  ") + (rows.empty() ? _("Unresolved reference") : rows.size() > 1 ? _("Multiple definitions share this name") : _("Compatibility name")));
			for (int i : rows) {
				auto it = std::ranges::find(origins, i);
				auto const& old = graph.styles[i];
				auto state = old.shadowed ? wxString::Format(_("Shadowed by #%d"), old.group_winner + 1) :
					old.has_default_case_confusion ? _("Named resets only") : _("Active");
				details->Add({wxString::Format(wxS("#%d  %s"), i + 1, display_name(*old.style)), font_info(*old.style), state,
					it == origins.end() ? _("Merge") : display_name(*after.styles[it - origins.begin()].style)});
			}
			details->Show(!rows.empty());
			wxString selected_names;
			for (size_t i = 0; i < keys.size(); ++i) {
				auto const& name = keys[i];
				auto mark = waiting.contains(name) ? wxS("⚠ ") : chosen.contains(name) ? wxS("✓ ") : wxS("");
				group->SetString(i, wxString::Format(wxS("%d/%d · %s%s"), static_cast<int>(i + 1), static_cast<int>(keys.size()), mark, to_wx(name)));
				if (chosen.contains(name)) selected_names += wxS(" · ") + to_wx(name);
			}
			group->SetSelection(current);
			summary->SetLabelText(chosen.empty() ? _("Choose a repair or leave this group unchanged") : _("Selected groups") + selected_names);
			buttons->GetAffirmativeButton()->SetLabel(wxString::Format(wxPLURAL("Apply %d group", "Apply %d groups", chosen.size()), static_cast<int>(chosen.size())));
		}
		details->FitColumns();
		auto result = wxString::Format(_("%d lines - %d occurrences - %d comments"), static_cast<int>(lines.size()), count, comments);
		if (!deleting && !pending && after.HasIssues()) result += wxS(" · ") + _("Unresolved style issues remain.\n").Strip(wxString::both);
		if (pending) result = _("Choose a target or keep the original reference") + wxS(" · ") + to_wx(*waiting.begin()) + wxS("  |  ") + result;
		else if (!deleting && chosen.empty()) result = _("No changes selected");
		status->Show(!deleting || !choices.empty());
		status->SetLabelText(result);
		bool changed = deleting || count || comments || !created.empty() || !std::ranges::equal(after.styles, graph.styles,
			[](auto const& a, auto const& b) { return *a.style == *b.style; });
		buttons->GetAffirmativeButton()->Enable(changed && !pending);
		dialog.Layout();
	};
	rebuild = [&] {
		if (revision != version) { preview(); return; }
		show_group();
		prepared = original;
		prepared_origins = retained;
		std::set<int> skipped;
		if (!deleting) prepare_clean(prepared, prepared_origins, skipped, members, keys, decisions);
		auto proposed = sr::BuildStyleResolutionGraph(prepared);
		auto groups = sr::CompareReferences(style_resolution, proposed, prepared_origins, deleting);
		auto previous_choices = std::move(choices);
		choices.clear();
		fields->Clear(true);
		auto direct = [](sr::Targets const& t) { return t.libass == t.xy && t.libass.reason == sr::Reason::Direct; };
		for (auto const& g : groups) {
			if (!deleting && (direct(g.before) || direct(g.after) ||
				((g.before.xy.reason == sr::Reason::Alias || g.before.xy.reason == sr::Reason::Direct) && skipped.contains(g.before.xy.row)))) continue;
			auto& item = choices.emplace_back();
			item.group = g;
			item.key = issue_key(style_resolution, style_resolution.usages.at(g.uses.front()));
			if (g.before.libass.reason == sr::Reason::Unknown || g.before.xy.reason == sr::Reason::Unknown) {
				item.confirmed = true;
				item.labels.Add(_("Unknown reset syntax. The original text will be retained."));
				continue;
			}
			item.labels.Add(_("Keep the original reference"));
			for (auto const& name : proposed.Choices()) {
				if (g.kind == sr::StyleUsageKind::ResetTag && (name.find_first_of("\\{}()") != std::string::npos || agi::util::strings::trim_copy(name) != name)) continue;
				auto target = proposed.Event(name).libass.row;
				item.targets.push_back(name);
				item.labels.Add(wxString::Format(wxS("#%d · %s · %s"), prepared_origins.at(target) + 1, to_wx(name), font_info(*proposed.styles[target].style)));
			}
			if (!deleting && !g.raw.empty() && g.raw.find_first_of(",\\{}()\r\n") == std::string::npos
				&& !AssCompat::AnalyzeStyleName(g.raw).NeedsExplicitRepair() && !proposed.xy.contains(g.raw))
				item.labels.Add(_("Create missing style") + wxS(" · ") + to_wx(g.raw));
			for (auto const& prior : previous_choices) {
				if (!prior.confirmed || prior.group.uses != g.uses) continue;
				int found = item.labels.Index(prior.labels[prior.selected], true);
				if (found != wxNOT_FOUND) {
					item.selected = found;
					item.confirmed = true;
				}
			}
		}
		for (auto& item : choices) {
			auto *label = new wxStaticText(references_panel, -1, wxEmptyString, wxDefaultPosition, FromDIP(wxSize(310, 24)), wxST_ELLIPSIZE_END | wxST_NO_AUTORESIZE);
			auto caption = reference_label(item.group);
			label->SetLabelText(caption);
			label->SetToolTip(caption);
			fields->Add(label, 1, wxEXPAND);
			auto *field = new wxChoice(references_panel, -1, wxDefaultPosition, FromDIP(wxSize(360, 26)));
			field->SetName(caption);
			field->Append(_("Choose how to handle this reference"));
			field->Append(item.labels);
			field->SetSelection(item.confirmed ? item.selected + 1 : 0);
			field->Enable(item.labels.size() > 1 || !item.confirmed);
			fields->Add(field, 1, wxEXPAND);
			field->Bind(wxEVT_CHOICE, [&, entry = &item](wxCommandEvent& event) {
				entry->confirmed = event.GetSelection() > 0;
				entry->selected = std::max(0, event.GetSelection() - 1);
				preview();
			});
		}
		references_panel->Scroll(0, 0);
		preview();
	};
	auto navigate = [&](int index) {
		// Do not expose intermediate positions while native controls are shown and resized.
		wxWindowUpdateLocker freeze(&dialog);
		current = index;
		options->Scroll(0, 0);
		references_panel->Scroll(0, 0);
		show_group();
		preview();
		dialog.Refresh();
	};
	group->Bind(wxEVT_CHOICE, [&](wxCommandEvent& e) { navigate(e.GetSelection()); });
	previous->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) { navigate(current - 1); });
	next->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) { navigate(current + 1); });
	rebuild();
	dialog.SetSizerAndFit(layout);
	if (!deleting) {
		dialog.SetMinSize(FromDIP(wxSize(740, 530)));
		dialog.SetSize(FromDIP(wxSize(800, 625)));
	}
	if (dialog.ShowModal() != wxID_OK) return false;
	if (revision != version) {
		c->ShowWarning(from_wx(_("The script changed. Review the updated definitions again.")), from_wx(action));
		return false;
	}
	ApplyCandidate(candidate, action);
	return true;
}

void DialogStyleManager::OnCurrentListMouseMove(wxMouseEvent &event) {
	auto *list = static_cast<StyleList *>(event.GetEventObject());
	auto text = list->Overflow(list->HitTest(event.GetPosition()));
	if (list->GetToolTipText() != text) list->SetToolTip(text);
	event.Skip();
}

void DialogStyleManager::UpdateFeedbackTooltip() {
	auto const& status = feedback->GetName();
	if (feedback->GetTextExtent(status).x > feedback->GetClientSize().x)
		feedback->SetToolTip(status);
	else
		feedback->UnsetToolTip();
}

void DialogStyleManager::UpdateButtons() {
	CatalogDelete->Enable(Store.CanSave() && CatalogList->GetCount() > 1);
	StorageList->UnsetToolTip();
	CurrentList->UnsetToolTip();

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
	bool contCurr = !filter;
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
	CurrentSort->Enable(!filter && itemsCurr > 1);

	bool problems = style_resolution.HasIssues();
	CurrentClean->Enable(problems);
	show_all->Show(filter);
	show_all->SetLabel(problems ? _("Show all") : _("Resolved - Show all"));
	auto reason = !catalog_active && n == 1 ? RowReason(firstCurr) : wxString();
	details_button->Enable(!catalog_active && n > 0);
	locate->Show(!catalog_active && n == 1 && style_resolution.styles[visible[firstCurr]].shadowed);
	wxString status;
	auto *list = catalog_active ? StorageList : CurrentList;
	int count = list->GetSelections(sels);
	if (count == 1) {
		int i = sels[0];
		auto *row = catalog_active ? Store[i] : styleMap[i];
		status = font_info(*row);
		if (!reason.empty()) status += wxS("  │  ") + reason;
		else if (!catalog_active) {
			int events = 0, resets = 0, comments = 0;
			for (auto const& use : style_resolution.usages) {
				if (use.targets.libass.reason == sr::Reason::BareReset) continue;
				if (use.targets.libass.row != visible[i] && use.targets.xy.row != visible[i]) continue;
				if (use.comment) ++comments;
				else if (use.strict_lookup) ++resets;
				else ++events;
			}
			if (events) status += wxS(" · ") + wxString::Format(_("Events %d"), events);
			if (resets) status += wxS(" · ") + wxString::Format(_("Resets %d"), resets);
			if (comments) status += wxS(" · ") + wxString::Format(_("Comments %d"), comments);
			if (!events && !resets && !comments) status += wxS(" · ") + _("Unused");
		}
	}
	else if (count) {
		status = wxString::Format(_("%d selected"), count);
		if (!catalog_active) {
			int conflicts = 0;
			for (int i : sels) if (!sr::BuildStyleIssueTooltip(style_resolution, visible[i]).empty()) ++conflicts;
			if (conflicts) status += wxString::Format(_(" - %d affected definitions"), conflicts);
		}
		if (!catalog_active && filter) status += _(" - Show all to reorder");
		else if (!(catalog_active ? contStor : contCurr)) status += _(" - Move requires adjacent rows in the full list");
	}
	else {
		status = wxString::Format(_("%d definitions"), static_cast<int>(list->GetCount()));
	}
	if (!catalog_active && filter && count <= 1) status += _(" - Show all to reorder");
	if (catalog_active && !writable) status += _(" - Read-only");
	feedback->SetLabelText(status);
	feedback->SetName(status);
	Layout();
	UpdateFeedbackTooltip();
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

		std::ranges::stable_sort(styls, cmp_name());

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
		if (!Store.CanSave()) return;
		auto pending = Store;
		std::set<AssStyle *> selected;
		for (int i : sels) selected.insert(pending[i]);
		if (!do_move(pending, type, first, last, true, c)) return;
		if (!CommitStorage(pending)) return;
		for (size_t i = 0; i < Store.size(); ++i) if (selected.contains(Store[i])) list->SetSelection(i);
	}
	else {
		if (filter) return;
		AssFile candidate(*c->GetCore().ass);
		std::vector<AssStyle *> order, selected;
		for (auto& row : candidate.Styles) order.push_back(&row);
		for (int i : sels) selected.push_back(order[i]);
		auto original = order;
		if (!do_move(order, type, first, last, false, c) || order == original) return;
		std::vector<int> origins;
		for (auto *row : order) {
			origins.push_back(std::ranges::find(original, row) - original.begin());
			candidate.Styles.splice(candidate.Styles.end(), candidate.Styles, candidate.Styles.iterator_to(*row));
		}
		if (ReviewMove(candidate, origins)) SelectRows(selected);
	}
	UpdateButtons();
}

void DialogStyleManager::OnKeyDown(wxKeyEvent &event) {
	wxWindow *focus = wxWindow::FindFocus();
	if (focus != StorageList && focus != CurrentList) {
		event.Skip();
		return;
	}

	switch(event.GetKeyCode()) {
		case WXK_RETURN :
			if (focus == StorageList && StorageEdit->IsEnabled()) OnStorageEdit();
			else if (focus == CurrentList && CurrentEdit->IsEnabled()) OnCurrentEdit();
			break;
		case WXK_DELETE :
			if (focus == StorageList && StorageDelete->IsEnabled())
				OnStorageDelete();
			else if (focus == CurrentList && CurrentDelete->IsEnabled())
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
					Paste(true);
				else if (focus == CurrentList)
					Paste(false);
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
