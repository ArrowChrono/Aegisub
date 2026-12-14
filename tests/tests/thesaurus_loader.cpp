#include <main.h>
#include <main_publications.h>

#include "../../src/options.h"
#include "../../src/thesaurus.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/fs.h>
#include <libaegisub/path.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {
class ThesaurusLoaderTest : public TestWithCustomDispatch {
	agi::Options options{"", R"({"Path":{"Dictionary":"?user/dictionaries"},"Tool":{"Thesaurus":{"Language":""}}})", agi::Options::FLUSH_SKIP};
	agi::Path paths;
	agi::Options *previous_options = config::opt;
	agi::Path *previous_path = config::path;
	bool dispatch_initialized = false;

	void WriteDictionary(std::string const& language, std::string const& body) {
		std::ofstream index(root / "dictionaries" / ("th_" + language + ".idx"), std::ios::binary);
		index.exceptions(std::ios::badbit | std::ios::failbit);
		index << "UTF-8\n1\norbit|6\n";
		index.close();
		std::ofstream data(root / "dictionaries" / ("th_" + language + ".dat"), std::ios::binary);
		data.exceptions(std::ios::badbit | std::ios::failbit);
		data << "UTF-8\n"
			 << body;
		data.close();
	}

	protected:
	agi::fs::path root;
	std::shared_ptr<MainPublications> publications = std::make_shared<MainPublications>();
	std::unique_ptr<Thesaurus> thesaurus;

	void SetUp() override {
		root = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-thesaurus-loader-%%%%%%%%");
		agi::fs::CreateDirectory(root / "dictionaries");
		agi::fs::CreateDirectory(root / "data" / "dictionaries");
		WriteDictionary("en_US", "orbit|2\n(noun)|orbit|course|flight path\n(verb)|orbit|circle|travel around\n");
		WriteDictionary("en_GB", "orbit|1\n(noun)|orbit|trajectory\n");
		paths.SetToken("?user", root);
		paths.SetToken("?data", root / "data");
		config::opt = &options;
		config::path = &paths;
		auto const main_thread = std::this_thread::get_id();
		agi::dispatch::Init([queue = publications](agi::dispatch::Thunk thunk) { queue->Post(std::move(thunk)); }, [main_thread] { return std::this_thread::get_id() == main_thread; }, [queue = publications] {
			std::size_t count = 0;
			while (queue->Size()) {
				queue->Run();
				++count;
			}
			return count; });
		dispatch_initialized = true;
	}

	void TearDown() override {
		thesaurus.reset();
		for (auto& publication : publications->Close())
			EXPECT_NO_THROW(publication());
		if (dispatch_initialized) {
			agi::dispatch::Shutdown();
			InitTestDispatch();
		}
		config::opt = previous_options;
		config::path = previous_path;
		if (!root.empty())
			std::filesystem::remove_all(root);
	}

	void StartLoad(std::string const& language) {
		OPT_SET("Tool/Thesaurus/Language")->SetString(language);
		thesaurus = std::make_unique<Thesaurus>();
	}
};

TEST_F(ThesaurusLoaderTest, lists_only_complete_pairs_and_prefers_the_user_dictionary) {
	auto const user = root / "dictionaries";
	auto const packaged = root / "data" / "dictionaries";
	std::filesystem::copy_file(user / "th_en_US.idx", user / "th_split.idx");
	std::filesystem::copy_file(user / "th_en_US.dat", packaged / "th_split.dat");
	std::filesystem::copy_file(user / "th_en_US.dat", user / "th_reverse.dat");
	std::filesystem::copy_file(user / "th_en_US.idx", packaged / "th_reverse.idx");
	for (auto const *ext : {".idx", ".dat"}) {
		auto const source = user / (std::string("th_en_GB") + ext);
		std::filesystem::copy_file(source, packaged / (std::string("th_en_US") + ext));
		std::filesystem::copy_file(source, packaged / (std::string("th_fallback") + ext));
	}
	std::filesystem::copy_file(user / "th_en_US.idx", user / "th_fallback.idx");

	StartLoad("en_US");
	EXPECT_EQ((std::vector<std::string>{"en_GB", "en_US", "fallback"}), thesaurus->GetLanguageList());
	ASSERT_TRUE(publications->WaitFor(1));
	publications->Run();
	EXPECT_EQ(2U, thesaurus->Lookup("orbit").size());
	OPT_SET("Tool/Thesaurus/Language")->SetString("fallback");
	ASSERT_TRUE(publications->WaitFor(1));
	publications->Run();
	EXPECT_EQ((std::vector<Thesaurus::Entry>{{"(noun) orbit", {"trajectory"}}}), thesaurus->Lookup("orbit"));
}

TEST_F(ThesaurusLoaderTest, valid_load_publishes_grouped_entries) {
	StartLoad("en_US");
	ASSERT_TRUE(publications->WaitFor(1));
	EXPECT_TRUE(thesaurus->Lookup("orbit").empty());
	publications->Run();
	EXPECT_EQ((std::vector<Thesaurus::Entry>{{"(noun) orbit", {"course", "flight path"}}, {"(verb) orbit", {"circle", "travel around"}}}), thesaurus->Lookup("ORBIT"));
	EXPECT_EQ(0u, publications->Size());
}

TEST_F(ThesaurusLoaderTest, pending_load_does_not_publish_after_disabling) {
	StartLoad("en_US");
	ASSERT_TRUE(publications->WaitFor(1));
	OPT_SET("Tool/Thesaurus/Language")->SetString("");
	EXPECT_TRUE(thesaurus->Lookup("orbit").empty());
	publications->Run();
	EXPECT_TRUE(thesaurus->Lookup("orbit").empty());
	EXPECT_EQ(0u, publications->Size());
}

TEST_F(ThesaurusLoaderTest, pending_load_does_not_publish_after_missing_language) {
	StartLoad("en_US");
	ASSERT_TRUE(publications->WaitFor(1));
	OPT_SET("Tool/Thesaurus/Language")->SetString("zz_ZZ");
	EXPECT_TRUE(thesaurus->Lookup("orbit").empty());
	publications->Run();
	EXPECT_TRUE(thesaurus->Lookup("orbit").empty());
	EXPECT_EQ(0u, publications->Size());
}

TEST_F(ThesaurusLoaderTest, new_language_rejects_older_pending_load) {
	StartLoad("en_US");
	ASSERT_TRUE(publications->WaitFor(1));
	OPT_SET("Tool/Thesaurus/Language")->SetString("en_GB");
	ASSERT_TRUE(publications->WaitFor(2));
	publications->Run(true);
	EXPECT_EQ((std::vector<Thesaurus::Entry>{{"(noun) orbit", {"trajectory"}}}), thesaurus->Lookup("orbit"));
	publications->Run();
	EXPECT_EQ((std::vector<Thesaurus::Entry>{{"(noun) orbit", {"trajectory"}}}), thesaurus->Lookup("orbit"));
	EXPECT_EQ(0u, publications->Size());
}

TEST_F(ThesaurusLoaderTest, destroyed_owner_discards_pending_publication) {
	StartLoad("en_US");
	ASSERT_TRUE(publications->WaitFor(1));
	auto lifetime = thesaurus->GetAsyncUiLifetime();
	thesaurus.reset();
	EXPECT_TRUE(lifetime.expired());
	StartLoad("en_GB");
	ASSERT_TRUE(publications->WaitFor(2));
	publications->Run();
	EXPECT_TRUE(thesaurus->Lookup("orbit").empty());
	publications->Run();
	EXPECT_EQ((std::vector<Thesaurus::Entry>{{"(noun) orbit", {"trajectory"}}}), thesaurus->Lookup("orbit"));
	EXPECT_EQ(0u, publications->Size());
}
}
