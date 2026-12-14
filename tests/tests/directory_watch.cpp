#include <main.h>
#include "../../src/watched_file.h"
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

#include "../../src/file_watch/directory_watch.h"
#include <map>

namespace {
using namespace file_watch;
struct Controlled final : Driver {
	std::map<uint64_t, Request> active;
	bool Set(uint64_t id, uint64_t, Request const& request) override {
		active[id] = request;
		return true;
	}
	void Cancel(uint64_t id) noexcept override { active.erase(id); }
};

TEST(directory_watch, revisions_and_cancellation_filter_queued_batches) {
	Receive receive;
	Controlled *driver = nullptr;
	std::vector<std::function<void()>> queue;
	DirectoryWatchService service([&](Receive send) {
		receive = std::move(send);
		auto next = std::make_unique<Controlled>();
		driver = next.get();
		return next; }, [&](auto send) { queue.push_back(std::move(send)); });
	int changes = 0;
	std::string diagnostic;
	Request files{.files = {"missing/subs/a.idx", "missing/subs/a.sub"}};
	auto first = service.Subscribe(files, [](auto const&) { ADD_FAILURE() << "cancelled"; });
	auto second = service.Subscribe(files, [&](Notice const& event) {
		if (event.dirty) ++changes;
		if (event.unavailable) diagnostic = event.diagnostic;
	});
	ASSERT_EQ(2U, driver->active.size());
	ASSERT_EQ(2U, driver->active.at(1).files.size());
	EXPECT_TRUE(driver->active.at(1).files.front().is_absolute());
	receive({{.id = 1, .revision = 1, .dirty = true}, {.id = 2, .revision = 1, .dirty = true}});
	first.Cancel();
	ASSERT_EQ(1U, driver->active.size());
	second.Update({.files = {"next.ass", "unavailable/style.ass"}});
	ASSERT_EQ(1U, queue.size());
	queue.front()();
	EXPECT_EQ(0, changes);
	receive({{.id = 2, .revision = 2, .unavailable = true, .diagnostic = "unavailable"}, {.id = 2, .revision = 2, .dirty = true}});
	queue.back()();
	EXPECT_EQ(1, changes);
	EXPECT_EQ("unavailable", diagnostic);
	auto moved = std::move(second);
	second.Cancel();
	EXPECT_EQ(1U, driver->active.size());
	moved.Cancel();
	EXPECT_TRUE(driver->active.empty());
}
}

#ifdef WITH_DIRECTORY_WATCH
#include "../../src/file_watch/native_driver.h"
#ifdef _WIN32
#include "../support/directory_watch_win.h"
#endif
#include "../../src/file_watch/watch_api.h"
#include "../../src/font_usage_inventory_watcher.h"
#include <libaegisub/native_library.h>
#include <condition_variable>
#include <deque>
#include <mutex>

namespace {
using namespace std::chrono_literals;
namespace fs = std::filesystem;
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
	auto lib = agi::native::Library::Load("Aegisub.Runtime");
	auto pin = agi::make_scope_exit([&] { lib.ReleaseHandle(); });
	auto get = lib.ResolveSymbol<GetWatchApi>("aegisub_watch_get_api");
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

void CheckRecovery(Factory const& open) {
	auto root = agi::fs::UniquePath(fs::temp_directory_path() / "watch-%%%%%%%%");
	ASSERT_TRUE(fs::create_directory(root));
	auto cleanup = agi::make_scope_exit([&] { fs::remove_all(root); });
	MainQueue queue;
	DirectoryWatchService service(open, queue.post);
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
		auto start = std::chrono::steady_clock::now();
		fs::rename(dir, old);
		ASSERT_TRUE(fs::create_directory(dir));
		ASSERT_TRUE(std::ofstream(file) << "recovered");
		ASSERT_TRUE(queue.Run());
		std::cout << "recovery ms=" << std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count() << '\n';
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

void CheckSharedTree(Factory const& open) {
	auto root = agi::fs::UniquePath(fs::temp_directory_path() / "watch-%%%%%%%%");
	auto project = root / "project";
	auto dir = project / "subs";
	ASSERT_TRUE(fs::create_directories(dir));
	auto cleanup = agi::make_scope_exit([&] { fs::remove_all(root); });
	MainQueue queue;
	Install(open, queue.post);
	auto stop = agi::make_scope_exit([] { Shutdown(); });
	int scans = 0, changes = 0;
	{
		WatchedFile file;
		file.SetErrorCallback([](auto const& error) { ADD_FAILURE() << error; });
		file.SetChangedCallback([&](auto const&) { ++changes; });
		ASSERT_TRUE(file.SetTargetPath(dir / "main.ass"));
		FontUsageInventoryWatcher inventory([&] { ++scans; }, [](auto const& error) { ADD_FAILURE() << error; });
		inventory.SetSources({project}, true);
		inventory.UpdateDirectories({root, project, dir});
		EXPECT_FALSE(inventory.UpdateDirectories({root, project, dir}));
		fs::rename(project, root / "moved");
		ASSERT_TRUE(fs::create_directories(dir));
		ASSERT_TRUE(std::ofstream(dir / "main.ass") << "early");
		ASSERT_TRUE(queue.Run());
		EXPECT_EQ(1, scans);
		EXPECT_EQ(1, changes);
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

TEST(directory_watch_native, missing_move_recreate_and_cancel) { CheckRecovery(OpenNative); }
TEST(directory_watch_native, inventory_and_subtitle_share_a_tree_then_shutdown) { CheckSharedTree(OpenNative); }
#ifdef _WIN32
TEST(directory_watch_cpp, missing_move_recreate_and_cancel) { CheckRecovery(OpenWindowsComparison); }
TEST(directory_watch_cpp, inventory_and_subtitle_share_a_tree_then_shutdown) { CheckSharedTree(OpenWindowsComparison); }
#endif
}
#endif

#ifdef _WIN32
#include <wx/app.h>
#include <wx/init.h>
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>

namespace {
using namespace std::chrono;
namespace fs = std::filesystem;

void Sample(char const *phase, steady_clock::time_point start) {
	auto elapsed = duration_cast<microseconds>(steady_clock::now() - start).count();
	PROCESS_MEMORY_COUNTERS_EX memory{};
	DWORD handles = 0;
	ASSERT_TRUE(GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&memory), sizeof memory));
	ASSERT_TRUE(GetProcessHandleCount(GetCurrentProcess(), &handles));
	auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
	ASSERT_NE(INVALID_HANDLE_VALUE, snapshot);
	auto close = agi::make_scope_exit([&] { CloseHandle(snapshot); });
	THREADENTRY32 entry{.dwSize = sizeof entry};
	ASSERT_TRUE(Thread32First(snapshot, &entry));
	int threads = 0;
	do {
		if (entry.th32OwnerProcessID == GetCurrentProcessId()) ++threads;
	} while (Thread32Next(snapshot, &entry));
	std::cout << phase << " us=" << elapsed << " private=" << memory.PrivateUsage << " handles=" << handles << " threads=" << threads << '\n';
}

struct Listener final : FileSystemWatcherListener {
	void OnFileSystemWatchEvent(FileSystemWatchEvent const&) override {}
	void OnFileSystemWatchError(std::string const& error) override { ADD_FAILURE() << error; }
};

// Probe each operation with fresh coverage so one failed move cannot mask another.
template <class Subscribe>
void MeasureLayout(Subscribe subscribe) {
	auto root = agi::fs::UniquePath(fs::temp_directory_path() / "watch-%%%%%%%%");
	auto cleanup = agi::make_scope_exit([&] { fs::remove_all(root); });
	auto project = root / "project";
	auto subs = project / "subs";
	ASSERT_TRUE(fs::create_directories(subs));
	for (int i = 0; i < 100; ++i) fs::create_directory(project / std::to_string(i));
	Sample("start", steady_clock::now());
	for (int mode = 0; mode < 3; ++mode) {
		std::vector<decltype(subscribe(subs, project))> tokens;
		tokens.reserve(100);
		auto start = steady_clock::now();
		for (int i = 0; i < (mode == 0 ? 1 : 100); ++i)
			tokens.push_back(subscribe(mode == 2 ? project / std::to_string(i) : subs, project));
		Sample(mode == 0 ? "one" : mode == 1 ? "shared"
											 : "distinct",
			   start);
		start = steady_clock::now();
		tokens.clear();
		Sample("stop", start);
	}
	for (auto const& path : {subs, project}) {
		ASSERT_TRUE(std::ofstream(subs / "main.ass") << "before");
		auto token = subscribe(subs, project);
		std::error_code ec;
		fs::rename(path, root / (path.filename().string() + "-old"), ec);
		std::cout << "move " << path.filename() << " error=" << ec.value() << '\n';
		if (!ec) {
			ASSERT_TRUE(fs::create_directories(subs));
			ASSERT_TRUE(std::ofstream(subs / "main.ass") << "after");
		}
	}
	auto token = subscribe(subs, project);
	std::error_code ec;
	fs::remove_all(subs, ec);
	std::cout << "delete error=" << ec.value() << '\n';
	if (!ec) EXPECT_TRUE(fs::create_directory(subs));
}

#ifdef WITH_DIRECTORY_WATCH
TEST(directory_watch_native, missing_export) {
	wchar_t path[MAX_PATH]{};
	ASSERT_NE(0U, GetModuleFileNameW(GetModuleHandleW(L"kernel32.dll"), path, MAX_PATH));
	EXPECT_THROW(LoadWatchApi(agi::fs::PathToString(path)), std::runtime_error);
}
void CheckPartialRecovery(Factory const& open) {
	auto root = agi::fs::UniquePath(fs::temp_directory_path() / "watch-%%%%%%%%");
	auto blocked = root / "blocked";
	auto healthy = root / "healthy";
	ASSERT_TRUE(fs::create_directories(blocked));
	auto cleanup = agi::make_scope_exit([&] { fs::remove_all(root); });
	ASSERT_TRUE(fs::create_directory(healthy));
	MainQueue queue;
	DirectoryWatchService service(open, queue.post);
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
		ASSERT_TRUE(std::ofstream(healthy / "first.ass") << "first");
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
TEST(directory_watch_native, partial_registration_and_retry) { CheckPartialRecovery(OpenNative); }
TEST(directory_watch_cpp, partial_registration_and_retry) { CheckPartialRecovery(OpenWindowsComparison); }

void MeasureService(Factory const& open) {
	MainQueue queue;
	auto service = std::make_unique<DirectoryWatchService>(open, queue.post);
	for (bool recursive : {false, true}) {
		std::cout << "recursive=" << recursive << '\n';
		MeasureLayout([&](auto const& path, auto const& project) {
			Request request{.files = {path / "main.ass"}};
			if (recursive) request.trees.push_back(project);
			return service->Subscribe(std::move(request), [](auto const&) {});
		});
	}
	auto start = steady_clock::now();
	service.reset();
	Sample("shutdown", start);
}
TEST(directory_watch_probe, windows_candidate) { MeasureService(OpenNative); }
TEST(directory_watch_probe, windows_cpp) { MeasureService(OpenWindowsComparison); }
#endif

TEST(directory_watch_probe, windows_baseline) {
	auto init = wxApp::GetInitializerFunction();
	wxApp::SetInitializerFunction([]() -> wxAppConsole * { return new wxApp; });
	auto restore = agi::make_scope_exit([&] { wxApp::SetInitializerFunction(init); });
	wxInitializer wx;
	ASSERT_TRUE(wx.IsOk());
	MeasureLayout([](auto const&, auto const&) { return 0; });
	Listener listener;
	MeasureLayout([&](auto const& path, auto const&) {
		auto backend = CreateWxFileSystemWatcherBackend();
		EXPECT_TRUE(backend->WatchDirectory(path, &listener));
		return backend;
	});
}
}
#endif
