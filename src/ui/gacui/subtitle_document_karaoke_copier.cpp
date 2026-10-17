#include "subtitle_document.h"
#include "translation_service.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include <libaegisub/exception.h>
#include <map>

namespace aegisub::gacui {
bool SubtitleDocument::ApplyKaraokeCopier(std::vector<std::pair<int, std::string>> const& edits, presentation::Revision expected_revision) {
	if (!file || revision != expected_revision)
		throw agi::InvalidInputException(_("Subtitle state changed while copying karaoke timing; no subtitles were changed"));
	std::map<int, boost::flyweight<std::string>> prepared;
	for (auto const& [row, text] : edits) {
		if (row < 0 || row >= RowCount())
			throw agi::InvalidInputException(_("Karaoke timing destination is not an existing row"));
		prepared.insert_or_assign(row, boost::flyweight<std::string>(text));
	}
	std::vector<AssDialogue const *> changed;
	for (auto const& [row, text] : prepared)
		if (rows[static_cast<std::size_t>(row)]->Text != text)
			changed.push_back(rows[static_cast<std::size_t>(row)]);
	if (changed.empty())
		return false;
	RetireFontPreview();
	EnsureHistory();
	UpdateHistoryBookmark();
	bool active_changed = false;
	for (auto const *item : changed) {
		auto *line = const_cast<AssDialogue *>(item);
		line->Text = prepared.at(line->Row);
		active_changed |= line->Row == active_row;
	}
	if (active_changed)
		text_selection = {};
	RecordChange(changed, AssFile::COMMIT_DIAG_TEXT, _("kanji timing"));
	return true;
}
}
