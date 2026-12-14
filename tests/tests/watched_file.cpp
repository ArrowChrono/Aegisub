#include <main.h>
#include "../support/controlled_directory_watch.h"
#include "../../src/font_usage_inventory_watcher.h"
#include "../../src/watched_file.h"

#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>
#include <filesystem>

namespace {
namespace fs = std::filesystem;

TEST(watched_file, missing_service_is_visible_to_both_consumers) {
	std::string file_error;
	WatchedFile file;
	file.SetErrorCallback([&](auto const& message) { file_error = message; });
	EXPECT_FALSE(file.SetTargetPath("external.ass"));
	EXPECT_FALSE(file_error.empty());

	std::string inventory_error;
	FontUsageInventoryWatcher inventory([] {}, [&](auto const& message) { inventory_error = message; });
	inventory.SetSources({fs::absolute("external.ass")}, false);
	EXPECT_FALSE(inventory.IsAvailable());
	EXPECT_FALSE(inventory_error.empty());
}

TEST(watched_file, grouped_update_and_clear_reject_queued_changes) {
	ControlledDirectoryWatch service;
	WatchedFile file;
	std::vector<agi::fs::path> changed;
	file.SetChangedCallback([&](auto const& target) { changed.push_back(target); });
	ASSERT_TRUE(file.SetTargetPaths({"movie.idx", "movie.sub"}));
	ASSERT_EQ(1U, service.active.size());
	EXPECT_EQ((file_watch::Paths{fs::absolute("movie.idx"), fs::absolute("movie.sub")}), service.active.at(1).files);
	service.receive({{.id = 1, .revision = 1, .dirty = true}});
	ASSERT_TRUE(file.SetTargetPath("next.ass"));
	service.Deliver();
	EXPECT_TRUE(changed.empty());
	service.receive({{.id = 1, .revision = 2, .dirty = true}});
	service.Deliver();
	EXPECT_EQ((file_watch::Paths{"next.ass"}), changed);
	service.receive({{.id = 1, .revision = 2, .dirty = true}});
	file.ClearTargetPath();
	service.Deliver();
	EXPECT_TRUE(service.active.empty());
	EXPECT_EQ(1U, changed.size());
}

TEST(watched_file, inventory_keeps_healthy_coverage_and_retries_failed_plan) {
	ControlledDirectoryWatch service;
	auto root = agi::fs::UniquePath(fs::temp_directory_path() / "inventory-watch-%%%%%%%%");
	ASSERT_TRUE(fs::create_directory(root));
	auto cleanup = agi::make_scope_exit([&] { fs::remove_all(root); });
	int scans = 0;
	std::string diagnostic;
	FontUsageInventoryWatcher inventory([&] { ++scans; }, [&](auto const& message) { diagnostic = message; });
	inventory.SetSources({root}, true);
	ASSERT_EQ(1U, service.active.size());
	EXPECT_TRUE(service.active.at(1).inventory);
	EXPECT_EQ((file_watch::Paths{root}), service.active.at(1).directories);
	file_watch::Paths directories{root.parent_path(), root, root / "sub"};
	service.coverage_changed = true;
	EXPECT_TRUE(inventory.UpdateDirectories(directories));
	EXPECT_EQ((file_watch::Paths{root, root / "sub"}), service.active.at(1).directories);
	service.receive({{.id = 1, .revision = 2, .diagnostic = "warning"}});
	service.Deliver();
	EXPECT_TRUE(inventory.IsAvailable());
	EXPECT_EQ("warning", diagnostic);
	EXPECT_EQ(0, scans);
	service.receive({{.id = 1, .revision = 2, .dirty = true}});
	service.Deliver();
	EXPECT_EQ(1, scans);
	EXPECT_FALSE(inventory.UpdateDirectories(directories));
	EXPECT_EQ(2U, service.revisions.at(1));
	service.receive({{.id = 1, .revision = 2, .unavailable = true, .diagnostic = "read failed"}});
	service.Deliver();
	EXPECT_FALSE(inventory.IsAvailable());
	EXPECT_EQ("read failed", diagnostic);
	service.coverage_changed = false;
	EXPECT_FALSE(inventory.UpdateDirectories(directories));
	EXPECT_EQ(3U, service.revisions.at(1));
	service.receive({{.id = 1, .revision = 3, .dirty = true}});
	service.Deliver();
	EXPECT_TRUE(inventory.IsAvailable());
	EXPECT_EQ(2, scans);
	inventory.Stop();
	EXPECT_TRUE(service.active.empty());
}
}
