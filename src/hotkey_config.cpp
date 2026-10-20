#include "hotkey_config.h"

#include "hotkey_migration.h"
#include "libresrc/default_config.h"

#include <libaegisub/hotkey.h>
#include <libaegisub/option.h>
#include <libaegisub/option_value.h>

#include <algorithm>
#include <utility>

namespace aegisub::hotkey_config {
namespace {
const char *added_hotkeys_cj[][3] = {
	{"time/align", "Video", "KP_TAB"},
	{nullptr}};

const char *added_hotkeys_7035[][3] = {
	{"audio/play/line", "Audio", "R"},
	{nullptr}};

const char *added_hotkeys_7070[][3] = {
	{"edit/color/primary", "Subtitle Edit Box", "Alt-1"},
	{"edit/color/secondary", "Subtitle Edit Box", "Alt-2"},
	{"edit/color/outline", "Subtitle Edit Box", "Alt-3"},
	{"edit/color/shadow", "Subtitle Edit Box", "Alt-4"},
	{nullptr}};

const char *added_hotkeys_shift_back[][3] = {
	{"edit/line/duplicate/shift_back", "Default", "Ctrl-Shift-D"},
	{nullptr}};

const char *added_hotkeys_selection_history[][3] = {
	{"grid/selection/back", "Default", "MouseBack"},
	{"grid/selection/forward", "Default", "MouseForward"},
	{nullptr}};

// Large step uses Alt rather than Shift so Shift-Left/Right keep Video
// keyframe navigation while a visual tool is active.
const char *added_hotkeys_visual_tool_nudge[][3] = {
	{"video/tool/nudge/left", "Visual Rotate Z", "Left"},
	{"video/tool/nudge/right", "Visual Rotate Z", "Right"},
	{"video/tool/nudge/up", "Visual Rotate Z", "Up"},
	{"video/tool/nudge/down", "Visual Rotate Z", "Down"},
	{"video/tool/nudge/left/large", "Visual Rotate Z", "Alt-Left"},
	{"video/tool/nudge/right/large", "Visual Rotate Z", "Alt-Right"},
	{"video/tool/nudge/up/large", "Visual Rotate Z", "Alt-Up"},
	{"video/tool/nudge/down/large", "Visual Rotate Z", "Alt-Down"},
	{"video/tool/nudge/left", "Visual Rotate XY", "Left"},
	{"video/tool/nudge/right", "Visual Rotate XY", "Right"},
	{"video/tool/nudge/up", "Visual Rotate XY", "Up"},
	{"video/tool/nudge/down", "Visual Rotate XY", "Down"},
	{"video/tool/nudge/left/large", "Visual Rotate XY", "Alt-Left"},
	{"video/tool/nudge/right/large", "Visual Rotate XY", "Alt-Right"},
	{"video/tool/nudge/up/large", "Visual Rotate XY", "Alt-Up"},
	{"video/tool/nudge/down/large", "Visual Rotate XY", "Alt-Down"},
	{"video/tool/nudge/left", "Visual Scale", "Left"},
	{"video/tool/nudge/right", "Visual Scale", "Right"},
	{"video/tool/nudge/up", "Visual Scale", "Up"},
	{"video/tool/nudge/down", "Visual Scale", "Down"},
	{"video/tool/nudge/left/large", "Visual Scale", "Alt-Left"},
	{"video/tool/nudge/right/large", "Visual Scale", "Alt-Right"},
	{"video/tool/nudge/up/large", "Visual Scale", "Alt-Up"},
	{"video/tool/nudge/down/large", "Visual Scale", "Alt-Down"},
	{nullptr}};

const char *added_hotkeys_visual_shear[][3] = {
	{"video/tool/nudge/left", "Visual Shear", "Left"},
	{"video/tool/nudge/right", "Visual Shear", "Right"},
	{"video/tool/nudge/up", "Visual Shear", "Up"},
	{"video/tool/nudge/down", "Visual Shear", "Down"},
	{"video/tool/nudge/left/large", "Visual Shear", "Alt-Left"},
	{"video/tool/nudge/right/large", "Visual Shear", "Alt-Right"},
	{"video/tool/nudge/up/large", "Visual Shear", "Alt-Up"},
	{"video/tool/nudge/down/large", "Visual Shear", "Alt-Down"},
	{"video/tool/shear/reset/x", "Visual Shear", "Ctrl-Home"},
	{"video/tool/shear/reset/y", "Visual Shear", "Ctrl-End"},
	{nullptr}};

#ifdef __APPLE__
const char *added_hotkeys_minimize[][3] = {
	{"app/minimize", "Default", "Ctrl-M"},
	{nullptr}};
#endif

template <size_t Count>
void migrate_hotkeys(agi::hotkey::Hotkey& hotkeys, const char *const (&added)[Count][3]) {
	auto hk_map = hotkeys.GetHotkeyMap();
	bool changed = false;

	for (auto const& binding : added) {
		if (!binding[0])
			break;
		agi::hotkey::Combo combo(binding[1], binding[0], binding[2]);

		if (hotkeys.HasHotkey(combo.Context(), combo.Str()))
			continue;

		hk_map.emplace(std::string(binding[0]), std::move(combo));
		changed = true;
	}

	if (changed)
		hotkeys.SetHotkeyMap(std::move(hk_map));
}

void migrate_lua_code_edit_box_hotkey(agi::hotkey::Hotkey& hotkeys) {
	constexpr auto context = "Lua Code Edit Box";
	constexpr auto command = "automation/lua/open-current-line";
	constexpr auto keys = "Shift-Enter";

	auto hk_map = hotkeys.GetHotkeyMap();
	for (auto const& entry : hk_map) {
		auto const& combo = entry.second;
		if (combo.Context() == context && (entry.first == command || combo.Str() == keys))
			return;
	}

	hk_map.insert({command, agi::hotkey::Combo(context, command, keys)});
	hotkeys.SetHotkeyMap(std::move(hk_map));
}

/// Remap default Shift-* large-nudge bindings to Alt-* so keyframe nav is free.
/// Only touches shipped command/key pairs; other user-customized keys are left alone.
void migrate_visual_tool_nudge_large_to_alt(agi::hotkey::Hotkey& hotkeys) {
	static const char *const large_cmds[] = {
		"video/tool/nudge/left/large",
		"video/tool/nudge/right/large",
		"video/tool/nudge/up/large",
		"video/tool/nudge/down/large",
	};
	static const char *const old_keys[] = {
		"Shift-Left",
		"Shift-Right",
		"Shift-Up",
		"Shift-Down",
	};
	static const char *const new_keys[] = {
		"Alt-Left",
		"Alt-Right",
		"Alt-Up",
		"Alt-Down",
	};

	auto hk_map = hotkeys.GetHotkeyMap();
	bool changed = false;
	agi::hotkey::Hotkey::HotkeyMap rebuilt;

	for (auto const& entry : hk_map) {
		auto const& cmd = entry.first;
		auto const& combo = entry.second;
		if (combo.Context() != "Visual Rotate Z" && combo.Context() != "Visual Rotate XY" && combo.Context() != "Visual Scale") {
			rebuilt.insert(entry);
			continue;
		}
		bool remapped = false;

		for (size_t i = 0; i < 4; ++i) {
			if (cmd != large_cmds[i] || combo.Str() != old_keys[i])
				continue;
			// Skip if the Alt binding is already taken in this context.
			if (hotkeys.HasHotkey(combo.Context(), new_keys[i]))
				break;
			rebuilt.insert({cmd, agi::hotkey::Combo(combo.Context(), cmd, new_keys[i])});
			changed = true;
			remapped = true;
			break;
		}

		if (!remapped)
			rebuilt.insert(entry);
	}

	if (changed)
		hotkeys.SetHotkeyMap(std::move(rebuilt));
}
}

std::unique_ptr<agi::hotkey::Hotkey> Load(agi::fs::path const& config_file, agi::Options& options, std::string_view default_config) {
	if (default_config.empty())
		default_config = {reinterpret_cast<char const *>(default_hotkey), default_hotkey_size};
	auto hotkeys = std::make_unique<agi::hotkey::Hotkey>(config_file, std::pair{default_config.data(), default_config.size()});
	auto migrations = options.Get("App/Hotkey Migrations")->GetListString();

	if (std::ranges::find(migrations, "cj") == migrations.end()) {
		migrate_hotkeys(*hotkeys, added_hotkeys_cj);
		migrations.emplace_back("cj");
	}

	if (std::ranges::find(migrations, "7035") == migrations.end()) {
		migrate_hotkeys(*hotkeys, added_hotkeys_7035);
		migrations.emplace_back("7035");
	}

	if (std::ranges::find(migrations, "7070") == migrations.end()) {
		migrate_hotkeys(*hotkeys, added_hotkeys_7070);
		migrations.emplace_back("7070");
	}

	if (std::ranges::find(migrations, "edit/line/duplicate/shift_back") == migrations.end()) {
		migrate_hotkeys(*hotkeys, added_hotkeys_shift_back);
		migrations.emplace_back("edit/line/duplicate/shift_back");
	}

	if (std::ranges::find(migrations, "grid/selection/history") == migrations.end()) {
		migrate_hotkeys(*hotkeys, added_hotkeys_selection_history);
		migrations.emplace_back("grid/selection/history");
	}

	if (std::ranges::find(migrations, "lua/code-edit-box/open-workspace") == migrations.end()) {
		migrate_lua_code_edit_box_hotkey(*hotkeys);
		migrations.emplace_back("lua/code-edit-box/open-workspace");
	}

	if (std::ranges::find(migrations, "visual_tool_nudge") == migrations.end()) {
		migrate_hotkeys(*hotkeys, added_hotkeys_visual_tool_nudge);
		migrations.emplace_back("visual_tool_nudge");
		// First install already uses Alt large steps; mark remap done.
		migrations.emplace_back("visual_tool_nudge_alt_large");
	}

	if (std::ranges::find(migrations, "visual_tool_nudge_alt_large") == migrations.end()) {
		migrate_visual_tool_nudge_large_to_alt(*hotkeys);
		migrations.emplace_back("visual_tool_nudge_alt_large");
	}

	if (std::ranges::find(migrations, "visual_tool_shear") == migrations.end()) {
		auto const& bindings = hotkeys->GetHotkeyMap();
		if (std::ranges::none_of(bindings, [](auto const& entry) {
				return entry.second.Context() == "Visual Shear";
			}))
			migrate_hotkeys(*hotkeys, added_hotkeys_visual_shear);
		migrations.emplace_back("visual_tool_shear");
	}

	if (std::ranges::find(migrations, "duplicate -> split") == migrations.end()) {
		auto hk_map = hotkeys->GetHotkeyMap();
		aegisub::hotkey_migration::RenameCommand(
			hk_map, "edit/line/duplicate/shift", "edit/line/split/before");
		aegisub::hotkey_migration::RenameCommand(
			hk_map, "edit/line/duplicate/shift_back", "edit/line/split/after");

		hotkeys->SetHotkeyMap(std::move(hk_map));
		migrations.emplace_back("duplicate -> split");
	}

#ifdef __APPLE__
	if (std::ranges::find(migrations, "app/minimize") == migrations.end()) {
		migrate_hotkeys(*hotkeys, added_hotkeys_minimize);
		migrations.emplace_back("app/minimize");
	}
#endif

	options.Get("App/Hotkey Migrations")->SetListString(std::move(migrations));
	return hotkeys;
}

std::string FormatChord(std::string_view key_name, Modifiers modifiers) {
	std::string chord;
	if (modifiers.primary)
		chord += "Ctrl-";
	if (modifiers.alt)
		chord += "Alt-";
	if (modifiers.shift)
		chord += "Shift-";
	chord += key_name;
	return chord;
}

}
