#include <main.h>

#include "../../src/hotkey_config.h"

#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/hotkey.h>
#include <libaegisub/option.h>
#include <libaegisub/option_value.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {
namespace config = aegisub::hotkey_config;

std::vector<std::string> CompletedMigrations() {
	std::vector<std::string> result{
		"seed", "cj", "7035", "7070", "edit/line/duplicate/shift_back",
		"grid/selection/history", "lua/code-edit-box/open-workspace", "visual_tool_nudge", "visual_tool_nudge_alt_large", "visual_tool_shear", "duplicate -> split"};
#ifdef __APPLE__
	result.emplace_back("app/minimize");
#endif
	return result;
}

class hotkey_config : public ::testing::Test {
	protected:
	std::filesystem::path directory;
	std::filesystem::path hotkey_file;
	bool owns_directory = false;
	agi::Options options{"", R"({"App":{"Hotkey Migrations":[{"string":"seed"}]}})", agi::Options::FLUSH_SKIP};

	void SetUp() override {
		directory = agi::fs::UniquePath("data/hotkey-config-%%%%%%%%");
		owns_directory = std::filesystem::create_directories(directory);
		ASSERT_TRUE(owns_directory);
		hotkey_file = directory / "hotkey.json";
	}

	void TearDown() override {
		if (owns_directory) {
			std::error_code error;
			std::filesystem::remove_all(directory, error);
			EXPECT_FALSE(error) << error.message();
		}
	}

	void Write(std::string const& data) {
		std::ofstream stream(hotkey_file, std::ios::binary);
		stream << data;
		ASSERT_TRUE(stream.good());
	}

	static std::string Read(std::filesystem::path const& path) {
		std::ifstream stream(path, std::ios::binary);
		return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
	}

	void Pending(std::initializer_list<std::string> pending) {
		auto completed = CompletedMigrations();
		for (auto const& marker : pending)
			std::erase(completed, marker);
		options.Get("App/Hotkey Migrations")->SetListString(std::move(completed));
	}
};
}

TEST_F(hotkey_config, fresh_profile_loads_shipped_defaults_and_exact_migration_order) {
	auto hotkeys = config::Load(hotkey_file, options);

	EXPECT_EQ("subtitle/open", hotkeys->Scan("Default", "Ctrl-O", false));
	EXPECT_EQ("subtitle/save", hotkeys->Scan("Default", "F2", false));
	EXPECT_EQ("edit/line/split/before", hotkeys->Scan("Default", "Ctrl-D", false));
	EXPECT_EQ("edit/line/split/after", hotkeys->Scan("Default", "Ctrl-Shift-D", false));
	EXPECT_EQ("grid/selection/back", hotkeys->Scan("Default", "MouseBack", false));
	EXPECT_EQ("video/tool/nudge/left/large", hotkeys->ScanExact("Visual Scale", "Alt-Left"));
	EXPECT_TRUE(hotkeys->ScanExact("GacUI", "Ctrl-Enter").empty());
	EXPECT_EQ(0U, hotkeys->GetHotkeyMap().count("gacui/edit/apply"));
	EXPECT_EQ(CompletedMigrations(), options.Get("App/Hotkey Migrations")->GetListString());
	EXPECT_EQ(0U, hotkeys->GetHotkeyMap().count("edit/line/duplicate/shift"));
	EXPECT_EQ(0U, hotkeys->GetHotkeyMap().count("edit/line/duplicate/shift_back"));
	ASSERT_TRUE(std::filesystem::exists(hotkey_file));
	auto persisted = Read(hotkey_file);
	hotkeys.reset();
	auto reloaded = config::Load(hotkey_file, options);
	EXPECT_EQ("edit/line/split/before", reloaded->ScanExact("Default", "Ctrl-D"));
	EXPECT_EQ(persisted, Read(hotkey_file));
}

TEST_F(hotkey_config, valid_user_map_is_not_overlaid_or_rewritten_after_completed_migrations) {
	Pending({});
	std::string const user = "{\n  \"Default\": {\"custom/save\": [\"Ctrl-S\"]},\n  \"GacUI\": {\"custom/action\": [\"Ctrl-Enter\"]}\n}\n";
	Write(user);

	auto hotkeys = config::Load(hotkey_file, options);

	EXPECT_EQ(2U, hotkeys->GetHotkeyMap().size());
	EXPECT_EQ("custom/save", hotkeys->Scan("Default", "Ctrl-S", false));
	EXPECT_EQ("custom/action", hotkeys->ScanExact("GacUI", "Ctrl-Enter"));
	EXPECT_TRUE(hotkeys->Scan("Default", "Ctrl-O", false).empty());
	EXPECT_TRUE(hotkeys->ScanExact("GacUI", "Ctrl-Shift-Z").empty());
	EXPECT_EQ(user, Read(hotkey_file));
	EXPECT_EQ(CompletedMigrations(), options.Get("App/Hotkey Migrations")->GetListString());
}

TEST_F(hotkey_config, completed_migrations_do_not_resurrect_removed_bindings) {
	auto hotkeys = config::Load(hotkey_file, options);
	hotkeys->SetHotkeyMap({});
	auto empty_file = Read(hotkey_file);
	hotkeys.reset();

	auto reloaded = config::Load(hotkey_file, options);

	EXPECT_TRUE(reloaded->GetHotkeyMap().empty());
	EXPECT_TRUE(reloaded->Scan("Default", "Ctrl-S", false).empty());
	EXPECT_TRUE(reloaded->ScanExact("GacUI", "Ctrl-Enter").empty());
	EXPECT_EQ(empty_file, Read(hotkey_file));
}

TEST_F(hotkey_config, supplied_defaults_only_apply_without_a_valid_user_map) {
	Pending({});
	std::string const defaults = R"({"Default":{"test/open":["Ctrl-O"]},"GacUI":{"test/apply":["Ctrl-Enter"]}})";
	auto missing = config::Load(hotkey_file, options, defaults);
	EXPECT_EQ(2U, missing->GetHotkeyMap().size());
	EXPECT_EQ("test/open", missing->ScanExact("Default", "Ctrl-O"));
	EXPECT_EQ("test/apply", missing->ScanExact("GacUI", "Ctrl-Enter"));

	std::string const user = R"({"GacUI":{"custom/apply":["Ctrl-Enter"]}})";
	Write(user);
	auto existing = config::Load(hotkey_file, options, defaults);
	EXPECT_EQ(1U, existing->GetHotkeyMap().size());
	EXPECT_EQ("custom/apply", existing->ScanExact("GacUI", "Ctrl-Enter"));
	EXPECT_TRUE(existing->ScanExact("Default", "Ctrl-O").empty());
	EXPECT_EQ(user, Read(hotkey_file));

	Write("{}");
	auto disabled = config::Load(hotkey_file, options, defaults);
	EXPECT_TRUE(disabled->GetHotkeyMap().empty());
	EXPECT_EQ("{}", Read(hotkey_file));
}

TEST_F(hotkey_config, additions_keep_occupied_keys_and_custom_alternate_bindings) {
	Write(R"({
		"Video":{"custom/tab":["KP_TAB"]},
		"Audio":{"custom/r":["R"],"audio/play/line":["P"]},
		"Default":{"custom/shift":["Ctrl-Shift-D"]},
		"Subtitle Edit Box":{"custom/color":["Alt-3"],"edit/color/primary":["Ctrl-1"]}
	})");

	auto hotkeys = config::Load(hotkey_file, options);

	EXPECT_EQ("custom/tab", hotkeys->ScanExact("Video", "KP_TAB"));
	EXPECT_EQ("custom/r", hotkeys->ScanExact("Audio", "R"));
	EXPECT_EQ("audio/play/line", hotkeys->ScanExact("Audio", "P"));
	EXPECT_EQ("custom/shift", hotkeys->ScanExact("Default", "Ctrl-Shift-D"));
	EXPECT_EQ("custom/color", hotkeys->ScanExact("Subtitle Edit Box", "Alt-3"));
	EXPECT_EQ("edit/color/primary", hotkeys->ScanExact("Subtitle Edit Box", "Alt-1"));
	EXPECT_EQ("edit/color/primary", hotkeys->ScanExact("Subtitle Edit Box", "Ctrl-1"));
	EXPECT_EQ("edit/color/secondary", hotkeys->ScanExact("Subtitle Edit Box", "Alt-2"));
	EXPECT_EQ("edit/color/shadow", hotkeys->ScanExact("Subtitle Edit Box", "Alt-4"));
	EXPECT_EQ("grid/selection/forward", hotkeys->ScanExact("Default", "MouseForward"));
	EXPECT_EQ(std::vector<std::string>{"P"}, hotkeys->GetHotkeys("Audio", "audio/play/line"));
	EXPECT_TRUE(hotkeys->ScanExact("GacUI", "Ctrl-Enter").empty());
}

TEST_F(hotkey_config, rename_keeps_all_contexts_and_existing_destination_bindings) {
	Pending({"duplicate -> split"});
	auto expected_markers = options.Get("App/Hotkey Migrations")->GetListString();
	expected_markers.emplace_back("duplicate -> split");
	Write(R"({
		"Default":{"edit/line/duplicate/shift":["Ctrl-D"],"edit/line/duplicate/shift_back":["Ctrl-Shift-D"],"edit/line/split/before":["Alt-D"]},
		"Custom":{"edit/line/duplicate/shift":["Q"],"custom/other":["W"]}
	})");

	auto hotkeys = config::Load(hotkey_file, options);

	EXPECT_EQ(5U, hotkeys->GetHotkeyMap().size());
	EXPECT_EQ(0U, hotkeys->GetHotkeyMap().count("edit/line/duplicate/shift"));
	EXPECT_EQ(0U, hotkeys->GetHotkeyMap().count("edit/line/duplicate/shift_back"));
	EXPECT_EQ("edit/line/split/before", hotkeys->ScanExact("Default", "Ctrl-D"));
	EXPECT_EQ("edit/line/split/after", hotkeys->ScanExact("Default", "Ctrl-Shift-D"));
	EXPECT_EQ("edit/line/split/before", hotkeys->ScanExact("Default", "Alt-D"));
	EXPECT_EQ("edit/line/split/before", hotkeys->ScanExact("Custom", "Q"));
	EXPECT_EQ("custom/other", hotkeys->ScanExact("Custom", "W"));
	EXPECT_EQ(expected_markers, options.Get("App/Hotkey Migrations")->GetListString());
}

TEST_F(hotkey_config, visual_first_install_adds_alt_bindings_and_marks_both_migrations) {
	Pending({"visual_tool_nudge", "visual_tool_nudge_alt_large"});
	Write("{}");

	auto hotkeys = config::Load(hotkey_file, options);

	for (auto const *context : {"Visual Rotate Z", "Visual Rotate XY", "Visual Scale"}) {
		SCOPED_TRACE(context);
		EXPECT_EQ("video/tool/nudge/left", hotkeys->ScanExact(context, "Left"));
		EXPECT_EQ("video/tool/nudge/left/large", hotkeys->ScanExact(context, "Alt-Left"));
		EXPECT_EQ("video/tool/nudge/down/large", hotkeys->ScanExact(context, "Alt-Down"));
		EXPECT_TRUE(hotkeys->ScanExact(context, "Shift-Left").empty());
	}
	auto const& markers = options.Get("App/Hotkey Migrations")->GetListString();
	ASSERT_GE(markers.size(), 2U);
	EXPECT_EQ("visual_tool_nudge", markers[markers.size() - 2]);
	EXPECT_EQ("visual_tool_nudge_alt_large", markers.back());
	EXPECT_EQ(1, std::ranges::count(markers, "visual_tool_nudge_alt_large"));
	auto persisted = Read(hotkey_file);
	hotkeys.reset();
	auto reloaded = config::Load(hotkey_file, options);
	EXPECT_EQ(24U, reloaded->GetHotkeyMap().size());
	EXPECT_EQ(persisted, Read(hotkey_file));
}

TEST_F(hotkey_config, visual_upgrade_preserves_conflicts_custom_keys_and_custom_contexts) {
	Pending({"visual_tool_nudge_alt_large"});
	Write(R"({
		"Visual Scale":{"video/tool/nudge/left/large":["Shift-Left"],"custom/alt":["Alt-Left"]},
		"Custom":{"video/tool/nudge/right/large":["Shift-Right"]},
		"Visual Rotate Z":{"video/tool/nudge/up/large":["Ctrl-Up"]}
	})");

	auto hotkeys = config::Load(hotkey_file, options);

	EXPECT_EQ(4U, hotkeys->GetHotkeyMap().size());
	EXPECT_EQ("video/tool/nudge/left/large", hotkeys->ScanExact("Visual Scale", "Shift-Left"));
	EXPECT_EQ("custom/alt", hotkeys->ScanExact("Visual Scale", "Alt-Left"));
	EXPECT_EQ("video/tool/nudge/right/large", hotkeys->ScanExact("Custom", "Shift-Right"));
	EXPECT_TRUE(hotkeys->ScanExact("Custom", "Alt-Right").empty());
	EXPECT_EQ("video/tool/nudge/up/large", hotkeys->ScanExact("Visual Rotate Z", "Ctrl-Up"));
	EXPECT_TRUE(hotkeys->ScanExact("Visual Rotate Z", "Alt-Up").empty());
	EXPECT_EQ("visual_tool_nudge_alt_large", options.Get("App/Hotkey Migrations")->GetListString().back());
}

TEST_F(hotkey_config, factory_migration_preserves_legacy_backup_before_writing_new_format) {
	Pending({"duplicate -> split"});
	std::string const legacy = R"({"Default":{"edit/line/duplicate/shift":[{"modifiers":["Ctrl"],"key":"D"}]}})";
	Write(legacy);

	auto hotkeys = config::Load(hotkey_file, options);

	EXPECT_EQ("edit/line/split/before", hotkeys->ScanExact("Default", "Ctrl-D"));
	auto backup = hotkey_file;
	backup += ".3_1";
	ASSERT_TRUE(std::filesystem::exists(backup));
	EXPECT_EQ(legacy, Read(backup));
	EXPECT_EQ(std::string::npos, Read(hotkey_file).find("modifiers"));
	hotkeys.reset();
	auto reloaded = config::Load(hotkey_file, options);
	EXPECT_EQ("edit/line/split/before", reloaded->ScanExact("Default", "Ctrl-D"));
	EXPECT_EQ(legacy, Read(backup));
}

TEST_F(hotkey_config, failed_migration_write_keeps_markers_pending_and_allows_retry) {
	auto blocker = directory / "blocked";
	{
		std::ofstream stream(blocker);
		stream << "not a directory";
		ASSERT_TRUE(stream.good());
	}
	auto blocked_file = blocker / "hotkey.json";
	EXPECT_THROW(static_cast<void>(config::Load(blocked_file, options)), agi::Exception);
	EXPECT_EQ(std::vector<std::string>{"seed"}, options.Get("App/Hotkey Migrations")->GetListString());
	EXPECT_EQ("not a directory", Read(blocker));
	ASSERT_TRUE(std::filesystem::remove(blocker));
	ASSERT_TRUE(std::filesystem::create_directory(blocker));

	auto hotkeys = config::Load(blocked_file, options);

	EXPECT_EQ("edit/line/split/before", hotkeys->ScanExact("Default", "Ctrl-D"));
	EXPECT_EQ(CompletedMigrations(), options.Get("App/Hotkey Migrations")->GetListString());
}

TEST(hotkey_chord, modifiers_follow_the_existing_primary_alt_shift_order) {
	EXPECT_EQ("K", config::FormatChord("K", {}));
	EXPECT_EQ("Ctrl-K", config::FormatChord("K", {.primary = true}));
	EXPECT_EQ("Alt-K", config::FormatChord("K", {.alt = true}));
	EXPECT_EQ("Shift-K", config::FormatChord("K", {.shift = true}));
	EXPECT_EQ("Ctrl-Alt-K", config::FormatChord("K", {.primary = true, .alt = true}));
	EXPECT_EQ("Ctrl-Shift-K", config::FormatChord("K", {.primary = true, .shift = true}));
	EXPECT_EQ("Alt-Shift-K", config::FormatChord("K", {.alt = true, .shift = true}));
	EXPECT_EQ("Ctrl-Alt-Shift-K", config::FormatChord("K", {.primary = true, .alt = true, .shift = true}));
}

TEST(hotkey_chord, key_names_keep_case_keypad_mouse_and_punctuation_distinctions) {
	EXPECT_EQ("Ctrl-Enter", config::FormatChord("Enter", {.primary = true}));
	EXPECT_EQ("Ctrl-KP_Enter", config::FormatChord("KP_Enter", {.primary = true}));
	EXPECT_EQ("KP_Tab", config::FormatChord("KP_Tab", {}));
	EXPECT_EQ("KP_TAB", config::FormatChord("KP_TAB", {}));
	EXPECT_EQ("KP_insert", config::FormatChord("KP_insert", {}));
	EXPECT_EQ("Ctrl-z", config::FormatChord("z", {.primary = true}));
	EXPECT_EQ("Ctrl--", config::FormatChord("-", {.primary = true}));
	EXPECT_EQ("Shift-Plus", config::FormatChord("Plus", {.shift = true}));
	EXPECT_EQ("Alt-MouseBack", config::FormatChord("MouseBack", {.alt = true}));
	EXPECT_EQ("MouseForward", config::FormatChord("MouseForward", {}));
	EXPECT_EQ("", config::FormatChord("", {}));
	EXPECT_EQ("Ctrl-", config::FormatChord("", {.primary = true}));
}
