#pragma once

#include "../ass_style.h"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

class AssDialogue;
class AssFile;

namespace aegisub::ass {
// Identity tokens are compared only. Line IDs alone can survive object replacement.
struct EditLine {
	std::uintptr_t identity;
	int id, row;
	bool comment;
	int layer;
	std::array<int, 3> margins;
	int start_ms, end_ms;
	std::string style, actor, effect;
	std::vector<std::uint32_t> extradata_ids;
	std::string text;

	explicit EditLine(AssDialogue const& line);
	[[nodiscard]] bool SameIdentity(AssDialogue const& line) const;
	[[nodiscard]] bool Matches(AssDialogue const& line) const;
	bool operator==(EditLine const&) const = default;
};

// The compatibility reader still depends on source spellings. Standard targets
// can additionally resolve a missing event to Default or a generated alias.
struct EditStyleKey {
	enum class Lookup : std::uint8_t { Source,
									   Reset,
									   LibassEvent,
									   VSFilterEvent,
									   VSFilterReset };
	std::string name;
	Lookup lookup;
	auto operator<=>(EditStyleKey const&) const = default;
};

std::set<EditStyleKey> GeometryStyleKeys(std::span<AssDialogue const *const> lines);
std::set<AssStyle const *> ReferencedGeometryStyles(AssFile const& file, std::span<AssDialogue const *const> lines);

struct EditScript {
	std::uintptr_t file_identity = 0;
	std::vector<std::string> script_info_entries;
	std::map<EditStyleKey, std::optional<AssStyle>> styles;

	EditScript() = default;
	EditScript(AssFile const& file, std::span<AssDialogue const *const> lines);
	[[nodiscard]] bool Matches(AssFile const& file) const;
	bool operator==(EditScript const&) const = default;
};
} // namespace aegisub::ass
