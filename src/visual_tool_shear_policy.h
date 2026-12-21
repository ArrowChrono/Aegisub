#pragma once

#include <memory>
#include <span>

class AssDialogue;
class AssDialogueBlock;

namespace aegisub::ass { struct ShearSource; }

namespace aegisub::visual_shear {

[[nodiscard]] bool IsStatic(ass::ShearSource const& source);

[[nodiscard]] bool IsStatic(std::span<std::unique_ptr<AssDialogueBlock> const> blocks);
[[nodiscard]] bool IsStatic(AssDialogue const& line);

}
