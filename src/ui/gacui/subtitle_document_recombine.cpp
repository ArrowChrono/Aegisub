#include "subtitle_document.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "subtitle_edit_ops.h"
#include "subtitle_editor_ops.h"
#include "translation_service.h"

#include <algorithm>
#include <memory>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

namespace aegisub::gacui {

bool SubtitleDocument::RecombineSelectedLines() {
	if (selected_rows.size() < 2)
		return false;
	RetireFontPreview();
	struct PreparedLine {
		AssDialogue *source;
		std::unique_ptr<AssDialogue> value;
	};
	std::vector<PreparedLine> prepared;
	std::vector<AssDialogue *> selection;
	prepared.reserve(selected_rows.size());
	selection.reserve(selected_rows.size());
	for (int row : selected_rows) {
		auto *source = const_cast<AssDialogue *>(rows[static_cast<std::size_t>(row)]);
		auto value = std::make_unique<AssDialogue>(static_cast<AssDialogueBase const&>(*source));
		selection.push_back(value.get());
		prepared.push_back({.source = source, .value = std::move(value)});
	}
	auto const result = subtitle_edit_ops::RecombineSelection(std::move(selection));
	std::set<AssDialogue *> removed_prepared(result.lines_to_remove.begin(), result.lines_to_remove.end());
	std::set<AssDialogue *> removed;
	auto bookmark = CaptureBookmark();
	bookmark.selected_line_ids.clear();
	AssDialogue *active = nullptr;
	bool text_changed = false;
	bool changed = !removed_prepared.empty();
	for (auto const& line : prepared) {
		if (removed_prepared.contains(line.value.get())) {
			removed.insert(line.source);
			continue;
		}
		bookmark.selected_line_ids.push_back(line.source->Id);
		if (!active || line.source->Id == bookmark.active_line_id)
			active = line.source;
		changed = changed || line.source->Text != line.value->Text || line.source->Start.GetMillisecond() != line.value->Start.GetMillisecond() || line.source->End.GetMillisecond() != line.value->End.GetMillisecond();
		if (line.source->Id == bookmark.active_line_id)
			text_changed = line.source->Text != line.value->Text;
	}
	if (!changed)
		return false;
	if (!active)
		throw std::logic_error("Recombine removed every selected subtitle");
	int const previous_active_id = bookmark.active_line_id;
	bookmark.active_line_id = active->Id;
	if (previous_active_id != active->Id || text_changed)
		bookmark.insertion_point = bookmark.selection_start = bookmark.selection_end = 0;
	auto const *anchor = anchor_row < 0 ? nullptr : rows[static_cast<std::size_t>(anchor_row)];
	if (anchor && removed.contains(const_cast<AssDialogue *>(anchor)))
		anchor = active;
	EnsureHistory();
	UpdateHistoryBookmark();
	auto deleted = subtitle_editor_ops::DeleteSelectedLines(file->Events, removed);
	for (auto const& line : prepared) {
		if (removed_prepared.contains(line.value.get()))
			continue;
		line.source->Text = line.value->Text;
		line.source->Start = line.value->Start;
		line.source->End = line.value->End;
	}
	RestoreBookmark(bookmark);
	anchor_row = anchor ? anchor->Row : -1;
	RecordChange({}, AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_FULL, _("combining"));
	if (previous_active_id != active->Id)
		active_line_changed();
	return true;
}

}
