#include "visual_tool_shear_policy.h"

#include "ass_dialogue.h"
#include "ass/geometry_source.h"
#include "ass/syntax_tree.h"

namespace aegisub::visual_shear {
bool IsStatic(ass::ShearSource const& source) {
	return !source.outside_initial && !source.reset_after_axis && !source.repeated
		&& !source.animated && !source.noncanonical && !source.float_overflow;
}

bool IsStatic(std::span<std::unique_ptr<AssDialogueBlock> const> blocks) {
	ass::ShearSource source;
	for (std::size_t index = 0; index < blocks.size(); ++index) {
		auto const& block = blocks[index];
		if (block->GetType() == AssBlockType::OVERRIDE) {
			ass::ReadGeometryBlock(block->GetRawText(), index == 0, source);
		}
	}
	return IsStatic(source);
}

bool IsStatic(AssDialogue const& line) {
	ass::ShearSource source;
	std::string_view remaining = line.Text.get();
	while (!remaining.empty()) {
		bool const initial = remaining.size() == line.Text.get().size();
		auto [kind, body] = ass::TakeSourceBlock(remaining);
		if (kind == ass::BlockKind::Override) {
			ass::ReadGeometryBlock(body, initial, source);
		}
	}
	return IsStatic(source);
}
}
