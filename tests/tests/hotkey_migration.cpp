#include <main.h>

#include <libaegisub/hotkey.h>

#include "../../src/hotkey_migration.h"

namespace migration = aegisub::hotkey_migration;

TEST(hotkey_migration, path_defaults_preserve_custom_commands_and_conflicting_keys) {
	using agi::hotkey::Hotkey;
	Hotkey defaults("", R"({"Text on Path":{"typesetting/text_on_path/select":["1"],"typesetting/text_on_path/line":["2"],"typesetting/path/delete":["Delete","KP_Delete"]},"Vector Drawing":{"typesetting/path/delete":["Delete","KP_Delete"]},"Video":{"other":["3"]}})");
	Hotkey user("", R"({"Text on Path":{"typesetting/text_on_path/line":["F8"],"custom":["1"]},"Vector Drawing":{"typesetting/path/delete":["F9"]}})");
	auto bindings = user.GetHotkeyMap();
	EXPECT_TRUE(migration::AddPathBindings(bindings, defaults.GetHotkeyMap()));
	EXPECT_FALSE(migration::AddPathBindings(bindings, defaults.GetHotkeyMap()));
	EXPECT_EQ(5u, bindings.size());
	EXPECT_EQ(3u, bindings.count("typesetting/path/delete"));
	EXPECT_EQ(0u, bindings.count("typesetting/text_on_path/select"));
	EXPECT_EQ(0u, bindings.count("other"));
	EXPECT_EQ("F8", bindings.find("typesetting/text_on_path/line")->second.Str());
}

TEST(hotkey_migration, rename_does_not_revisit_inserted_entries) {
	agi::hotkey::Hotkey::HotkeyMap hotkeys;
	hotkeys.emplace(
		"edit/line/duplicate/shift_back",
		agi::hotkey::Combo("Default", "edit/line/duplicate/shift_back", "Ctrl-Shift-D"));
	hotkeys.emplace(
		"grid/line/next",
		agi::hotkey::Combo("Default", "grid/line/next", "Ctrl-Shift-N"));

	migration::RenameCommand(
		hotkeys, "edit/line/duplicate/shift_back", "edit/line/split/after");

	EXPECT_EQ(2, hotkeys.size());
	EXPECT_EQ(0, hotkeys.count("edit/line/duplicate/shift_back"));
	ASSERT_EQ(1, hotkeys.count("edit/line/split/after"));
	EXPECT_EQ(1, hotkeys.count("grid/line/next"));

	auto const& migrated = hotkeys.find("edit/line/split/after")->second;
	EXPECT_EQ("Default", migrated.Context());
	EXPECT_EQ("Ctrl-Shift-D", migrated.Str());
}

TEST(hotkey_migration, rename_preserves_all_bindings) {
	agi::hotkey::Hotkey::HotkeyMap hotkeys;
	hotkeys.emplace("old", agi::hotkey::Combo("Default", "old", "Ctrl-D"));
	hotkeys.emplace("old", agi::hotkey::Combo("Subtitle Grid", "old", "Alt-D"));

	migration::RenameCommand(hotkeys, "old", "new");

	EXPECT_EQ(0, hotkeys.count("old"));
	ASSERT_EQ(2, hotkeys.count("new"));
	bool found_default = false;
	bool found_grid = false;
	auto const range = hotkeys.equal_range("new");
	for (auto it = range.first; it != range.second; ++it) {
		found_default |= it->second.Context() == "Default" && it->second.Str() == "Ctrl-D";
		found_grid |= it->second.Context() == "Subtitle Grid" && it->second.Str() == "Alt-D";
	}
	EXPECT_TRUE(found_default);
	EXPECT_TRUE(found_grid);
}

TEST(hotkey_migration, plane_context_preserves_custom_keys_and_existing_assignments) {
	using namespace agi::hotkey;
	Hotkey keys("", R"({
		"Visual Measure": {"video/tool/motion_track/apply":["F7"], "video/tool/nudge/right":["Enter","J"], "custom":["Alt-X"]},
		"Visual Plane": {"other":["Enter"], "custom":["Alt-X"]},
		"Video": {"other":["J"]}
	})");
	auto bindings = keys.GetHotkeyMap();
	ASSERT_TRUE(migration::MigratePlaneContext(bindings));
	EXPECT_FALSE(migration::MigratePlaneContext(bindings));
	ASSERT_EQ(6u, bindings.size());
	auto expect = [&](char const *command, char const *context, char const *key) {
		auto const [first, last] = bindings.equal_range(command);
		for (auto it = first; it != last; ++it)
			if (it->second.Context() == context && it->second.Str() == key) return;
		FAIL() << context << " " << command << " " << key;
	};
	expect("video/tool/motion_track/apply", "Visual Plane", "F7");
	expect("video/tool/nudge/right", "Visual Plane", "J");
	expect("video/tool/nudge/right", "Visual Measure", "Enter");
	expect("other", "Visual Plane", "Enter");
	expect("custom", "Visual Plane", "Alt-X");
	expect("other", "Video", "J");
}

TEST(hotkey_migration, conflicting_apply_keys_do_not_enable_enter_fallbacks) {
	using namespace agi::hotkey;
	constexpr auto apply = "video/tool/motion_track/apply";
	for (auto key : {"F7", "Enter", "KP_Enter"}) {
		SCOPED_TRACE(key);
		Hotkey::HotkeyMap bindings;
		bindings.emplace(apply, Combo("Visual Measure", apply, key));
		bindings.emplace("other", Combo("Visual Plane", "other", key));
		EXPECT_FALSE(migration::MigratePlaneContext(bindings));
		EXPECT_EQ(2u, bindings.size());
		ASSERT_TRUE(bindings.contains(apply));
		ASSERT_TRUE(bindings.contains("other"));
		EXPECT_EQ("Visual Measure", bindings.find(apply)->second.Context());
		EXPECT_EQ("Visual Plane", bindings.find("other")->second.Context());
	}
}

TEST(hotkey_migration, custom_plane_apply_does_not_regain_legacy_enter) {
	using namespace agi::hotkey;
	Hotkey keys("", R"({
		"Visual Measure":{"video/tool/motion_track/apply":["Enter","KP_Enter"], "custom":["J"]},
		"Visual Plane":{"video/tool/motion_track/apply":["F7"]}
	})");
	auto bindings = keys.GetHotkeyMap();
	ASSERT_TRUE(migration::MigratePlaneContext(bindings));
	EXPECT_FALSE(migration::MigratePlaneContext(bindings));
	ASSERT_EQ(4u, bindings.size());
	for (auto const& [command, combo] : bindings) {
		bool const enter = combo.Str() == "Enter" || combo.Str() == "KP_Enter";
		EXPECT_EQ(enter ? "Visual Measure" : "Visual Plane", combo.Context()) << combo.Str();
	}
}

TEST(hotkey_migration, plane_context_keeps_keypad_apply_for_legacy_profiles) {
	using namespace agi::hotkey;
	Hotkey keys("", R"({"Visual Measure":{"video/tool/motion_track/apply":["Enter"]}})");
	auto bindings = keys.GetHotkeyMap();
	ASSERT_TRUE(migration::MigratePlaneContext(bindings));
	EXPECT_FALSE(migration::MigratePlaneContext(bindings));
	ASSERT_EQ(2u, bindings.size());
	for (auto const& [command, combo] : bindings) {
		EXPECT_EQ("Visual Plane", combo.Context());
		EXPECT_EQ("video/tool/motion_track/apply", command);
	}
	EXPECT_NE(bindings.begin()->second.Str(), bindings.rbegin()->second.Str());
	EXPECT_TRUE(bindings.begin()->second.Str() == "KP_Enter" || bindings.rbegin()->second.Str() == "KP_Enter");
}
