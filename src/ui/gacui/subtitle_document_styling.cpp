#include "subtitle_document.h"
#include "translation_service.h"
#include "ass_dialogue.h"
#include "ass_file.h"

namespace aegisub::gacui {
bool SubtitleDocument::ApplyStylingAssistantStyle(std::string const& name) {
	if (!file || !file->GetStyle(name) || !ActiveLine())
		return false;
	auto *line = const_cast<AssDialogue *>(ActiveLine());
	if (line->Style.get() == name)
		return true;
	EnsureHistory();
	RetireFontPreview();
	line->Style = name;
	RecordChange({line}, AssFile::COMMIT_DIAG_META, _("styling assistant"));
	return true;
}
}
