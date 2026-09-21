#pragma once

#include <libaegisub/fs_fwd.h>

#include <memory>
#include <string>
#include <string_view>

namespace agi {
class Options;
namespace hotkey {
class Hotkey;
}
}

namespace aegisub::hotkey_config {

// Load the existing user map or supplied defaults (compiled defaults when
// empty), then apply the legacy application migrations. A valid user file
// is never overlaid with defaults.
// The caller owns the result; failed initialization publishes no instance.
[[nodiscard]] std::unique_ptr<agi::hotkey::Hotkey> Load(agi::fs::path const& config_file, agi::Options& options, std::string_view default_config = {});

struct Modifiers {
	// Stored as Ctrl; the host maps its primary modifier (wxMOD_CMD for wx).
	bool primary = false;
	bool alt = false;
	bool shift = false;
};

// Assemble the case-sensitive stored chord vocabulary without normalizing key
// names. Hosts retain keycode/keypad mapping and unsupported-key filtering.
[[nodiscard]] std::string FormatChord(std::string_view key_name, Modifiers modifiers);

}
