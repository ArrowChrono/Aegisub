#include <main.h>

#include "../../src/font_usage_inventory_watcher.h"
#include "../../src/watched_file.h"
#include "../../src/ui_timer.h"

#include <libaegisub/fs.h>

#ifdef _WIN32
#include <libaegisub/scope_exit.h>
#include <wx/app.h>
#include <wx/init.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>
#endif

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

class RecordingUiTimer final : public UiTimer {
	std::function<void()> callback;

public:
	int start_once_delay_ms = -1;
	int stop_count = 0;
	bool running = false;

	explicit RecordingUiTimer(std::function<void()> callback)
	: callback(std::move(callback)) {
	}

	void StartOnce(int delay_ms) override {
		start_once_delay_ms = delay_ms;
		running = true;
	}

	void StartRepeating(int) override {
	}

	void Stop() override {
		++stop_count;
		running = false;
	}

	bool IsRunning() const override {
		return running;
	}

	void Fire() {
		running = false;
		if (callback)
			callback();
	}
};

class RecordingUiTimerHost final : public UiTimerHost {
public:
	std::vector<RecordingUiTimer*> created_timers;

	std::unique_ptr<UiTimer> CreateTimer(std::function<void()> callback) override {
		auto timer = std::make_unique<RecordingUiTimer>(std::move(callback));
		created_timers.push_back(timer.get());
		return timer;
	}
};

class ScopedInstalledUiTimerHost {
	std::shared_ptr<UiTimerHost> previous;

public:
	explicit ScopedInstalledUiTimerHost(std::shared_ptr<UiTimerHost> host)
	: previous(GetUiTimerHost()) {
		InstallUiTimerHost(std::move(host));
	}

	~ScopedInstalledUiTimerHost() {
		InstallUiTimerHost(std::move(previous));
	}
};

class FakeFileSystemWatcherBackend final : public FileSystemWatcherBackend {
public:
	agi::fs::path watched_directory;
	FileSystemWatcherListener *listener = nullptr;
	int watch_count = 0;
	int reset_count = 0;
	bool watch_result = true;

	bool WatchDirectory(agi::fs::path const& directory, FileSystemWatcherListener* new_listener) override {
		++watch_count;
		watched_directory = directory;
		listener = new_listener;
		return watch_result;
	}

	void Reset() override {
		++reset_count;
		watched_directory.clear();
		listener = nullptr;
	}

	void Emit(FileSystemWatchEvent const& event) {
		if (listener)
			listener->OnFileSystemWatchEvent(event);
	}
};

class InventoryWatchTest : public ::testing::Test {
	protected:
	RecordingUiTimerHost timers;
	int subscriptions = 0;
	int scan_requests = 0;
	std::string error;
	FakeFileSystemWatcherBackend *backend = nullptr;
	FontUsageInventoryWatcher watcher{
		[this] { ++scan_requests; }, [this](auto const& message) { error = message; },
		timers, [this] {
			auto next = std::make_unique<FakeFileSystemWatcherBackend>();
			backend = next.get();
			++subscriptions;
			return next; }};
	agi::fs::path const directory = agi::fs::PathFromString("project/subs");

	void SetUp() override {
		watcher.SetSources({directory / "main.ass"}, false);
		ASSERT_EQ(1, subscriptions);
		ASSERT_FALSE(watcher.UpdateDirectories({directory}));
		ASSERT_EQ(2U, timers.created_timers.size());
	}
};

TEST_F(InventoryWatchTest, healthy_overflow_requests_one_scan_without_rebinding) {
	backend->Emit({.kind = FileSystemWatchEventKind::Invalidated, .path = directory});
	backend->Emit({.kind = FileSystemWatchEventKind::Invalidated, .path = directory});
	auto *debounce = timers.created_timers.front();
	auto *deadline = timers.created_timers.back();
	ASSERT_TRUE(debounce->running);
	ASSERT_TRUE(deadline->running);
	EXPECT_EQ(150, debounce->start_once_delay_ms);
	EXPECT_EQ(1000, deadline->start_once_delay_ms);
	debounce->Fire();
	EXPECT_FALSE(deadline->running);
	EXPECT_EQ(1, scan_requests);
	// The dialog requests a follow-up scan only when coverage changed.
	EXPECT_FALSE(watcher.UpdateDirectories({directory}));
	EXPECT_EQ(1, subscriptions);
	EXPECT_TRUE(watcher.IsAvailable());
	EXPECT_TRUE(error.empty());

	backend->Emit({.kind = FileSystemWatchEventKind::Modified, .path = directory / "main.ass"});
	ASSERT_TRUE(debounce->running);
	debounce->Fire();
	EXPECT_EQ(2, scan_requests);
}

TEST_F(InventoryWatchTest, warning_preserves_both_bindings) {
	auto *first = backend;
	ASSERT_TRUE(watcher.UpdateDirectories({directory, directory.parent_path()}));
	first->listener->OnFileSystemWatchWarning("watch warning");
	EXPECT_EQ("watch warning", error);
	EXPECT_TRUE(watcher.IsAvailable());
	EXPECT_FALSE(watcher.UpdateDirectories({directory, directory.parent_path()}));
	EXPECT_EQ(2, subscriptions);
}

TEST_F(InventoryWatchTest, terminal_failure_replaces_only_its_own_binding) {
	auto *healthy = backend;
	ASSERT_TRUE(watcher.UpdateDirectories({directory, directory.parent_path()}));
	backend->listener->OnFileSystemWatchError("read failed");
	EXPECT_FALSE(watcher.IsAvailable());
	EXPECT_TRUE(watcher.UpdateDirectories({directory, directory.parent_path()}));
	ASSERT_EQ(3, subscriptions);
	EXPECT_TRUE(watcher.IsAvailable());
	healthy->Emit({.kind = FileSystemWatchEventKind::Modified, .path = directory / "main.ass"});
	timers.created_timers.front()->Fire();
	EXPECT_EQ(1, scan_requests);
}

TEST_F(InventoryWatchTest, directory_loss_and_replacement_require_fresh_coverage) {
	backend->Emit({.kind = FileSystemWatchEventKind::Deleted, .path = directory});
	ASSERT_TRUE(watcher.UpdateDirectories({directory}));
	EXPECT_EQ(2, subscriptions);
	backend->Emit({.kind = FileSystemWatchEventKind::Renamed, .path = directory.parent_path() / "new", .new_path = directory});
	ASSERT_TRUE(watcher.UpdateDirectories({directory}));
	EXPECT_EQ(3, subscriptions);
	EXPECT_FALSE(watcher.UpdateDirectories({directory}));
}

TEST_F(InventoryWatchTest, terminal_error_and_plan_changes_require_follow_up_scans) {
	backend->listener->OnFileSystemWatchError("read failed");
	EXPECT_FALSE(watcher.IsAvailable());
	EXPECT_EQ("read failed", error);
	EXPECT_TRUE(watcher.UpdateDirectories({directory}));
	EXPECT_TRUE(watcher.IsAvailable());
	EXPECT_EQ(2, subscriptions);
	EXPECT_TRUE(watcher.UpdateDirectories({directory, directory.parent_path()}));
	EXPECT_EQ(3, subscriptions);
	EXPECT_FALSE(watcher.UpdateDirectories({directory.parent_path(), directory}));
	EXPECT_TRUE(watcher.UpdateDirectories({directory}));
	EXPECT_EQ(3, subscriptions);
}

TEST(watched_file, watches_parent_directory_of_target_path) {
	auto timer_host = std::make_shared<RecordingUiTimerHost>();
	ScopedInstalledUiTimerHost timer_scope(timer_host);

	auto backend = std::make_unique<FakeFileSystemWatcherBackend>();
	auto *backend_ptr = backend.get();
	WatchedFile watched_file(std::move(backend));

	auto const target_path = agi::fs::PathFromString("project/subs/external.ass");
	EXPECT_TRUE(watched_file.SetTargetPath(target_path));
	EXPECT_EQ("project/subs", agi::fs::PathToGenericString(backend_ptr->watched_directory));
	EXPECT_EQ("project/subs", agi::fs::PathToGenericString(watched_file.GetWatchedDirectory()));
}

TEST(watched_file, only_relevant_events_schedule_debounced_callback) {
	auto timer_host = std::make_shared<RecordingUiTimerHost>();
	ScopedInstalledUiTimerHost timer_scope(timer_host);

	auto backend = std::make_unique<FakeFileSystemWatcherBackend>();
	auto *backend_ptr = backend.get();
	WatchedFile watched_file(std::move(backend));

	int callback_count = 0;
	agi::fs::path last_path;
	watched_file.SetChangedCallback([&](agi::fs::path const& path) {
		++callback_count;
		last_path = path;
	});

	auto const target_path = agi::fs::PathFromString("project/subs/external.ass");
	auto const other_path = agi::fs::PathFromString("project/subs/other.ass");
	ASSERT_TRUE(watched_file.SetTargetPath(target_path));
	ASSERT_EQ(1u, timer_host->created_timers.size());
	auto *timer = timer_host->created_timers.front();

	backend_ptr->Emit({ FileSystemWatchEventKind::Modified, other_path, other_path });
	EXPECT_FALSE(timer->running);
	EXPECT_EQ(0, callback_count);

	backend_ptr->Emit({ FileSystemWatchEventKind::Modified, target_path, target_path });
	EXPECT_TRUE(timer->running);
	EXPECT_GT(timer->start_once_delay_ms, 0);

	timer->Fire();
	EXPECT_EQ(1, callback_count);
	EXPECT_EQ(target_path, last_path);
}

TEST(watched_file, rename_events_match_both_old_and_new_target_paths) {
	auto timer_host = std::make_shared<RecordingUiTimerHost>();
	ScopedInstalledUiTimerHost timer_scope(timer_host);

	auto backend = std::make_unique<FakeFileSystemWatcherBackend>();
	auto *backend_ptr = backend.get();
	WatchedFile watched_file(std::move(backend));

	int callback_count = 0;
	watched_file.SetChangedCallback([&](agi::fs::path const&) {
		++callback_count;
	});

	auto const target_path = agi::fs::PathFromString("project/subs/external.ass");
	auto const temp_path = agi::fs::PathFromString("project/subs/external.ass.tmp");
	ASSERT_TRUE(watched_file.SetTargetPath(target_path));
	auto *timer = timer_host->created_timers.front();

	backend_ptr->Emit({ FileSystemWatchEventKind::Renamed, temp_path, target_path });
	ASSERT_TRUE(timer->running);
	timer->Fire();
	EXPECT_EQ(1, callback_count);

	backend_ptr->Emit({ FileSystemWatchEventKind::Renamed, target_path, temp_path });
	ASSERT_TRUE(timer->running);
	timer->Fire();
	EXPECT_EQ(2, callback_count);
}

TEST(watched_file, directory_invalidation_rescans_target_and_ignores_other_directories) {
	auto timer_host = std::make_shared<RecordingUiTimerHost>();
	ScopedInstalledUiTimerHost timer_scope(timer_host);
	auto backend = std::make_unique<FakeFileSystemWatcherBackend>();
	auto *backend_ptr = backend.get();
	WatchedFile watched_file(std::move(backend));
	auto const target = agi::fs::PathFromString("project/subs/external.ass");
	auto const directory = target.parent_path();
	ASSERT_TRUE(watched_file.SetTargetPath(target));
	auto *timer = timer_host->created_timers.front();
	std::vector<agi::fs::path> changed;
	watched_file.SetChangedCallback([&](agi::fs::path const& path) { changed.push_back(path); });

	backend_ptr->Emit({.kind = FileSystemWatchEventKind::Invalidated, .path = agi::fs::PathFromString("project/other"), .new_path = {}});
	EXPECT_FALSE(timer->running);
	backend_ptr->Emit({.kind = FileSystemWatchEventKind::Modified, .path = directory, .new_path = {}});
	EXPECT_FALSE(timer->running);
	EXPECT_TRUE(changed.empty());

	backend_ptr->Emit({.kind = FileSystemWatchEventKind::Invalidated, .path = directory, .new_path = {}});
	ASSERT_TRUE(timer->running);
	EXPECT_GT(timer->start_once_delay_ms, 0);
	EXPECT_TRUE(changed.empty());
	backend_ptr->Emit({.kind = FileSystemWatchEventKind::Invalidated, .path = directory, .new_path = {}});
	timer->Fire();
	ASSERT_EQ(1u, changed.size());
	EXPECT_EQ(target, changed.front());
	ASSERT_TRUE(watched_file.SetTargetPath(target));
	EXPECT_EQ(1, backend_ptr->watch_count);
}

TEST(watched_file, directory_deletion_invalidates_binding_until_explicit_rebind) {
	auto timer_host = std::make_shared<RecordingUiTimerHost>();
	ScopedInstalledUiTimerHost timer_scope(timer_host);
	auto backend = std::make_unique<FakeFileSystemWatcherBackend>();
	auto *source = backend.get();
	WatchedFile file(std::move(backend));
	auto const target = agi::fs::PathFromString("project/subs/external.ass");
	ASSERT_TRUE(file.SetTargetPath(target));
	auto *timer = timer_host->created_timers.front();
	std::vector<agi::fs::path> changed;
	file.SetChangedCallback([&](auto const& path) { changed.push_back(path); });

	source->Emit({.kind = FileSystemWatchEventKind::Deleted, .path = target.parent_path().parent_path()});
	EXPECT_FALSE(timer->running);
	EXPECT_EQ(target.parent_path(), file.GetWatchedDirectory());
	source->Emit({.kind = FileSystemWatchEventKind::Deleted, .path = target.parent_path()});
	EXPECT_TRUE(file.GetWatchedDirectory().empty());
	EXPECT_EQ(target, file.GetTargetPath());
	ASSERT_TRUE(timer->running);
	timer->Fire();
	EXPECT_EQ(std::vector<agi::fs::path>{target}, changed);
	EXPECT_EQ(1, source->watch_count);
	ASSERT_TRUE(file.SetTargetPath(target));
	EXPECT_EQ(2, source->watch_count);
	file.ClearTargetPath();
	source->Emit({.kind = FileSystemWatchEventKind::Deleted, .path = target.parent_path()});
	EXPECT_FALSE(timer->running);
}

TEST(watched_file, backend_error_allows_retrying_the_same_target) {
	auto timer_host = std::make_shared<RecordingUiTimerHost>();
	ScopedInstalledUiTimerHost timer_scope(timer_host);
	auto backend = std::make_unique<FakeFileSystemWatcherBackend>();
	auto *source = backend.get();
	WatchedFile file(std::move(backend));
	auto const target = agi::fs::PathFromString("project/subs/external.ass");
	ASSERT_TRUE(file.SetTargetPath(target));
	std::string error;
	file.SetErrorCallback([&](auto const& message) { error = message; });
	source->listener->OnFileSystemWatchWarning("temporary warning");
	EXPECT_EQ("temporary warning", error);
	ASSERT_TRUE(file.SetTargetPath(target));
	EXPECT_EQ(1, source->watch_count);
	source->listener->OnFileSystemWatchError("read failed");
	EXPECT_EQ("read failed", error);
	EXPECT_TRUE(file.GetWatchedDirectory().empty());
	EXPECT_EQ(target, file.GetTargetPath());
	source->watch_result = false;
	EXPECT_FALSE(file.SetTargetPath(target));
	source->watch_result = true;
	ASSERT_TRUE(file.SetTargetPath(target));
	EXPECT_EQ(3, source->watch_count);
}

#ifdef _WIN32
TEST(watched_file, native_directory_recreation_receives_changes_after_explicit_rebind) {
	auto const initialize = wxApp::GetInitializerFunction();
	wxApp::SetInitializerFunction([]() -> wxAppConsole * { return new wxApp; });
	auto restore = agi::make_scope_exit([&] { wxApp::SetInitializerFunction(initialize); });
	wxInitializer wx;
	ASSERT_TRUE(wx.IsOk());
	auto const directory = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-watch-%%%%%%%%");
	ASSERT_TRUE(std::filesystem::create_directory(directory));
	auto cleanup = agi::make_scope_exit([&] { std::filesystem::remove_all(directory); });
	auto timer_host = std::make_shared<RecordingUiTimerHost>();
	ScopedInstalledUiTimerHost timer_scope(timer_host);
	WatchedFile file(CreateWxFileSystemWatcherBackend());
	auto const target = directory / "external.ass";
	file.SetErrorCallback([](auto const& message) { ADD_FAILURE() << message; });
	ASSERT_TRUE(file.SetTargetPath(target));
	auto *timer = timer_host->created_timers.front();
	auto wait_for_change = [&] {
		auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
		while (!timer->running && std::chrono::steady_clock::now() < deadline) {
			wxTheApp->ProcessPendingEvents();
			std::this_thread::yield();
		}
		return timer->running;
	};
	ASSERT_TRUE(std::filesystem::remove(directory));
	ASSERT_TRUE(wait_for_change());
	timer->Fire();
	ASSERT_TRUE(std::filesystem::create_directory(directory));
	ASSERT_TRUE(file.SetTargetPath(target));
	ASSERT_TRUE(std::ofstream(target) << "subtitle");
	EXPECT_TRUE(wait_for_change());
}
#endif

TEST(watched_file, clearing_target_stops_timer_and_resets_backend) {
	auto timer_host = std::make_shared<RecordingUiTimerHost>();
	ScopedInstalledUiTimerHost timer_scope(timer_host);

	auto backend = std::make_unique<FakeFileSystemWatcherBackend>();
	auto *backend_ptr = backend.get();
	WatchedFile watched_file(std::move(backend));

	auto const target_path = agi::fs::PathFromString("project/subs/external.ass");
	ASSERT_TRUE(watched_file.SetTargetPath(target_path));
	auto *timer = timer_host->created_timers.front();

	backend_ptr->Emit({ FileSystemWatchEventKind::Modified, target_path, target_path });
	ASSERT_TRUE(timer->running);

	watched_file.ClearTargetPath();
	EXPECT_TRUE(watched_file.GetTargetPath().empty());
	EXPECT_TRUE(watched_file.GetWatchedDirectory().empty());
	EXPECT_FALSE(timer->running);
	EXPECT_GE(timer->stop_count, 1);
	EXPECT_GE(backend_ptr->reset_count, 1);
}
}
