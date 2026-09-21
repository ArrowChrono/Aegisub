#pragma once

#include "ass_file.h"

#include <functional>
#include <memory>
#include <set>
#include <vector>

namespace aegisub::subtitle_editor_ops {

struct LineSelectionResult {
	std::vector<AssDialogue *> ordered_lines;
	AssDialogue *active_line = nullptr;
};

struct DeleteLinesResult {
	// Keep this result alive through the caller's commit and selection observers.
	std::vector<std::unique_ptr<AssDialogue>> removed_lines;
	AssDialogue *active_line = nullptr;
};

// Select the first survivor after the first selected run, otherwise its nearest
// predecessor. Deleting every event creates an Events-owned default dialogue.
// No matching events is a no-op with an empty result. Does not commit history.
[[nodiscard]] DeleteLinesResult DeleteSelectedLines(EntryList<AssDialogue>& events, std::set<AssDialogue *> const& selection);

std::unique_ptr<AssDialogue> CreateLineAtVideoTime(AssDialogue const& active_line, int video_ms, int default_duration);
std::unique_ptr<AssDialogue> CreateLineAfterActive(AssDialogue const& active_line, EntryList<AssDialogue>& events, int default_duration);
std::unique_ptr<AssDialogue> CreateLineBeforeActive(AssDialogue const& active_line, EntryList<AssDialogue>& events, int default_duration);
LineSelectionResult SelectMatchingLines(EntryList<AssDialogue>& events, std::function<bool(AssDialogue const&)> const& predicate);

}
