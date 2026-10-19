#include "subtitle_document.h"

#include "ass_dialogue.h"
#include "ass_file.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace aegisub::gacui {

bool SubtitleDocument::ApplyVisualEdit(presentation::Revision expected_revision, std::span<VisualTextEdit const> edits, std::string const& description) {
	if (!file || revision != expected_revision)
		return false;
	std::vector<VisualTextEdit const *> ordered;
	ordered.reserve(edits.size());
	for (auto const& edit : edits)
		ordered.push_back(&edit);
	std::ranges::sort(ordered, {}, [](auto const *edit) { return edit->row; });
	if (std::ranges::adjacent_find(ordered, [](auto const *left, auto const *right) { return left->row == right->row; }) != ordered.end())
		throw std::invalid_argument("A visual edit cannot target the same subtitle row twice");
	std::vector<std::pair<AssDialogue *, boost::flyweight<std::string>>> prepared;
	std::vector<AssDialogue const *> changed;
	prepared.reserve(ordered.size());
	changed.reserve(ordered.size());
	for (auto const *edit : ordered) {
		if (edit->row < 0 || edit->row >= RowCount())
			return false;
		auto *line = const_cast<AssDialogue *>(rows[static_cast<std::size_t>(edit->row)]);
		if (line->Id != edit->id || line->Text.get() != edit->original_text)
			return false;
		if (line->Text.get() != edit->text) {
			prepared.emplace_back(line, edit->text);
			changed.push_back(line);
		}
	}
	if (changed.empty())
		return false;
	RetireFontPreview();
	EnsureHistory();
	UpdateHistoryBookmark();
	for (auto const& [line, text] : prepared)
		line->Text = text;
	RecordChange(changed, AssFile::COMMIT_DIAG_TEXT, description);
	return true;
}

bool SubtitleDocument::ApplyVisualSelection(std::vector<int> selected, int active) {
	if (!file)
		throw std::logic_error("No subtitle document is open");
	if (active < -1 || active >= RowCount() || std::ranges::any_of(selected, [this](int row) { return row < 0 || row >= RowCount(); }))
		throw std::invalid_argument("A visual tool returned an invalid subtitle selection");
	std::ranges::sort(selected);
	auto const duplicates = std::ranges::unique(selected);
	selected.erase(duplicates.begin(), duplicates.end());
	if (selected == selected_rows && active == active_row && active == anchor_row)
		return false;
	ApplySelection({.handled = true, .set_active = true, .set_selection = true, .active_row = active, .anchor_row = active, .selected_rows = std::move(selected)});
	return true;
}

}
