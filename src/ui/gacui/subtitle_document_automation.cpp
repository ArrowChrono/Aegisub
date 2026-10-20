#include "subtitle_document.h"
#include "translation_service.h"

#include "ass_dialogue.h"
#include "ass_file.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace aegisub::gacui {

bool SubtitleDocument::RunAutomation(presentation::Revision expected_revision, std::function<void(AssFile&)> const& run) {
	if (!file || revision != expected_revision)
		throw std::runtime_error(_("The subtitle document changed before Automation could run."));
	if (!run)
		throw std::invalid_argument("Automation requires a runtime callback.");
	RetireFontPreview();
	EndTextEdit();
	EndTimingEdit();
	EndMetadataEdit();
	EnsureHistory();
	UpdateHistoryBookmark();
	auto bookmark = CaptureBookmark();
	bool changed = false;
	agi::signal::Connection commits = file->AddUndoManager([this, &bookmark, &changed](AssFileCommit commit) {
		auto const previous_selected = selected_rows;
		auto const previous_active = bookmark.active_line_id;
		RestoreBookmark(bookmark);
		EnsureActiveVisible();
		history->Record(*file, commit, [this] { return CaptureBookmark(); }, HistoryLimit(), SubtitleHistory::EmptyDialoguePolicy::Preserve);
		bookmark = CaptureBookmark();
		changed = true;
		++revision;
		NotifyContentChanged(commit.type, commit.changed_lines);
		if (previous_selected != selected_rows)
			selected_set_changed();
		if (previous_active != bookmark.active_line_id)
			active_line_changed();
	});
	run(*file);
	return changed;
}

bool SubtitleDocument::ApplyAutomationSelection(std::vector<int> selected, int active) {
	if (!file)
		throw std::runtime_error(_("No subtitle document is open."));
	if (active < -1 || active >= RowCount() || std::ranges::any_of(selected, [this](int row) { return row < 0 || row >= RowCount(); }))
		throw std::invalid_argument(_("Automation returned an invalid subtitle selection."));
	std::ranges::sort(selected);
	auto const duplicates = std::ranges::unique(selected);
	selected.erase(duplicates.begin(), duplicates.end());
	auto const previous_selected = selected_rows;
	auto const previous_active = active_row;
	if (selected == selected_rows && active == active_row)
		return false;
	RetireFontPreview();
	EndTextEdit();
	EndTimingEdit();
	EndMetadataEdit();
	selected_rows = std::move(selected);
	active_row = active;
	anchor_row = active;
	if (previous_active != active_row)
		text_selection = {};
	EnsureActiveVisible();
	UpdateHistoryBookmark();
	++revision;
	if (previous_selected != selected_rows)
		selected_set_changed();
	if (previous_active != active_row)
		active_line_changed();
	return true;
}

std::string SubtitleDocument::AutomationScriptReferences() const {
	return file ? file->Properties.automation_scripts : std::string();
}

void SubtitleDocument::SetAutomationScriptReferences(std::string references) {
	if (!file)
		throw std::runtime_error(_("No subtitle document is open."));
	file->Properties.automation_scripts = std::move(references);
}

std::map<std::string, std::string> SubtitleDocument::AutomationSettings() const {
	return file ? file->Properties.automation_settings : std::map<std::string, std::string>();
}

void SubtitleDocument::SetAutomationSettings(std::map<std::string, std::string> settings) {
	if (!file)
		throw std::runtime_error(_("No subtitle document is open."));
	file->Properties.automation_settings = std::move(settings);
}

}
