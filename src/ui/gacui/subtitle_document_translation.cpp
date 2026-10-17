#include "subtitle_document.h"
#include "translation_service.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include <libaegisub/exception.h>

namespace aegisub::gacui {
bool SubtitleDocument::ApplyTranslationBlocks(std::vector<std::unique_ptr<AssDialogueBlock>>& blocks, presentation::Revision expected_revision, int expected_line_id) {
	auto *line = const_cast<AssDialogue *>(ActiveLine());
	if (!line || line->Id != expected_line_id || revision != expected_revision)
		throw agi::InvalidInputException(_("Subtitle state changed while translating; no subtitles were changed"));
	AssDialogue prepared(*line);
	prepared.UpdateText(blocks);
	if (prepared.Text.get() == line->Text.get())
		return false;
	RetireFontPreview();
	EnsureHistory();
	UpdateHistoryBookmark();
	line->Text = prepared.Text;
	RecordChange({line}, AssFile::COMMIT_DIAG_TEXT, _("translation assistant"));
	return true;
}
}
