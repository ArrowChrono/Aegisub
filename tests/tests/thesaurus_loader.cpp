#include <main.h>

#include "../../src/options.h"
#include "../../src/thesaurus.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/path.h>

#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {
class MainPublications {
	std::mutex mutex;
	std::condition_variable changed;
	std::deque<agi::dispatch::Thunk> pending;
	bool closing = false;

	public:
	void Post(agi::dispatch::Thunk thunk) {
		{
			std::scoped_lock lock(mutex);
			if (!closing) {
				pending.emplace_back(std::move(thunk));
				changed.notify_all();
				return;
			}
		}
		thunk();
	}

	bool WaitFor(std::size_t count) {
		std::unique_lock lock(mutex);
		return changed.wait_for(lock, std::chrono::seconds(5), [&] { return pending.size() >= count; }) && pending.size() == count;
	}

	std::size_t Size() {
		std::scoped_lock lock(mutex);
		return pending.size();
	}

	void Run(bool newest = false) {
		agi::dispatch::Thunk thunk;
		{
			std::scoped_lock lock(mutex);
			if (pending.empty())
				throw std::logic_error("No thesaurus publication is pending");
			if (newest) {
				thunk = std::move(pending.back());
				pending.pop_back();
			}
			else {
				thunk = std::move(pending.front());
				pending.pop_front();
			}
		}
		thunk();
	}

	std::deque<agi::dispatch::Thunk> Close() {
		std::scoped_lock lock(mutex);
		closing = true;
		return std::move(pending);
	}
};

class ThesaurusLoaderTest : public ::testing::Test {
	agi::Options options{"", R"({"Path":{"Dictionary":"?user/dictionaries"},"Tool":{"Thesaurus":{"Language":""}}})", agi::Options::FLUSH_SKIP};
	agi::Path paths;
	agi::Options *previous_options = config::opt;
	agi::Path *previous_path = config::path;
	agi::fs::path root;
	bool dispatch_initialized = false;

	void WriteDictionary(std::string const& language, std::string const& body, std::string const& encoding = "UTF-8") {
		std::ofstream index(root / "dictionaries" / ("th_" + language + ".idx"), std::ios::binary);
		index.exceptions(std::ios::badbit | std::ios::failbit);
		index << encoding << "\n1\norbit|" << encoding.size() + 1 << '\n';
		index.close();
		std::ofstream data(root / "dictionaries" / ("th_" + language + ".dat"), std::ios::binary);
		data.exceptions(std::ios::badbit | std::ios::failbit);
		data << encoding << '\n'
			 << body;
		data.close();
	}

	protected:
	using State = Thesaurus::State;

	std::shared_ptr<MainPublications> publications = std::make_shared<MainPublications>();
	std::unique_ptr<Thesaurus> thesaurus;

	void SetUp() override {
		root = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-thesaurus-loader-%%%%%%%%");
		agi::fs::CreateDirectory(root / "dictionaries");
		agi::fs::CreateDirectory(root / "data" / "dictionaries");
		agi::fs::CreateDirectory(root / "empty-dictionaries");
		WriteDictionary("en_US", "orbit|2\n(noun)|orbit|course|flight path\n(verb)|orbit|circle|travel around\n");
		WriteDictionary("en_GB", "orbit|1\n(noun)|orbit|trajectory\n");
		WriteDictionary("bad_encoding", "orbit|1\n(noun)|orbit|unusable\n", "AEGISUB-UNSUPPORTED-ENCODING");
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
		if (dispatch_initialized)
			agi::dispatch::Shutdown();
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

TEST_F(ThesaurusLoaderTest, state_distinguishes_unavailable_loading_and_ready) {
	StartLoad("");
	EXPECT_EQ(State::Unavailable, thesaurus->GetState());
	std::vector<State> states;
	auto const main_thread = std::this_thread::get_id();
	agi::signal::Connection connection = thesaurus->AddStateChangedListener([&] {
		ASSERT_EQ(main_thread, std::this_thread::get_id());
		states.push_back(thesaurus->GetState());
	});

	OPT_SET("Tool/Thesaurus/Language")->SetString("zz_ZZ");
	EXPECT_EQ(State::Unavailable, thesaurus->GetState());
	EXPECT_TRUE(thesaurus->Lookup("orbit").empty());
	EXPECT_TRUE(states.empty());
	EXPECT_EQ(0U, publications->Size());
	OPT_SET("Tool/Thesaurus/Language")->SetString("en_US");
	EXPECT_EQ(State::Loading, thesaurus->GetState());
	EXPECT_TRUE(thesaurus->Lookup("orbit").empty());
	ASSERT_TRUE(publications->WaitFor(1));
	EXPECT_EQ((std::vector<State>{State::Loading}), states);
	publications->Run();
	EXPECT_EQ(State::Ready, thesaurus->GetState());
	EXPECT_EQ((std::vector<State>{State::Loading, State::Ready}), states);
	EXPECT_FALSE(thesaurus->Lookup("orbit").empty());
	EXPECT_TRUE(thesaurus->Lookup("qzxqzx").empty());
	EXPECT_EQ(State::Ready, thesaurus->GetState());
	EXPECT_EQ((std::vector<State>{State::Loading, State::Ready}), states);
	EXPECT_EQ(0U, publications->Size());
}

TEST_F(ThesaurusLoaderTest, failed_load_notifies_unavailable_on_ui_thread) {
	StartLoad("");
	std::vector<State> states;
	auto const main_thread = std::this_thread::get_id();
	agi::signal::Connection connection = thesaurus->AddStateChangedListener([&] {
		ASSERT_EQ(main_thread, std::this_thread::get_id());
		states.push_back(thesaurus->GetState());
	});
	OPT_SET("Tool/Thesaurus/Language")->SetString("bad_encoding");
	EXPECT_EQ(State::Loading, thesaurus->GetState());
	ASSERT_TRUE(publications->WaitFor(1));
	EXPECT_EQ((std::vector<State>{State::Loading}), states);
	publications->Run();
	EXPECT_EQ(State::Unavailable, thesaurus->GetState());
	EXPECT_TRUE(thesaurus->Lookup("orbit").empty());
	EXPECT_EQ((std::vector<State>{State::Loading, State::Unavailable}), states);
	EXPECT_EQ(0U, publications->Size());
}

TEST_F(ThesaurusLoaderTest, loading_listener_can_disable_pending_request) {
	StartLoad("");
	std::vector<State> states;
	auto const main_thread = std::this_thread::get_id();
	agi::signal::Connection connection = thesaurus->AddStateChangedListener([&] {
		ASSERT_EQ(main_thread, std::this_thread::get_id());
		auto const state = thesaurus->GetState();
		states.push_back(state);
		if (state == State::Loading)
			OPT_SET("Tool/Thesaurus/Language")->SetString("");
	});
	OPT_SET("Tool/Thesaurus/Language")->SetString("en_US");
	EXPECT_EQ(State::Unavailable, thesaurus->GetState());
	EXPECT_EQ((std::vector<State>{State::Loading, State::Unavailable}), states);
	ASSERT_TRUE(publications->WaitFor(1));
	publications->Run();
	EXPECT_EQ(State::Unavailable, thesaurus->GetState());
	EXPECT_TRUE(thesaurus->Lookup("orbit").empty());
	EXPECT_EQ((std::vector<State>{State::Loading, State::Unavailable}), states);
	EXPECT_EQ(0U, publications->Size());
}

TEST_F(ThesaurusLoaderTest, loading_listener_can_replace_pending_request) {
	StartLoad("");
	std::vector<State> states;
	auto const main_thread = std::this_thread::get_id();
	agi::signal::Connection connection = thesaurus->AddStateChangedListener([&] {
		ASSERT_EQ(main_thread, std::this_thread::get_id());
		auto const state = thesaurus->GetState();
		states.push_back(state);
		if (state == State::Loading)
			OPT_SET("Tool/Thesaurus/Language")->SetString("en_GB");
	});
	OPT_SET("Tool/Thesaurus/Language")->SetString("en_US");
	EXPECT_EQ(State::Loading, thesaurus->GetState());
	EXPECT_EQ((std::vector<State>{State::Loading}), states);
	ASSERT_TRUE(publications->WaitFor(2));
	publications->Run();
	publications->Run();
	EXPECT_EQ(State::Ready, thesaurus->GetState());
	EXPECT_EQ((std::vector<Thesaurus::Entry>{{"(noun) orbit", {"trajectory"}}}), thesaurus->Lookup("orbit"));
	EXPECT_EQ((std::vector<State>{State::Loading, State::Ready}), states);
	EXPECT_EQ(0U, publications->Size());
}

TEST_F(ThesaurusLoaderTest, stale_failed_load_does_not_clear_new_ready_state) {
	StartLoad("");
	std::vector<State> states;
	auto const main_thread = std::this_thread::get_id();
	agi::signal::Connection connection = thesaurus->AddStateChangedListener([&] {
		ASSERT_EQ(main_thread, std::this_thread::get_id());
		states.push_back(thesaurus->GetState());
	});
	OPT_SET("Tool/Thesaurus/Language")->SetString("bad_encoding");
	ASSERT_TRUE(publications->WaitFor(1));
	OPT_SET("Tool/Thesaurus/Language")->SetString("en_GB");
	ASSERT_TRUE(publications->WaitFor(2));
	EXPECT_EQ((std::vector<State>{State::Loading}), states);
	publications->Run(true);
	EXPECT_EQ(State::Ready, thesaurus->GetState());
	EXPECT_EQ((std::vector<State>{State::Loading, State::Ready}), states);
	publications->Run();
	EXPECT_EQ(State::Ready, thesaurus->GetState());
	EXPECT_EQ((std::vector<Thesaurus::Entry>{{"(noun) orbit", {"trajectory"}}}), thesaurus->Lookup("orbit"));
	EXPECT_EQ((std::vector<State>{State::Loading, State::Ready}), states);
	EXPECT_EQ(0U, publications->Size());
}

TEST_F(ThesaurusLoaderTest, retired_owner_does_not_notify_pending_state) {
	StartLoad("");
	int notifications = 0;
	auto const main_thread = std::this_thread::get_id();
	agi::signal::Connection connection = thesaurus->AddStateChangedListener([&] {
		ASSERT_EQ(main_thread, std::this_thread::get_id());
		++notifications;
	});
	OPT_SET("Tool/Thesaurus/Language")->SetString("en_US");
	ASSERT_TRUE(publications->WaitFor(1));
	ASSERT_EQ(1, notifications);
	thesaurus.reset();
	EXPECT_EQ(1, notifications);
	publications->Run();
	EXPECT_EQ(1, notifications);
	EXPECT_EQ(0U, publications->Size());
}

TEST_F(ThesaurusLoaderTest, dictionary_path_change_only_invalidates_language_cache) {
	StartLoad("en_US");
	ASSERT_TRUE(publications->WaitFor(1));
	std::vector<State> states;
	auto const main_thread = std::this_thread::get_id();
	agi::signal::Connection connection = thesaurus->AddStateChangedListener([&] {
		ASSERT_EQ(main_thread, std::this_thread::get_id());
		states.push_back(thesaurus->GetState());
	});
	EXPECT_EQ((std::vector<std::string>{"bad_encoding", "en_GB", "en_US"}), thesaurus->GetLanguageList());
	OPT_SET("Path/Dictionary")->SetString("?user/empty-dictionaries");
	EXPECT_TRUE(thesaurus->GetLanguageList().empty());
	EXPECT_EQ(State::Loading, thesaurus->GetState());
	EXPECT_TRUE(states.empty());
	EXPECT_EQ(1U, publications->Size());
	publications->Run();
	EXPECT_EQ(State::Ready, thesaurus->GetState());
	EXPECT_EQ((std::vector<State>{State::Ready}), states);
	auto const loaded = thesaurus->Lookup("orbit");
	ASSERT_FALSE(loaded.empty());
	OPT_SET("Path/Dictionary")->SetString("?user/dictionaries");
	EXPECT_EQ((std::vector<std::string>{"bad_encoding", "en_GB", "en_US"}), thesaurus->GetLanguageList());
	OPT_SET("Path/Dictionary")->SetString("?user/empty-dictionaries");
	EXPECT_TRUE(thesaurus->GetLanguageList().empty());
	EXPECT_EQ(State::Ready, thesaurus->GetState());
	EXPECT_EQ(loaded, thesaurus->Lookup("orbit"));
	EXPECT_EQ((std::vector<State>{State::Ready}), states);
	OPT_SET("Tool/Thesaurus/Language")->SetString("en_GB");
	EXPECT_EQ(State::Unavailable, thesaurus->GetState());
	EXPECT_TRUE(thesaurus->Lookup("orbit").empty());
	EXPECT_EQ((std::vector<State>{State::Ready, State::Unavailable}), states);
	EXPECT_EQ(0U, publications->Size());
}

TEST_F(ThesaurusLoaderTest, state_listener_exception_propagates_without_changing_ready_state) {
	StartLoad("");
	std::vector<State> states;
	auto const main_thread = std::this_thread::get_id();
	agi::signal::Connection connection = thesaurus->AddStateChangedListener([&] {
		ASSERT_EQ(main_thread, std::this_thread::get_id());
		auto const state = thesaurus->GetState();
		states.push_back(state);
		if (state == State::Ready)
			throw agi::InternalError("state listener failure");
	});
	OPT_SET("Tool/Thesaurus/Language")->SetString("en_US");
	ASSERT_TRUE(publications->WaitFor(1));
	publications->Run();
	EXPECT_EQ(State::Ready, thesaurus->GetState());
	ASSERT_TRUE(publications->WaitFor(1));
	try {
		publications->Run();
		FAIL() << "The state listener exception was not propagated";
	}
	catch (agi::InternalError const& error) {
		EXPECT_EQ("state listener failure", error.GetMessage());
	}
	EXPECT_EQ(State::Ready, thesaurus->GetState());
	EXPECT_FALSE(thesaurus->Lookup("orbit").empty());
	EXPECT_EQ((std::vector<State>{State::Loading, State::Ready}), states);
	EXPECT_EQ(0U, publications->Size());
}

TEST_F(ThesaurusLoaderTest, retired_pending_publication_does_not_block_background_shutdown) {
	StartLoad("en_US");
	ASSERT_TRUE(publications->WaitFor(1));
	thesaurus.reset();
	auto shutdown = std::async(std::launch::async, [] { agi::dispatch::Shutdown(); });
	auto const before_pump = shutdown.wait_for(std::chrono::seconds(5));
	EXPECT_EQ(std::future_status::ready, before_pump);
	EXPECT_EQ(1U, publications->Size());
	publications->Run();
	shutdown.get();
	EXPECT_EQ(0U, publications->Size());
}
}
