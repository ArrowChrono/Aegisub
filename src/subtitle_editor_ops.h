#pragma once

#include "ass_file.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <set>
#include <vector>

namespace aegisub::subtitle_editor_ops {

struct LineSelectionResult {
	std::vector<AssDialogue *> ordered_lines;
	AssDialogue *active_line = nullptr;
};

struct CopiedFoldGroup {
	std::size_t start;
	std::size_t end;
	bool collapsed;
};

// Indices refer to a row-ordered selection whose Row values are up to date.
[[nodiscard]] std::vector<CopiedFoldGroup> CaptureCopiedFoldGroups(AssFile& file, std::vector<AssDialogue *> const& selection);

// Insert copies after each contiguous selected run; Events owns the copies.
// Full fold groups receive fresh markers; partial markers are stripped while
// unrelated extradata is retained. The first copy becomes active. Does not commit.
// adjust_timing runs after each insertion and may edit only that original/copy's
// fields, not the event list or selection. Exceptions propagate to the caller.
[[nodiscard]] LineSelectionResult DuplicateLines(AssFile& file, std::set<AssDialogue *> const& selection,
												 std::function<void(AssDialogue& original, AssDialogue& copy)> const& adjust_timing = {});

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
[[nodiscard]] std::vector<std::unique_ptr<AssDialogue>> CreateKaraokeSplitLines(AssFile const& file, AssDialogue const& source);
std::unique_ptr<AssDialogue> CreateLineAfterActive(AssDialogue const& active_line, EntryList<AssDialogue>& events, int default_duration);
std::unique_ptr<AssDialogue> CreateLineBeforeActive(AssDialogue const& active_line, EntryList<AssDialogue>& events, int default_duration);
LineSelectionResult SelectMatchingLines(EntryList<AssDialogue>& events, std::function<bool(AssDialogue const&)> const& predicate);

}
