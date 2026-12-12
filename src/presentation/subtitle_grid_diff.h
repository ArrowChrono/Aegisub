#pragma once

#include "presentation_contract.h"

#include <string>
#include <vector>

class AssDialogue;

namespace aegisub::presentation {

/// Values from the last paint. Selection can be published after replacing
/// Events and before committing the new display map.
struct SubtitleGridRowSnapshot {
	int line_id, source_row, display_row;
	bool comment;
	int start_ms, end_ms;
	SubtitleGridRowState state;

	SubtitleGridRowState ResolveState(AssDialogue const *active, int border_row, bool selected, bool visible) const;
};

SubtitleGridDiff BuildSubtitleGridDiffFromCommit(
	int commit_type,
	Revision before_revision,
	Revision after_revision,
	AssDialogue const* single_line = nullptr,
	SubtitleGridRowState single_line_state = {},
	std::vector<std::string> const& column_ids = {});

}
