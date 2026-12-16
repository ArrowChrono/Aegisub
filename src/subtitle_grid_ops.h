#pragma once

#include "ass_dialogue.h"
#include "ass_file.h"
#include "selection_controller.h"

#include <cstdint>
#include <memory>
#include <optional>

namespace aegisub::subtitle_grid_ops {

struct SelectionRange {
	AssDialogue *first;
	AssDialogue *last;
};

std::optional<SelectionRange> SelectionBounds(Selection const& selection);

enum class JumpDirection : std::uint8_t {
	Next,
	Previous,
};

enum class JumpField : std::uint8_t {
	Text,
	Style,
	Actor,
	Effect,
	Layer,
	SameStart,
	Comment,
};

enum class JumpStatus : std::uint8_t {
	Found,
	NotFound,
	MixedStarts,
};

struct JumpResult {
	JumpStatus status;
	AssDialogue *target = nullptr;
};

// Selection must belong to events. The returned line is borrowed for the current command.
JumpResult FindJumpTarget(EntryList<AssDialogue>& events, Selection const& selection,
						  JumpDirection direction, JumpField field);

std::unique_ptr<AssDialogue> CreateLineAfter(AssDialogue const& current, int default_duration);
bool MoveSelectionUp(EntryList<AssDialogue>& events, Selection const& selection);
bool MoveSelectionDown(EntryList<AssDialogue>& events, Selection const& selection);
bool SwapSelection(Selection const& selection);

}
