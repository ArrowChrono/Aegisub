#include <main.h>
#include "../support/controlled_directory_watch.h"
#include "../../src/file_watch/native_driver.h"
#include "../../src/font_usage_inventory_watcher.h"
#include "../../src/watched_file.h"
#include <libaegisub/fs.h>
#include <libaegisub/native_library.h>
#include <libaegisub/scope_exit.h>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#ifdef _WIN32
#include <windows.h>
#endif

namespace {
using namespace file_watch;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

TEST(directory_watch, revisions_and_cancellation_filter_queued_batches) {
	ControlledDirectoryWatch driver;
	int changes = 0;
	std::string diagnostic;
	Request files{.files = {"missing/subs/a.idx", "missing/subs/a.sub"}};
	auto first = file_watch::Subscribe(files, [](auto const&) { ADD_FAILURE() << "cancelled"; });
	auto second = file_watch::Subscribe(files, [&](Notice const& event) {
		if (event.dirty) ++changes;
		if (event.unavailable) diagnostic = event.diagnostic;
	});
	ASSERT_EQ(2U, driver.active.size());
	ASSERT_EQ(2U, driver.active.at(1).files.size());
	EXPECT_TRUE(driver.active.at(1).files.front().is_absolute());
	driver.receive({{.id = 1, .revision = 1, .dirty = true}, {.id = 2, .revision = 1, .dirty = true}});
	first.Cancel();
	ASSERT_EQ(1U, driver.active.size());
	second.Update({.files = {"next.ass", "unavailable/style.ass"}});
	ASSERT_EQ(1U, driver.queue.size());
	driver.Deliver();
	EXPECT_EQ(0, changes);
	driver.receive({{.id = 2, .revision = 2, .unavailable = true, .diagnostic = "unavailable"}, {.id = 2, .revision = 2, .dirty = true}});
	driver.Deliver();
	EXPECT_EQ(1, changes);
	EXPECT_EQ("unavailable", diagnostic);
	auto moved = std::move(second);
	second.Cancel();
	EXPECT_EQ(1U, driver.active.size());
	moved.Cancel();
	EXPECT_TRUE(driver.active.empty());
}

class MainQueue {
	std::mutex mutex;
	std::condition_variable ready;
	std::deque<std::function<void()>> queue;

	public:
	Post post = [this](auto task) {
		std::scoped_lock lock(mutex);
		queue.push_back(std::move(task));
		ready.notify_one();
	};
	bool Wait(std::chrono::milliseconds timeout = 3s) {
		std::unique_lock lock(mutex);
		return ready.wait_for(lock, timeout, [&] { return !queue.empty(); });
	}
	bool Run(std::chrono::milliseconds timeout = 3s) {
		if (!Wait(timeout)) return false;
		std::unique_lock lock(mutex);
		auto task = std::move(queue.front());
		queue.pop_front();
		lock.unlock();
		task();
		return true;
	}
};

TEST(directory_watch_native, negotiation_and_bad_input) {
	EXPECT_THROW(LoadWatchApi("missing-aegisub-watch-test"), std::runtime_error);
#ifdef AEGISUB_STATIC_RUNTIME
	auto get = aegisub_watch_get_api;
#else
	auto lib = agi::native::Library::Load("Aegisub.Runtime");
	auto pin = agi::make_scope_exit([&] { lib.ReleaseHandle(); });
	auto get = lib.ResolveSymbol<GetWatchApi>("aegisub_watch_get_api");
#endif
	WatchApi api{};
	EXPECT_EQ(2, get(2, &api));
	--api.size;
	EXPECT_EQ(2, get(1, &api));
	++api.size;
	ASSERT_EQ(0, get(1, &api));
	void *handle = nullptr;
	EXPECT_EQ(1, api.create(nullptr, nullptr, &handle));
	ASSERT_EQ(nullptr, handle);
	ASSERT_EQ(0, api.create([](void *, WatchOutput const *, uint32_t, char const *) {}, nullptr, &handle));
	auto close = agi::make_scope_exit([&] { EXPECT_EQ(0, api.close(handle)); });
	WatchInput input{.data = "\xff", .length = 1, .kind = 0};
	uint32_t changed = 0;
	EXPECT_EQ(1, api.set(handle, 1, 1, &input, 1, 0, &changed));
}

TEST(directory_watch_native, missing_move_recreate_and_cancel) {
	auto root = agi::fs::UniquePath(fs::temp_directory_path() / "watch-%%%%%%%%");
	ASSERT_TRUE(fs::create_directory(root));
	auto cleanup = agi::make_scope_exit([&] { fs::remove_all(root); });
	MainQueue queue;
	DirectoryWatchService service(OpenNative, queue.post);
	auto dir = root / "project" / "subs";
	auto file = dir / agi::fs::PathFromString("字幕.ass");
	Request request{.files = {file, dir / "side.sub"}};
	int seen = 0;
	Subscription first;
	first = service.Subscribe(request, [&](Notice const& e) {
		ASSERT_TRUE(e.dirty);
		first.Cancel();
		// A nested modal loop must not deliver the same batch again.
		EXPECT_FALSE(queue.Run(1ms));
	});
	auto second = service.Subscribe(request, [&](Notice const& e) {
		EXPECT_FALSE(e.unavailable) << e.diagnostic;
		if (e.dirty) ++seen;
	});
	ASSERT_TRUE(fs::create_directories(dir));
	ASSERT_TRUE(std::ofstream(file) << "early");
	ASSERT_TRUE(queue.Run());
	EXPECT_EQ(1, seen);
	EXPECT_FALSE(first);
	for (int round = 0; round < 2; ++round) {
		auto old = root / ("old" + std::to_string(round));
		fs::rename(dir, old);
		ASSERT_TRUE(fs::create_directory(dir));
		ASSERT_TRUE(std::ofstream(file) << "recovered");
		ASSERT_TRUE(queue.Run());
		EXPECT_EQ(2 + round * 2, seen);
		ASSERT_TRUE(std::ofstream(old / file.filename()) << "ignore");
		ASSERT_TRUE(std::ofstream(dir / "noise") << "ignore");
		EXPECT_FALSE(queue.Run(300ms));
		ASSERT_TRUE(std::ofstream(dir / "side.sub") << "companion");
		ASSERT_TRUE(std::ofstream(file) << "later");
		ASSERT_TRUE(queue.Run());
		EXPECT_EQ(3 + round * 2, seen);
	}
	ASSERT_TRUE(std::ofstream(file) << "queued");
	ASSERT_TRUE(queue.Wait());
	second.Cancel();
	EXPECT_TRUE(queue.Run());
	EXPECT_EQ(5, seen);
}

TEST(directory_watch_native, inventory_and_subtitle_share_a_tree_then_shutdown) {
	auto root = agi::fs::UniquePath(fs::temp_directory_path() / "watch-%%%%%%%%");
	auto project = root / "project";
	auto dir = project / "subs";
	ASSERT_TRUE(fs::create_directories(dir));
	auto cleanup = agi::make_scope_exit([&] { fs::remove_all(root); });
	// Stage a closed file outside the watched tree. Creating it after rebinding
	// can start a second debounce window during the moved-tree probe.
	auto replacement = root / "replacement";
	ASSERT_TRUE(fs::create_directories(replacement / "subs"));
	ASSERT_TRUE(std::ofstream(replacement / "subs" / "main.ass") << "early");
	MainQueue queue;
	Install(OpenNative, queue.post);
	auto stop = agi::make_scope_exit([] { Shutdown(); });
	int scans = 0, changes = 0;
	{
		WatchedFile file;
		file.SetErrorCallback([](auto const& error) { ADD_FAILURE() << error; });
		file.SetChangedCallback([&](auto const&) { ++changes; });
		ASSERT_TRUE(file.SetTargetPath(dir / "main.ass"));
		FontUsageInventoryWatcher inventory([&] { ++scans; }, [](auto const& error) { ADD_FAILURE() << error; });
		inventory.SetSources({project}, true);
#ifdef _WIN32
		// Switching from the subs handle to the recursive project watch schedules
		// a subtitle catch-up. Deliver it before measuring replacement recovery.
		ASSERT_TRUE(queue.Run());
		ASSERT_EQ(1, changes);
		changes = scans = 0;
#endif
		inventory.UpdateDirectories({root, project, dir});
		EXPECT_FALSE(inventory.UpdateDirectories({root, project, dir}));
		fs::rename(project, root / "moved");
		fs::rename(replacement, project);
		// Each subscription debounces independently. Finish recovery before probing the moved tree.
		ASSERT_TRUE(queue.Run());
		if (scans == 0 || changes == 0) {
			ASSERT_TRUE(queue.Run());
		}
		ASSERT_EQ(1, scans);
		ASSERT_EQ(1, changes);
		ASSERT_TRUE(std::ofstream(root / "moved" / "subs" / "main.ass") << "old");
		EXPECT_FALSE(queue.Run(300ms));
		ASSERT_TRUE(std::ofstream(dir / "main.ass") << "queued");
		ASSERT_TRUE(queue.Wait());
	}
	Shutdown();
	EXPECT_TRUE(queue.Run());
	EXPECT_EQ(1, scans);
	EXPECT_EQ(1, changes);
}

#ifdef _WIN32
TEST(directory_watch_native, missing_export) {
	wchar_t path[MAX_PATH]{};
	ASSERT_NE(0U, GetModuleFileNameW(GetModuleHandleW(L"kernel32.dll"), path, MAX_PATH));
	EXPECT_THROW(LoadWatchApi(agi::fs::PathToString(path)), std::runtime_error);
}

TEST(directory_watch_native, partial_registration_and_retry) {
	auto root = agi::fs::UniquePath(fs::temp_directory_path() / "watch-%%%%%%%%");
	auto blocked = root / "blocked";
	auto healthy = root / "healthy";
	ASSERT_TRUE(fs::create_directories(blocked));
	auto cleanup = agi::make_scope_exit([&] { fs::remove_all(root); });
	ASSERT_TRUE(fs::create_directory(healthy));
	ASSERT_TRUE(std::ofstream(root / "first.ass") << "first");
	MainQueue queue;
	DirectoryWatchService service(OpenNative, queue.post);
	std::vector<Notice> events;
	Subscription subscription;
	{
		// Deny FILE_LIST_DIRECTORY for one of two targets until the healthy
		// sibling has delivered a change. Releasing the handle emits no rename.
		auto lock = CreateFileW(blocked.c_str(), FILE_LIST_DIRECTORY, 0, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
		ASSERT_NE(INVALID_HANDLE_VALUE, lock);
		auto close = agi::make_scope_exit([&] { CloseHandle(lock); });
		subscription = service.Subscribe({.directories = {blocked, healthy}, .inventory = true}, [&](Notice const& e) { events.push_back(e); });
		ASSERT_TRUE(queue.Run());
		ASSERT_EQ(1U, events.size());
		EXPECT_TRUE(events.back().unavailable);
		EXPECT_NE(std::string::npos, events.back().diagnostic.find("blocked"));
		// Move a closed file in. Separate create and write notices can straddle
		// the debounce interval and put another partial batch ahead of recovery.
		fs::rename(root / "first.ass", healthy / "first.ass");
		ASSERT_TRUE(queue.Run());
		EXPECT_TRUE(events.back().dirty);
		EXPECT_TRUE(events.back().unavailable);
	}
	ASSERT_TRUE(queue.Run());
	ASSERT_EQ(3U, events.size());
	EXPECT_TRUE(events.back().dirty);
	EXPECT_FALSE(events.back().unavailable);
	ASSERT_TRUE(std::ofstream(blocked / "later.ass") << "later");
	ASSERT_TRUE(queue.Run());
	EXPECT_EQ(4U, events.size());
	EXPECT_TRUE(events.back().dirty);
	EXPECT_FALSE(events.back().unavailable);
}
#endif
}
