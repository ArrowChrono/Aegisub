#include <main.h>
#include "../../src/font_usage_inventory_watcher.h"
#include "../../src/watched_file.h"
#include <libaegisub/dispatch.h>
#include <libaegisub/fs.h>

#ifdef _WIN32
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;
class NativeFileWatchTest : public ::testing::Test {
	std::mutex mutex;
	std::condition_variable changed;
	std::deque<agi::dispatch::Thunk> queue;
	std::thread::id main_thread = std::this_thread::get_id();

	protected:
	std::filesystem::path root;
	void SetUp() override {
		root = std::filesystem::temp_directory_path() / ("aegisub-native-watch-" + std::to_string(Clock::now().time_since_epoch().count()));
		std::filesystem::create_directories(root / "sources");
		agi::dispatch::Init([this](agi::dispatch::Thunk task) {
            { std::scoped_lock lock(mutex); queue.push_back(std::move(task)); }
            changed.notify_all(); }, [this] { return std::this_thread::get_id() == main_thread; }, [this] { return Pump(); });
	}
	void TearDown() override {
		Pump();
		agi::dispatch::Init([](agi::dispatch::Thunk const&) {}, [] { return false; }, [] { return std::size_t{0}; });
		auto const temporary = std::filesystem::canonical(std::filesystem::temp_directory_path());
		auto const resolved = std::filesystem::canonical(root);
		ASSERT_EQ(temporary, resolved.parent_path());
		ASSERT_TRUE(root.filename().native().starts_with(std::filesystem::path("aegisub-native-watch-").native()));
		std::error_code error;
		std::filesystem::remove_all(resolved, error);
		EXPECT_FALSE(error) << error.message();
	}
	std::size_t Pump() {
		std::deque<agi::dispatch::Thunk> tasks;
		{
			std::scoped_lock lock(mutex);
			tasks.swap(queue);
		}
		for (auto& task : tasks) task();
		return tasks.size();
	}
	bool WaitForQueued(Clock::time_point deadline) {
		std::unique_lock lock(mutex);
		return changed.wait_until(lock, deadline, [this] { return !queue.empty(); });
	}
	template <class Predicate>
	bool Until(Clock::time_point deadline, Predicate predicate) {
		while (Clock::now() < deadline) {
			Pump();
			if (predicate()) return true;
			WaitForQueued(std::min(deadline, Clock::now() + std::chrono::milliseconds(20)));
		}
		Pump();
		return predicate();
	}
	void PumpFor(std::chrono::milliseconds duration) {
		auto const deadline = Clock::now() + duration;
		while (Clock::now() < deadline) {
			Pump();
			WaitForQueued(std::min(deadline, Clock::now() + std::chrono::milliseconds(20)));
		}
		Pump();
	}
	static void Write(std::filesystem::path const& path, std::string const& value) {
		std::ofstream output(path, std::ios::binary | std::ios::trunc);
		output.exceptions(std::ios::badbit | std::ios::failbit);
		output << value;
		output.close();
	}
};
class Listener final : public FileSystemWatcherListener {
	public:
	std::vector<FileSystemWatchEvent> events;
	std::vector<std::string> errors;
	void OnFileSystemWatchEvent(FileSystemWatchEvent const& event) override { events.push_back(event); }
	void OnFileSystemWatchError(std::string const& error) override { errors.push_back(error); }
};
TEST_F(NativeFileWatchTest, ancestor_evidence_writes_retain_named_child_identity) {
	Listener listener;
	auto backend = CreateWinFileSystemWatcherBackend();
	ASSERT_TRUE(backend->WatchDirectory(root, &listener));
	auto const evidence = root / "observation.json";
	Write(evidence, "first observation");
	ASSERT_TRUE(Until(Clock::now() + std::chrono::seconds(3), [&] {
		return std::ranges::any_of(listener.events, [&](auto const& event) { return event.path == evidence; });
	}));
	backend->Reset();
	Pump();
	EXPECT_TRUE(listener.errors.empty());
	ASSERT_FALSE(listener.events.empty());
	for (auto const& event : listener.events) {
		EXPECT_EQ(evidence, event.path);
		EXPECT_NE(FileSystemWatchEventKind::Invalidated, event.kind);
	}
}
TEST_F(NativeFileWatchTest, inventory_ignores_ancestor_artifacts_and_updates_for_actual_source) {
	auto const source = root / "sources";
	auto const input = source / "input.ass";
	Write(input, "saved source");
	int scans = 0;
	std::vector<std::string> errors;
	FontUsageInventoryWatcher watcher([&] { ++scans; }, [&](auto const& error) { errors.push_back(error); }, CreateWinFileSystemWatcherBackend);
	watcher.SetSources({source}, false);
	ASSERT_TRUE(watcher.UpdateDirectories({root, source}));
	for (int i = 0; i < 3; ++i) Write(root / ("observation-" + std::to_string(i) + ".json"), "independent raw evidence");
	ASSERT_TRUE(WaitForQueued(Clock::now() + std::chrono::seconds(3)));
	PumpFor(std::chrono::milliseconds(400));
	EXPECT_EQ(0, scans);
	EXPECT_TRUE(errors.empty());
	Write(input, "changed saved source");
	ASSERT_TRUE(Until(Clock::now() + std::chrono::seconds(3), [&] { return scans != 0; }));
	PumpFor(std::chrono::milliseconds(400));
	watcher.Stop();
	EXPECT_EQ(1, scans);
	EXPECT_TRUE(errors.empty());
}
TEST_F(NativeFileWatchTest, reset_expires_queued_delivery_before_rebinding_listener) {
	Listener previous, current;
	auto backend = CreateWinFileSystemWatcherBackend();
	ASSERT_TRUE(backend->WatchDirectory(root, &previous));
	Write(root / "old-observation.json", "old generation");
	ASSERT_TRUE(WaitForQueued(Clock::now() + std::chrono::seconds(3)));
	backend->Reset();
	ASSERT_TRUE(backend->WatchDirectory(root / "sources", &current));
	Pump();
	EXPECT_TRUE(previous.events.empty());
	EXPECT_TRUE(previous.errors.empty());
	EXPECT_TRUE(current.events.empty());
	auto const input = root / "sources" / "current.ass";
	Write(input, "new generation");
	ASSERT_TRUE(Until(Clock::now() + std::chrono::seconds(3), [&] { return !current.events.empty(); }));
	backend->Reset();
	Pump();
	EXPECT_TRUE(previous.events.empty());
	EXPECT_TRUE(previous.errors.empty());
	EXPECT_TRUE(current.errors.empty());
	for (auto const& event : current.events) EXPECT_EQ(input, event.path);
}
}
#endif
