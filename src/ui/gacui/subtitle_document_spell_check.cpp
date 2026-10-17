#include "subtitle_document.h"
#include "translation_service.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include <libaegisub/exception.h>

namespace aegisub::gacui {
AssDialogue const *SubtitleDocument::SpellCheckLine(int row) const {
	return row >= 0 && row < RowCount() ? rows[row] : nullptr;
}
bool SubtitleDocument::ApplySpellCheckReplacement(presentation::Revision expected_revision, int expected_line_id,
												  std::string const& expected_text, std::size_t start, std::size_t length, std::string const& replacement,
												  SubtitleTextSelection const& after, int *automatic_commit) {
	auto *line = const_cast<AssDialogue *>(ActiveLine());
	if (!line || revision != expected_revision || line->Id != expected_line_id || line->Text.get() != expected_text ||
		start > expected_text.size() || length > expected_text.size() - start)
		throw agi::InvalidInputException(_("Subtitle state changed while spell checking; no subtitles were changed"));
	auto text = expected_text;
	text.replace(start, length, replacement);
	if (text == expected_text) {
		SetTextSelection(after);
		return false;
	}
	RetireFontPreview();
	EnsureHistory();
	UpdateHistoryBookmark();
	line->Text = std::move(text);
	text_selection = after;
	RecordChange({line}, AssFile::COMMIT_DIAG_TEXT, _("spell check replace"), automatic_commit);
	UpdateHistoryBookmark();
	return true;
}
}
