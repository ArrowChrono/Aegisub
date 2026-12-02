#include <main.h>
#include <main_publications.h>

#include "../../src/include/aegisub/spellchecker.h"
#include "../../src/options.h"

#include <libaegisub/fs.h>
#include <libaegisub/path.h>
#include <libaegisub/spellchecker.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <thread>

namespace {
class HunspellLoaderTest : public ::testing::Test {
	agi::Options options{"", R"({"Path":{"Dictionary":"?user/dictionaries"},"Tool":{"Spell Checker":{"Language":"en_US"}}})", agi::Options::FLUSH_SKIP};
	agi::Path paths;
	agi::Options *previous_options = config::opt;
	agi::Path *previous_path = config::path;

	protected:
	agi::fs::path root = agi::fs::UniquePath(std::filesystem::temp_directory_path() / agi::fs::PathFromString("aegisub-hunspell-\xe8\xa9\x9e-%%%%%%%%"));
	MainPublications publications;
	std::unique_ptr<agi::SpellChecker> checker;

	void Write(std::string const& name, std::string const& contents) {
		std::ofstream file;
		file.exceptions(std::ios::badbit | std::ios::failbit);
		file.open(root / "dictionaries" / name, std::ios::binary);
		file << contents;
		file.close();
	}

	void SetUp() override {
		agi::fs::CreateDirectory(root / "dictionaries");
		Write("en_US.aff", "SET UTF-8\nTRY abcdefghijklmnopqrstuvwxyz\n");
		Write("en_US.dic", "2\nhello\ncolor\n");
		Write("en_GB.aff", "SET UTF-8\n");
		Write("en_GB.dic", "2\nhello\ncolour\n");
		paths.SetToken("?user", root);
		paths.SetToken("?dictionary", root / "packaged");
		config::opt = &options;
		config::path = &paths;
		agi::dispatch::Init([this](agi::dispatch::Thunk thunk) { publications.Post(std::move(thunk)); },
							[id = std::this_thread::get_id()] { return std::this_thread::get_id() == id; });
		checker = SpellCheckerFactory::GetSpellChecker();
	}

	void TearDown() override {
		checker.reset();
		for (auto& publish : publications.Close()) {
			EXPECT_NO_THROW(publish());
		}
		agi::dispatch::Shutdown();
		InitTestDispatch();
		config::opt = previous_options;
		config::path = previous_path;
		std::filesystem::remove_all(root);
	}

	static void TearDownTestSuite() {
		EXPECT_TRUE(agi::dispatch::IsMainThread());
		agi::dispatch::Main().Async([] { EXPECT_TRUE(agi::dispatch::IsMainThread()); });
		EXPECT_GT(agi::dispatch::RunMainJobsForTests(), 0U);
	}

	void SetLanguage(std::string const& language) {
		OPT_SET("Tool/Spell Checker/Language")->SetString(language);
	}
};

TEST_F(HunspellLoaderTest, checks_words_only_after_dictionary_publication) {
	using State = agi::SpellChecker::State;
	std::vector<State> states;
	auto main = std::this_thread::get_id();
	agi::signal::Connection connection = checker->AddDictionaryChangedListener([&] {
		EXPECT_EQ(main, std::this_thread::get_id());
		states.push_back(checker->GetState());
	});
	EXPECT_EQ(State::Loading, checker->GetState());
	EXPECT_TRUE(checker->GetSuggestions("helo").empty());
	EXPECT_FALSE(checker->CanAddWord("mispeling"));
	ASSERT_TRUE(checker->CheckWord("mispeling"));
	ASSERT_TRUE(publications.WaitFor(1));
	publications.Run();
	EXPECT_FALSE(checker->CheckWord("mispeling"));
	EXPECT_TRUE(checker->CheckWord("hello"));
	EXPECT_EQ(std::vector<State>{State::Ready}, states);
	auto suggestions = checker->GetSuggestions("helo");
	EXPECT_NE(suggestions.end(), std::ranges::find(suggestions, "hello"));
}

TEST_F(HunspellLoaderTest, older_publication_cannot_replace_new_language) {
	ASSERT_TRUE(publications.WaitFor(1));
	SetLanguage("en_GB");
	ASSERT_TRUE(publications.WaitFor(2));
	publications.Run(true);
	publications.Run();
	EXPECT_TRUE(checker->CheckWord("colour"));
	EXPECT_FALSE(checker->CheckWord("color"));
}

TEST_F(HunspellLoaderTest, disabling_discards_the_pending_dictionary_and_its_custom_words) {
	ASSERT_TRUE(publications.WaitFor(1));
	publications.Run();
	checker->AddWord("moonword");
	ASSERT_TRUE(checker->CanRemoveWord("moonword"));
	SetLanguage("en_US");
	ASSERT_TRUE(publications.WaitFor(1));
	SetLanguage("");
	publications.Run();
	EXPECT_EQ(agi::SpellChecker::State::Disabled, checker->GetState());
	EXPECT_FALSE(checker->CanRemoveWord("moonword"));
	EXPECT_FALSE(checker->CanAddWord("otherword"));
	EXPECT_TRUE(checker->GetSuggestions("helo").empty());
}

TEST_F(HunspellLoaderTest, custom_word_updates_supersede_other_checkers_pending_snapshots) {
	ASSERT_TRUE(publications.WaitFor(1));
	publications.Run();
	auto other = SpellCheckerFactory::GetSpellChecker();
	ASSERT_TRUE(publications.WaitFor(1));
	checker->AddWord("moonword");
	ASSERT_TRUE(publications.WaitFor(2));
	publications.Run(true);
	publications.Run();
	EXPECT_TRUE(other->CanRemoveWord("moonword"));
	EXPECT_TRUE(other->CheckWord("moonword"));
	other->RemoveWord("moonword");
	EXPECT_EQ(agi::SpellChecker::State::Loading, checker->GetState());
	ASSERT_TRUE(publications.WaitFor(1));
	publications.Run();
	EXPECT_FALSE(checker->CanRemoveWord("moonword"));
	EXPECT_FALSE(checker->CheckWord("moonword"));
}

TEST_F(HunspellLoaderTest, failed_load_rejects_older_success_and_can_recover) {
	ASSERT_TRUE(publications.WaitFor(1));
	Write("broken.aff", "SET UTF-8\n");
	Write("broken.dic", "missing word count\nword\n");
	SetLanguage("broken");
	ASSERT_TRUE(publications.WaitFor(2));
	publications.Run(true);
	publications.Run();
	EXPECT_EQ(agi::SpellChecker::State::Failed, checker->GetState());
	EXPECT_FALSE(checker->CanAddWord("word"));
	SetLanguage("missing");
	ASSERT_TRUE(publications.WaitFor(1));
	publications.Run();
	EXPECT_EQ(agi::SpellChecker::State::Failed, checker->GetState());
	SetLanguage("en_GB");
	ASSERT_TRUE(publications.WaitFor(1));
	publications.Run();
	EXPECT_EQ(agi::SpellChecker::State::Ready, checker->GetState());
	EXPECT_TRUE(checker->CheckWord("colour"));
	EXPECT_FALSE(checker->CheckWord("color"));
}

TEST_F(HunspellLoaderTest, discarded_native_word_table_fails_even_with_a_valid_header) {
	ASSERT_TRUE(publications.WaitFor(1));
	publications.Run();
	Write("en_US.dic", "2\nhello\n" + std::string(256, 'x') + "\n");
	SetLanguage("en_US");
	ASSERT_TRUE(publications.WaitFor(1));
	publications.Run();
	EXPECT_EQ(agi::SpellChecker::State::Failed, checker->GetState());
	EXPECT_FALSE(checker->CanAddWord("hello"));
}

TEST_F(HunspellLoaderTest, dictionary_flags_and_long_morphology_remain_usable) {
	ASSERT_TRUE(publications.WaitFor(1));
	publications.Run();
	Write("en_US.aff", "SET UTF-8\nIGNORE \xc2\xb7\nNEEDAFFIX X\nSFX S Y 1\nSFX S 0 s .\n");
	std::string word = "hello";
	for (int i = 0; i < 140; ++i) word += "\xc2\xb7";
	Write("en_US.dic", "2\nbook/XS\tpo:" + std::string(300, 'n') + "\n" + word + "\n");
	SetLanguage("en_US");
	ASSERT_TRUE(publications.WaitFor(1));
	publications.Run();
	EXPECT_EQ(agi::SpellChecker::State::Ready, checker->GetState());
	EXPECT_FALSE(checker->CheckWord("book"));
	EXPECT_TRUE(checker->CheckWord("books"));
	EXPECT_TRUE(checker->CheckWord("hello"));
}

TEST_F(HunspellLoaderTest, destroyed_checker_does_not_notify_on_late_publication) {
	ASSERT_TRUE(publications.WaitFor(1));
	int notifications = 0;
	checker->AddDictionaryChangedListener([&] { ++notifications; });
	checker.reset();
	publications.Run();
	EXPECT_EQ(0, notifications);
}
}
