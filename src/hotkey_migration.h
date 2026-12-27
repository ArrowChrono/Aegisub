#pragma once

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace aegisub::hotkey_migration {

// Both Delete keys were handled on the canvas. Check the original profile
// before adding either so a custom binding suppresses both defaults.
template <typename HotkeyMap>
bool AddPathBindings(HotkeyMap& bindings, HotkeyMap const& defaults) {
	HotkeyMap missing;
	for (auto const& [command, key] : defaults) {
		if (key.Context() != "Text on Path" && key.Context() != "Vector Drawing") continue;
		if (std::ranges::none_of(bindings, [&](auto const& entry) {
				return entry.second.Context() == key.Context() && (entry.first == command || entry.second.Str() == key.Str());
			})) missing.emplace(command, key);
	}
	if (missing.empty()) return false;
	bindings.merge(missing);
	return true;
}

template<typename HotkeyMap>
bool MigratePlaneContext(HotkeyMap& bindings) {
	constexpr auto context = "Visual Plane";
	constexpr auto apply = "video/tool/motion_track/apply";
	auto assigned = [&](std::string const& key) {
		return std::ranges::find_if(bindings, [&](auto const& entry) {
			return entry.second.Context() == context && entry.second.Str() == key;
		});
	};
	// Inspect the original profile before moving keys. A conflict can leave a
	// custom Apply key in the old context, where it still rules out defaults.
	auto const [first, last] = bindings.equal_range(apply);
	bool const has_plane_apply = std::any_of(first, last, [&](auto const& entry) {
		return entry.second.Context() == context;
	});
	bool const custom_legacy_apply = std::any_of(first, last, [](auto const& entry) {
		return entry.second.Context() == "Visual Measure" && entry.second.Str() != "Enter";
	});
	bool changed = false;
	for (auto it = bindings.begin(); it != bindings.end();) {
		auto& [command, combo] = *it;
		if (combo.Context() != "Visual Measure") {
			++it;
			continue;
		}
		auto existing = assigned(combo.Str());
		if (existing == bindings.end()) {
			if (has_plane_apply && command == apply && (combo.Str() == "Enter" || combo.Str() == "KP_Enter")) {
				++it;
				continue;
			}
			combo = typename HotkeyMap::mapped_type(context, command, combo.Str());
			changed = true;
		}
		else if (existing->first == command) {
			it = bindings.erase(it);
			changed = true;
			continue;
		}
		// Keep conflicting legacy shortcuts available for manual reassignment.
		++it;
	}

	// Older profiles could rely on the canvas handling both Enter keys directly.
	auto const enter = assigned("Enter");
	if (!has_plane_apply && !custom_legacy_apply && (enter == bindings.end() || enter->first == apply)) {
		for (auto key : {"Enter", "KP_Enter"}) {
			if (assigned(key) != bindings.end()) continue;
			bindings.emplace(apply, typename HotkeyMap::mapped_type(context, apply, key));
			changed = true;
		}
	}
	return changed;
}

template<typename HotkeyMap>
void RenameCommand(
	HotkeyMap& hotkeys,
	std::string const& old_command,
	std::string const& new_command) {
	auto const range = hotkeys.equal_range(old_command);
	std::vector<typename HotkeyMap::mapped_type> replacements;
	for (auto it = range.first; it != range.second; ++it)
		replacements.emplace_back(it->second.Context(), new_command, it->second.Str());

	hotkeys.erase(range.first, range.second);
	for (auto& combo : replacements) {
		auto command = combo.CmdName();
		hotkeys.emplace(std::move(command), std::move(combo));
	}
}

}
