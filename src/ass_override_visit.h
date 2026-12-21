#pragma once

#include "ass_dialogue.h"

#include <type_traits>

namespace aegisub::ass {
// The mutable projection represents the transform body as its last parameter.
// A const traversal must not expose the lazy parser's mutable child pointer.
template <class Tag>
auto TransformBlock(Tag& tag) {
	using Block = std::conditional_t<std::is_const_v<Tag>, AssDialogueBlockOverride const, AssDialogueBlockOverride>;
	Block *block = nullptr;
	if (tag.Name == "\\t" && !tag.Params.empty()) {
		auto& body = tag.Params.back();
		if (body.GetType() == VariableDataType::BLOCK && !body.omitted && !body.empty)
			block = body.template Get<AssDialogueBlockOverride *>();
	}
	return block;
}

// Font source indices count even empty family tags, in depth-first order.
// Return true from the visitor to stop at the desired source parameter.
template <class Tags, class Visitor>
bool VisitOverrideLeaves(Tags& tags, Visitor&& visit, bool in_transform = false) {
	for (auto& tag : tags) {
		if (auto *block = TransformBlock(tag)) {
			if (VisitOverrideLeaves(block->Tags, visit, true)) return true;
		}
		else if (visit(tag, in_transform))
			return true;
	}
	return false;
}
}
