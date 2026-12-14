/// @file dialog_search_results.cpp
/// @see dialog_search_results.h

#include "dialog_search_results.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "compat.h"
#include "format.h"
#include "dialog_search_replace.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "selection_controller.h"
#include "text_selection_controller.h"
#include "utils.h"

#include <libaegisub/exception.h>
#include <libaegisub/string_utils.h>

#include <wx/button.h>
#include <wx/dataview.h>
#include <wx/dc.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/utils.h>

#include <algorithm>
#include <span>
#include <string_view>
#include <unordered_map>

namespace {
std::unordered_map<agi::Context *, DialogSearchResults *> search_results_dialogs;

void close_existing_results_dialog(agi::Context *context) {
	auto it = search_results_dialogs.find(context);
	if (it == search_results_dialogs.end())
		return;
	auto *dlg = it->second;
	search_results_dialogs.erase(it);
	dlg->Destroy();
}

std::string const& dialogue_field_text(AssDialogue const& line,
                                       SearchReplaceSettings::Field field) {
	switch (field) {
		case SearchReplaceSettings::Field::TEXT: return line.Text.get();
		case SearchReplaceSettings::Field::STYLE: return line.Style.get();
		case SearchReplaceSettings::Field::ACTOR: return line.Actor.get();
		case SearchReplaceSettings::Field::EFFECT: return line.Effect.get();
	}
	throw agi::InternalError("Bad field for search results");
}

enum class HighlightKind {
	Original,
	Replacement
};

wxVariant highlighted_value(std::string const& text,
							std::span<std::pair<std::size_t, std::size_t> const> ranges,
							bool active) {
	wxVariant value;
	value.NullList();
	value.Append(to_wx(text));
	if (active) {
		std::size_t byte_pos = 0;
		std::size_t char_pos = 0;
		for (auto const& [start, end] : ranges) {
			char_pos += to_wx(text.substr(byte_pos, start - byte_pos)).length();
			auto const length = to_wx(text.substr(start, end - start)).length();
			value.Append(wxULongLong(char_pos));
			value.Append(wxULongLong(length));
			// NFC matches can map to overlapping byte ranges in the original field.
			byte_pos = start;
		}
	}
	return value;
}

class HighlightedTextRenderer final : public wxDataViewCustomRenderer {
	wxString text;
	std::vector<std::pair<std::size_t, std::size_t>> highlights;
	wxColour highlight_colour;

	public:
	explicit HighlightedTextRenderer(HighlightKind kind)
		: wxDataViewCustomRenderer(wxS("list"), wxDATAVIEW_CELL_INERT,
								   wxALIGN_LEFT | wxALIGN_CENTER_VERTICAL),
		  highlight_colour(kind == HighlightKind::Original
							   ? wxColour(255, 184, 108)
							   : wxColour(126, 220, 150)) {
		EnableEllipsize(wxELLIPSIZE_END);
	}

	bool SetValue(wxVariant const& var) override {
		auto const& values = var.GetList();
		auto it = values.begin();
		text = (*it++)->GetString();
		highlights.clear();
		while (it != values.end()) {
			auto const start = (*it++)->GetULongLong().GetValue();
			auto const length = (*it++)->GetULongLong().GetValue();
			highlights.emplace_back(start, length);
		}
		return true;
	}

	bool Render(wxRect rect, wxDC *dc, int state) override {
		wxRect visible = rect;
		wxRect clip;
		if (dc->GetClippingBox(clip))
			visible.Intersect(clip);
		if (!highlights.empty() && !visible.IsEmpty()) {
			// Measure cumulative advances once so overlapping matches share the same coordinates.
			wxArrayInt widths;
			bool const measured = dc->GetPartialTextExtents(text, widths);
			auto prefix_width = [&](std::size_t pos) {
				if (pos == 0)
					return 0;
				return measured ? widths[pos - 1] : dc->GetTextExtent(text.Left(pos)).x;
			};
			auto const view = GetView();
			int const marker_width = view ? view->FromDIP(3) : 3;
			wxDCBrushChanger const set_brush(*dc, wxBrush(highlight_colour));
			wxDCPenChanger const set_pen(*dc, *wxTRANSPARENT_PEN);
			for (auto const& [start, length] : highlights) {
				int const left = prefix_width(start);
				if (rect.x + left > visible.GetRight())
					break;
				int const width = prefix_width(start + length) - left;
				wxRect marker(rect.x + left, rect.y + 1, width > 0 ? width : marker_width,
				              std::max(1, rect.height - 2));
				marker.Intersect(visible);
				if (!marker.IsEmpty())
					dc->DrawRectangle(marker);
			}
		}

		RenderText(text, 0, rect, dc, state);
		return true;
	}

	[[nodiscard]] wxSize GetSize() const override {
		auto const view = GetView();
		if (!text.empty()) {
			auto size = GetTextExtent(text);
			if (!highlights.empty() && highlights.back().first == text.length() && highlights.back().second == 0)
				size.x += view ? view->FromDIP(3) : 3;
			return size;
		}
		return view ? view->FromDIP(wxSize(80, 20)) : wxSize(80, 20);
	}

	bool GetValue(wxVariant&) const override { return false; }
#if wxUSE_ACCESSIBILITY
	[[nodiscard]] wxString GetAccessibleDescription() const override { return text; }
#endif
};
}

class DialogSearchResults::ResultsModel final : public wxDataViewVirtualListModel {
	DialogSearchResults *owner;
	wxColour const stale_colour = wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT);

public:
	explicit ResultsModel(DialogSearchResults *owner)
	: wxDataViewVirtualListModel(static_cast<unsigned int>(owner->rows.size()))
	, owner(owner)
	{
	}

	void GetValueByRow(wxVariant& value, unsigned row, unsigned col) const override {
		if (row >= owner->rows.size()) {
			value = wxEmptyString;
			return;
		}

		auto const& result = owner->rows[row];
		switch (col) {
			case 0: value = fmt_wx("%d", result.subtitle_row + 1); return;
			case 1: value = to_wx(result.start_time); return;
			case 2: value = to_wx(result.style); return;
			case 3: value = to_wx(result.matched); return;
			case 4:
				if (owner->is_replace_report) {
					value = to_wx(result.replacement);
					return;
				}
				break;
			case 5:
				if (owner->is_replace_report)
					break;
				value = wxEmptyString;
				return;
			case 6:
				if (owner->is_replace_report) {
					value = highlighted_value(*result.replaced_line, result.replacement_ranges, !result.stale);
					return;
				}
				[[fallthrough]];
			default: value = wxEmptyString; return;
		}

		value = highlighted_value(*result.line_text, result.match_ranges, !result.stale);
	}

	bool SetValueByRow(wxVariant const&, unsigned, unsigned) override { return false; }

	bool GetAttrByRow(unsigned row, unsigned, wxDataViewItemAttr& attr) const override {
		if (row >= owner->rows.size() || !owner->rows[row].stale)
			return false;
		attr.SetColour(stale_colour);
		return true;
	}
};

void DialogSearchResults::InitCommon() {
	replacements_applied = is_replace_report;
	row_index_by_line.reserve(rows.size());
	for (std::size_t i = 0; i < rows.size(); ++i)
		row_index_by_line.emplace(rows[i].line_id, i);

	list = new wxDataViewCtrl(this, -1, wxDefaultPosition, FromDIP(wxSize(980, 320)),
	                          wxDV_MULTIPLE | wxDV_ROW_LINES | wxDV_VERT_RULES);
	model = new ResultsModel(this);
	list->AssociateModel(model);
	model->DecRef(); // owned by the control after AssociateModel

	// Column order: Line/Start/Style are quick orientation; Match|Replacement
	// pair the before/after fragments; Context|Replaced line pair the full
	// before/after line so a diff scan stays eye-adjacent.
	auto const column_flags = wxDATAVIEW_COL_RESIZABLE;
	list->AppendTextColumn(_("Line number"), 0, wxDATAVIEW_CELL_INERT,
	                       FromDIP(50), wxALIGN_RIGHT, column_flags);
	list->AppendTextColumn(_("Start"), 1, wxDATAVIEW_CELL_INERT,
	                       FromDIP(90), wxALIGN_LEFT, column_flags);
	list->AppendTextColumn(_("Style"), 2, wxDATAVIEW_CELL_INERT,
	                       FromDIP(100), wxALIGN_LEFT, column_flags);
	list->AppendTextColumn(_("Match"), 3, wxDATAVIEW_CELL_INERT,
	                       FromDIP(120), wxALIGN_LEFT, column_flags);
	if (is_replace_report)
		list->AppendTextColumn(_("Replacement"), 4, wxDATAVIEW_CELL_INERT,
		                       FromDIP(120), wxALIGN_LEFT, column_flags);
	list->AppendColumn(new wxDataViewColumn(_("Context"),
		new HighlightedTextRenderer(HighlightKind::Original), is_replace_report ? 5 : 4,
		FromDIP(300), wxALIGN_LEFT, column_flags));
	if (is_replace_report) {
		list->AppendColumn(new wxDataViewColumn(_("Replaced line"),
			new HighlightedTextRenderer(HighlightKind::Replacement), 6,
			FromDIP(300), wxALIGN_LEFT, column_flags));
	}

	copy_button = new wxButton(this, -1, _("&Copy selected lines"));
	auto close_button = new wxButton(this, wxID_CLOSE);
	SetEscapeId(wxID_CLOSE);

	status = new wxStaticText(this, -1, wxEmptyString);

	auto button_sizer = new wxBoxSizer(wxHORIZONTAL);
	button_sizer->Add(copy_button, wxSizerFlags().Border(wxRIGHT));
	button_sizer->AddStretchSpacer(1);
	button_sizer->Add(close_button);

	auto main_sizer = new wxBoxSizer(wxVERTICAL);
	main_sizer->Add(list, wxSizerFlags(1).Expand().Border());
	main_sizer->Add(status, wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM));
	main_sizer->Add(button_sizer, wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM));
	SetSizerAndFit(main_sizer);
	CenterOnParent();

	list->Bind(wxEVT_DATAVIEW_ITEM_ACTIVATED, &DialogSearchResults::OnActivate, this);
	copy_button->Bind(wxEVT_BUTTON, &DialogSearchResults::OnCopySelected, this);
	close_button->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { CloseAndReturnFocus(); });

	// Modeless wxDialog defaults to Hide() on close; that would leave the
	// object and its AssFile commit listener alive forever. Destroy it after
	// returning focus to Find/Replace.
	Bind(wxEVT_CLOSE_WINDOW, [](wxCloseEvent& evt) {
		auto *dlg = static_cast<DialogSearchResults *>(evt.GetEventObject());
		dlg->CloseAndReturnFocus();
	});

	// Details give changed_lines so unrelated single-line edits do not wipe a
	// large find-all report.
	file_changed_slot = c->GetCore().ass->AddCommitDetailsListener(
		&DialogSearchResults::OnCommit, this);

	// Build the matcher so a later RecomputeChangedLine can re-match an edited
	// row in place. Find reports only; replace reports grey changed rows
	// without re-running substitution.
	RebuildEnumerator();

	PopulateList();
}

void DialogSearchResults::RebuildEnumerator() {
	// Replace reports never recompute (they grey changed rows), so they do not
	// need a matcher.
	if (is_replace_report)
		return;
	// Build from a copy with replace_with cleared. The panel's recompute path
	// only needs match offsets, never replacement text; clearing it makes
	// set_regex_replacements short-circuit, avoiding two UTF-32 format
	// expansions per match per keystroke. Find All's replace_with is whatever
	// the MRU last held (even for a find-only dialog), so it is frequently
	// non-empty even though the panel never reads it.
	SearchReplaceSettings find_only = settings;
	find_only.replace_with.clear();
	try {
		enumerator = MakeSubtitleMatchEnumerator(find_only);
	}
	catch (...) {
		// Bad regex should not reach here (Find All would have failed first),
		// but if it does, leave the panel without a matcher: RecomputeChangedLine
		// falls back to greying changed rows.
		enumerator = nullptr;
	}
}

void DialogSearchResults::ResultRow::AppendMatch(aegisub::subtitle_match_report::MatchHit const& hit) {
	if (!match_ranges.empty())
		matched += " | ";
	matched += hit.matched;
	match_ranges.emplace_back(hit.start, hit.end);
}

DialogSearchResults::ResultRow& DialogSearchResults::RowForMatch(aegisub::subtitle_match_report::MatchHit const& hit) {
	// Both reports enumerate a subtitle's hits together, in source order.
	if (rows.empty() || rows.back().line_id != hit.line_id) {
		auto& row = rows.emplace_back();
		row.line_id = hit.line_id;
		row.subtitle_row = hit.row;
		row.start_time = hit.start_time;
		row.style = hit.style;
		row.line_text = hit.line_text;
	}
	return rows.back();
}

DialogSearchResults::DialogSearchResults(agi::Context *context, SearchReplaceSettings settings,
                                         std::vector<aegisub::subtitle_match_report::MatchHit> const& matches)
: wxDialog(context->GetUI().parent, -1, _("Search results"),
           wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
, c(context)
, settings(std::move(settings))
{
	for (auto const& hit : matches) {
		auto& row = RowForMatch(hit);
		row.AppendMatch(hit);
		row.find_hits.push_back(hit);
	}
	InitCommon();
}

DialogSearchResults::DialogSearchResults(agi::Context *context, SearchReplaceSettings settings,
                                         std::vector<aegisub::subtitle_match_report::ReplacementHit> const& replacements)
: wxDialog(context->GetUI().parent, -1, _("Replace results"),
           wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
, c(context)
, is_replace_report(true)
, settings(std::move(settings))
{
	for (auto const& hit : replacements) {
		auto& row = RowForMatch(hit);
		if (row.replacement_ranges.empty()) {
			row.original_line_text = hit.line_text;
			row.replaced_line = hit.replaced_line;
		}
		else
			row.replacement += " | ";
		row.replacement += hit.replacement;
		row.replacement_ranges.emplace_back(hit.new_start, hit.new_end);
		row.AppendMatch(hit);
	}
	InitCommon();
}

DialogSearchResults::~DialogSearchResults() {
	auto it = search_results_dialogs.find(c);
	if (it != search_results_dialogs.end() && it->second == this)
		search_results_dialogs.erase(it);
}

void DialogSearchResults::PopulateList() {
	model->Reset(static_cast<unsigned int>(rows.size()));
	UpdateStatusBar();
}

void DialogSearchResults::UpdateStatusBar() {
	if (stale)
		return;

	int matches = 0;
	int greyed = 0;
	for (auto const& row : rows) {
		// Find ranges are live. Replace ranges retain the historical count, even after edits.
		matches += static_cast<int>(row.match_ranges.size());
		greyed += is_replace_report ? static_cast<int>(row.stale)
		                           : static_cast<int>(row.find_hits.size() - row.match_ranges.size());
	}
	wxString base = replacements_applied
		? fmt_plural(matches, "One match was replaced.", "%d matches were replaced.", matches)
		: fmt_plural(matches, "One match found.", "%d matches found.", matches);

	if (greyed > 0) {
		base += is_replace_report
			? fmt_plural(greyed, "  (one row re-edited)", "  (%d rows re-edited)", greyed)
			: fmt_plural(greyed, "  (one no longer matches)", "  (%d no longer match)", greyed);
	}
	status->SetLabel(base);
}

void DialogSearchResults::MarkStale() {
	if (stale)
		return;
	stale = true;
	// Keep the list enabled so the user can still scroll through a large
	// outdated report; navigation is disabled while stale.
	copy_button->Enable(false);
	// ASCII only inside _(): Aegisub is built with wxNO_IMPLICIT_WXSTRING_ENCODING,
	// so non-ASCII bytes in _("...") go through FromAscii and assert in debug.
	status->SetLabel(_("Results are out of date. Re-run Find All or Replace All."));
}

bool DialogSearchResults::TryReconcileAfterDocumentRebuild() {
	auto core = c->GetCore();

	try {
		if (!is_replace_report && !enumerator) {
			RebuildEnumerator();
			if (!enumerator)
				return false;
		}

		// Reuse historical ranges only if the entire report agrees on one snapshot.
		bool original = is_replace_report;
		bool replaced = is_replace_report;
		std::vector<AssDialogue *> resolved;
		resolved.reserve(rows.size());
		for (auto const& row : rows) {
			auto *line = core.selectionController->GetDialogueById(row.line_id);
			if (!line)
				return false;
			if (is_replace_report) {
				auto const& text = dialogue_field_text(*line, settings.field);
				original &= text == *row.original_line_text;
				replaced &= text == *row.replaced_line;
				if (!original && !replaced)
					return false;
			}
			resolved.push_back(line);
		}

		for (std::size_t i = 0; i < rows.size(); ++i) {
			auto& row = rows[i];
			auto const& line = *resolved[i];
			if (is_replace_report) {
				row.subtitle_row = line.Row;
				row.start_time = line.Start.GetAssFormatted();
				row.style = line.Style.get();
				row.line_text = row.original_line_text;
				row.stale = false;
			}
			else if (!RecomputeChangedLine(row, line))
				return false;
		}

		// Identical before/after text cannot establish an undo direction.
		if (original != replaced)
			replacements_applied = replaced;
		stale = false;
		copy_button->Enable(true);
		PopulateList();
		return true;
	}
	catch (...) {
		// Let OnCommit mark the report stale without interrupting other listeners.
		return false;
	}
}

bool DialogSearchResults::RecomputeChangedLine(ResultRow& row, AssDialogue const& line) {
	if (is_replace_report || !enumerator) {
		row.subtitle_row = line.Row;
		row.start_time = line.Start.GetAssFormatted();
		row.style = line.Style.get();
		row.line_text = std::make_shared<std::string const>(dialogue_field_text(line, settings.field));
		row.stale = true;
		if (!is_replace_report)
			row.match_ranges.clear();
		return true;
	}

	aegisub::subtitle_match_report::RecomputeResult result;
	try {
		result = aegisub::subtitle_match_report::RecomputeLineHits(
			line, settings, enumerator, row.find_hits.begin(), row.find_hits.end());
	}
	catch (...) {
		// A regex can exceed its complexity limit on the edited text. Disarm it
		// until undo/redo can rebuild the matcher against a different snapshot.
		enumerator = nullptr;
		MarkStale();
		return false;
	}

	auto const& first = row.find_hits.front();
	row.subtitle_row = first.row;
	row.start_time = first.start_time;
	row.style = first.style;
	row.line_text = first.line_text;
	row.match_ranges.clear();
	row.stale = result.refreshed == 0;
	if (!row.stale) {
		row.matched.clear();
		for (std::size_t i = 0; i < result.refreshed; ++i)
			row.AppendMatch(row.find_hits[i]);
	}
	return true;
}

void DialogSearchResults::OnCommit(AssFileCommitDetails commit) {
	// COMMIT_NEW is used by undo/redo (Ids preserved via AssDialogueBase) and
	// by load/close (new objects, dead Ids). Prefer reconcile over a blind stale.
	if (commit.type == AssFile::COMMIT_NEW) {
		if (!TryReconcileAfterDocumentRebuild())
			MarkStale();
		return;
	}

	// ADDREM / ORDER renumber rows and may drop lines; always invalidate.
	if ((commit.type & AssFile::COMMIT_DIAG_ADDREM) ||
	    (commit.type & AssFile::COMMIT_ORDER)) {
		MarkStale();
		return;
	}

	// Displayed columns include text, start time, and style; any of those on a
	// reported line can invalidate jump targets or the list contents.
	// COMMIT_STYLES alone is intentionally omitted: style manager delete/paste
	// can leave a dangling Style *name* in the column, but jump ranges are
	// unaffected, and greying the whole report on pure style-list edits is
	// worse UX. Style renames that also rewrite events include COMMIT_DIAG_META.
	static constexpr int kContentMask =
		AssFile::COMMIT_DIAG_TEXT |
		AssFile::COMMIT_DIAG_META |
		AssFile::COMMIT_DIAG_TIME;
	if (!(commit.type & kContentMask))
		return;

	// Many commits (multi-select edit, Replace Next/All) pass an empty
	// changed_lines span. Scope is then unknown: treat as whole-file dirty.
	if (commit.changed_lines.empty()) {
		MarkStale();
		return;
	}

	// Already stale: a recompute cannot un-stale the panel, and rebuilding the
	// list per keystroke would both cost O(rows) and fight the stale banner.
	// The first edit that invalidated everything already called MarkStale().
	if (stale)
		return;

	// Keep listening even if the last match disappears. A subsequent keystroke
	// can restore it without a document rebuild.
	bool updated = false;
	for (AssDialogue const *line : commit.changed_lines) {
		if (!line)
			continue;
		auto it = row_index_by_line.find(line->Id);
		if (it == row_index_by_line.end())
			continue;
		if (!RecomputeChangedLine(rows[it->second], *line))
			return;
		model->RowChanged(static_cast<unsigned int>(it->second));
		updated = true;
	}
	if (updated)
		UpdateStatusBar();
}

void DialogSearchResults::OnActivate(wxDataViewEvent& evt) {
	if (evt.GetItem().IsOk())
		JumpToRow(model->GetRow(evt.GetItem()));
}

void DialogSearchResults::JumpToRow(std::size_t row_index) {
	if (stale || row_index >= rows.size())
		return;

	auto const& row = rows[row_index];
	if (row.stale) {
		wxBell();
		return;
	}
	auto core = c->GetCore();
	AssDialogue *line = core.selectionController->GetDialogueById(row.line_id);
	if (!line)
		return;

	core.selectionController->SetSelectionAndActive({ line }, line);
	if (settings.field == SearchReplaceSettings::Field::TEXT) {
		auto const& [start, end] = replacements_applied ? row.replacement_ranges.front() : row.match_ranges.front();
		core.textSelectionController->SetSelection(static_cast<long>(start), static_cast<long>(end));
	}
}

void DialogSearchResults::OnCopySelected(wxCommandEvent&) {
	if (stale)
		return;

	std::vector<std::string_view> lines;
	wxDataViewItemArray selections;
	list->GetSelections(selections);
	for (auto const& item : selections) {
		auto const idx = static_cast<std::size_t>(model->GetRow(item));
		if (idx >= rows.size())
			continue;
		if (!rows[idx].stale)
			lines.emplace_back(*rows[idx].line_text);
	}

	if (lines.empty()) {
		// No usable rows copied. Distinguish "every selected row was greyed"
		// (worth signalling) from "nothing was selected" (the app-wide no-op
		// convention for an empty selection).
		if (!selections.empty())
			wxBell();
		return;
	}
	SetClipboard(agi::util::strings::join(lines, "\n"));
}

void DialogSearchResults::CloseAndReturnFocus() {
	// Hide first so wxMSW can transfer activation away from this top-level
	// window before its deferred Destroy runs.
	Hide();
	DialogSearchReplace::Focus(c);
	Destroy();
}

void DialogSearchResults::Show(agi::Context *context, SearchReplaceSettings settings,
                               std::vector<aegisub::subtitle_match_report::MatchHit> const& matches) {
	if (matches.empty())
		return;
	close_existing_results_dialog(context);
	auto *dialog = new DialogSearchResults(context, std::move(settings), matches);
	search_results_dialogs[context] = dialog;
	dialog->wxDialog::Show();
	dialog->Raise();
}

void DialogSearchResults::Show(agi::Context *context, SearchReplaceSettings settings,
                               std::vector<aegisub::subtitle_match_report::ReplacementHit> const& replacements) {
	if (replacements.empty())
		return;
	close_existing_results_dialog(context);
	auto *dialog = new DialogSearchResults(context, std::move(settings), replacements);
	search_results_dialogs[context] = dialog;
	dialog->wxDialog::Show();
	dialog->Raise();
}

void DialogSearchResults::Dismiss(agi::Context *context) {
	close_existing_results_dialog(context);
}
