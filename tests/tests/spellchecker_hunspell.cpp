#include <main.h>

#include "../../src/options.h"
#include "../../src/spellchecker_hunspell.h"

#include <libaegisub/fs.h>
#include <libaegisub/path.h>

#include <algorithm>
#include <filesystem>
#include <utility>

class HunspellAvailability : public ::testing::Test {
	agi::Options options{"", R"({"Tool":{"Spell Checker":{"Language":""}},"Path":{"Dictionary":""}})", agi::Options::FLUSH_SKIP};
	agi::Path paths;
	agi::Options *previous_options = nullptr;
	agi::Path *previous_path = nullptr;
	agi::fs::path root;

	protected:
	void SetUp() override {
		root = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-spelling-%%%%%%%%");
		agi::fs::CreateDirectory(root);
		paths.SetToken("?user", root);
		paths.SetToken("?dictionary", root);
		previous_options = std::exchange(config::opt, &options);
		previous_path = std::exchange(config::path, &paths);
		SetDictionary("spell-checker-dictionaries");
	}

	void TearDown() override {
		config::opt = previous_options;
		config::path = previous_path;
		std::filesystem::remove_all(root);
	}

	void SetDictionary(char const *name) {
		auto path = agi::fs::path(AEGISUB_PROJECT_SOURCE_DIR) / "tests/smoke/fixtures/gacui" / name;
		options.Get("Path/Dictionary")->SetString(agi::fs::PathToString(path));
	}

	void SetLanguage(char const *language) {
		options.Get("Tool/Spell Checker/Language")->SetString(language);
	}
};

TEST_F(HunspellAvailability, distinguishes_disabled_and_missing_dictionary_from_checked_correct) {
	HunspellSpellChecker checker;
	EXPECT_FALSE(checker.IsAvailable());
	EXPECT_TRUE(checker.CheckWord("wrng"));
	SetLanguage("missing_inline_spelling_dictionary");
	EXPECT_FALSE(checker.IsAvailable());
	EXPECT_TRUE(checker.GetSuggestions("wrng").empty());
	SetLanguage("en_US");
	ASSERT_TRUE(checker.IsAvailable());
	EXPECT_TRUE(checker.CheckWord("correct"));
	EXPECT_FALSE(checker.CheckWord("wrng"));
	auto suggestions = checker.GetSuggestions("speling");
	EXPECT_NE(suggestions.end(), std::ranges::find(suggestions, "spelling"));
	EXPECT_TRUE(checker.GetSuggestions("qzxqzx").empty());
}

TEST_F(HunspellAvailability, language_changes_publish_current_dictionary_capability) {
	SetLanguage("en_US");
	HunspellSpellChecker checker;
	ASSERT_TRUE(checker.IsAvailable());
	EXPECT_FALSE(checker.CheckWord("typo"));
	SetLanguage("en_GB");
	ASSERT_TRUE(checker.IsAvailable());
	EXPECT_TRUE(checker.CheckWord("typo"));
	SetLanguage("");
	EXPECT_FALSE(checker.IsAvailable());
	SetLanguage("en_US");
	ASSERT_TRUE(checker.IsAvailable());
	EXPECT_FALSE(checker.CheckWord("typo"));
}

TEST_F(HunspellAvailability, path_changes_wait_for_new_session_or_existing_language_reload) {
	SetLanguage("en_US");
	HunspellSpellChecker original;
	ASSERT_TRUE(original.IsAvailable());
	EXPECT_FALSE(original.CheckWord("wrng"));
	SetDictionary("spell-checker-dictionaries-next");
	EXPECT_TRUE(original.IsAvailable());
	EXPECT_FALSE(original.CheckWord("wrng"));
	HunspellSpellChecker next;
	ASSERT_TRUE(next.IsAvailable());
	EXPECT_TRUE(next.CheckWord("wrng"));
	SetLanguage("en_US");
	ASSERT_TRUE(original.IsAvailable());
	EXPECT_TRUE(original.CheckWord("wrng"));
}
