#pragma once

#include "ass_dialogue.h"
#include "subtitle_editor_ops.h"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace agi::vfr {
class Framerate;
}

namespace aegisub::subtitle_clipboard {

inline constexpr char ExactFormat[] = "AegisubInternalDialogueExactMsV1";
inline constexpr char FoldingFormat[] = "AegisubInternalDialogueFoldingV1";

struct Data {
	std::string text;
	std::string exact;
	std::string folds;
};

struct PreparedPaste {
	std::vector<std::unique_ptr<AssDialogue>> lines;
	std::vector<subtitle_editor_ops::CopiedFoldGroup> folds;
};

// Selection is in event order with current Row values. Neither the events nor
// clipboard are changed. V1 carries extradata IDs, not portable definitions.
[[nodiscard]] Data Copy(AssFile& file, std::vector<AssDialogue *> const& selection, agi::vfr::Framerate const& fps);

// Prefer an entirely valid exact payload; otherwise use text ASS/plain rows.
// require_dialogue rejects plain/malformed text for a host's textbox fallback.
// Empty CR/LF tokens are skipped, while whitespace-only plain rows are retained.
// Removes destination-recognized fold markers, but retains other/unknown IDs.
// Does not mutate the file, insert rows, change selection, or commit history.
[[nodiscard]] PreparedPaste PreparePaste(AssFile& file, Data const& data, bool restore_folds = true, bool require_dialogue = false);

// Allocate fresh destination fold metadata only after the caller has established
// its history boundary. Rows remain owned by PreparedPaste until transferred.
void RestoreFoldGroups(AssFile& file, PreparedPaste const& prepared);

[[nodiscard]] std::size_t CountPasteLines(Data const& data);

}
