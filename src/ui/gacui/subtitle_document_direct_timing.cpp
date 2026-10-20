#include "subtitle_document.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "subtitle_timing_ops.h"
#include "translation_service.h"

#include <set>
#include <vector>

namespace aegisub::gacui {

bool SubtitleDocument::CanAdjoinSelection() const {
	std::vector<AssDialogue *> selection;
	selection.reserve(selected_rows.size());
	for (int row : selected_rows)
		selection.push_back(const_cast<AssDialogue *>(rows[static_cast<std::size_t>(row)]));
	return subtitle_timing_ops::IsAdjoinableSelection(selection, rows.size());
}

bool SubtitleDocument::AdjoinSelection(bool set_start) {
	if (!CanAdjoinSelection())
		return false;

	std::vector<AssDialogue> prepared;
	prepared.reserve(rows.size());
	std::vector<AssDialogue *> ordered;
	ordered.reserve(rows.size());
	for (auto const *line : rows) {
		prepared.emplace_back(static_cast<AssDialogueBase const&>(*line));
		ordered.push_back(&prepared.back());
	}
	std::set<AssDialogue *> selection;
	for (int row : selected_rows)
		selection.insert(&prepared[static_cast<std::size_t>(row)]);
	subtitle_timing_ops::AdjoinSelection(ordered, selection, set_start);

	std::vector<AssDialogue const *> changed;
	for (int row : selected_rows) {
		auto const index = static_cast<std::size_t>(row);
		auto const *line = rows[index];
		if (line->Start.GetMillisecond() != prepared[index].Start.GetMillisecond() || line->End.GetMillisecond() != prepared[index].End.GetMillisecond())
			changed.push_back(line);
	}
	if (changed.empty())
		return false;

	EnsureHistory();
	UpdateHistoryBookmark();
	for (int row : selected_rows) {
		auto const index = static_cast<std::size_t>(row);
		auto *line = const_cast<AssDialogue *>(rows[index]);
		line->Start = prepared[index].Start;
		line->End = prepared[index].End;
	}
	RecordChange(changed, AssFile::COMMIT_DIAG_TIME, _("adjoin"));
	return true;
}

}
