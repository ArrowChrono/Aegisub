#pragma once
#include "../ass_file.h"
#include <stdexcept>

namespace aegisub::ass {
template <class Swap>
void PublishEdit(AssFile& file, std::string const& label, int type, AssDialogueCommitSpan changed, int& id,
				 Swap swap_state, AssDialogue *single_line = nullptr, int amend_id = -1) {
	id = -1;
	// SubtitleHistory skips empty descriptions once a baseline exists.
	if (label.empty()) throw std::invalid_argument("missing_undo_description");
	AssFileCommit commit{.message = label,
						 .commit_id = &id,
						 .single_line = single_line,
						 .type = file.PrepareCommit(type),
						 .changed_lines = changed};
	swap_state();
	id = amend_id;
	try {
		file.PublishCommit(commit);
	}
	catch (...) {
		// SubtitleHistory sets the id on installation. Observer failures after
		// that point must leave the live document consistent with history.
		if (id == amend_id) {
			id = -1;
			swap_state();
		}
		throw;
	}
}
}
