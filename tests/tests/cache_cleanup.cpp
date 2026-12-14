#include <main.h>

#include "../../src/cache_cleanup.h"
#include "../../src/options.h"
#include "../../src/provider_index_cache.h"

#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <memory>

namespace {
namespace fs = std::filesystem;
using namespace std::chrono_literals;

class CacheCleanup : public testing::Test {
	protected:
	fs::path const root = agi::fs::UniquePath(fs::temp_directory_path() / "aegisub-cache-%%%%%%%%");
	fs::file_time_type const now = fs::file_time_type::clock::now();
	CacheRequest request{.directory = root, .suffix = ".lwi", .max_bytes = 1024 * 1024, .max_files = 0, .companion_suffix = ".dovi"};

	void SetUp() override { fs::create_directories(root); }
	void TearDown() override { fs::remove_all(root); }

	fs::path Add(std::string const& name, int age, uint64_t size = 1) {
		auto path = root / agi::fs::PathFromString(name);
		agi::fs::Touch(path);
		fs::resize_file(path, size);
		fs::last_write_time(path, now - std::chrono::hours(age));
		return path;
	}
};

#ifdef _WIN32
TEST_F(CacheCleanup, deleted_companion_relief_prevents_unnecessary_eviction) {
	Add("old.lwi", 3);
	Add("old.lwi.dovi", 3, 2 * 1024 * 1024);
	Add("middle.lwi", 2);
	Add("new.lwi", 1);
	// MSVC's file stream permits reads but denies deletion of the open primary.
	std::ifstream lock(root / "old.lwi");
	ASSERT_TRUE(lock.is_open());
	const auto result = MaintainCache(request);
	EXPECT_EQ(1, result.failures);
	EXPECT_EQ(0, result.removed_entries);
	EXPECT_EQ(2 * 1024 * 1024, result.removed_bytes);
	EXPECT_EQ(CacheBudget::Within, result.budget);
	EXPECT_FALSE(agi::fs::Exists(root / "old.lwi.dovi"));
	EXPECT_TRUE(agi::fs::FileExists(root / "old.lwi"));
	EXPECT_TRUE(agi::fs::FileExists(root / "middle.lwi"));
	EXPECT_TRUE(agi::fs::FileExists(root / "new.lwi"));
}
#endif

TEST_F(CacheCleanup, index_cache_uses_default_limits_without_options) {
	auto *previous_options = config::opt;
	auto cleanup = agi::make_scope_exit([&] {
		config::opt = previous_options;
	});
	config::opt = nullptr;
	auto clean = [&] {
		auto done = std::make_shared<std::promise<void>>();
		auto result = done->get_future();
		aegisub::provider_index_cache::Description const cache{
			.directory = agi::fs::PathToString(root), .suffix = ".lwi", .size_option = "Provider/LsmasNative/Cache/Size", .files_option = "Provider/LsmasNative/Cache/Files"};
		aegisub::provider_index_cache::Clean(cache, [done](auto const&) { done->set_value(); });
		return result.wait_for(std::chrono::seconds(5));
	};
	for (int i = 0; i < 21; ++i)
		agi::fs::Touch(root / (std::to_string(i) + ".lwi"));
	auto const oldest = root / "0.lwi";
	auto const large = root / "1.lwi";
	std::filesystem::last_write_time(oldest, now - std::chrono::hours(2));
	constexpr auto limit = 42 * 1024 * 1024;
	std::filesystem::resize_file(large, limit);
	ASSERT_EQ(std::future_status::ready, clean());
	EXPECT_FALSE(agi::fs::Exists(oldest));
	ASSERT_EQ(20, std::distance(std::filesystem::directory_iterator(root), std::filesystem::directory_iterator()));
	std::filesystem::resize_file(large, limit + 1);
	std::filesystem::last_write_time(large, now - std::chrono::hours(1));
	ASSERT_EQ(std::future_status::ready, clean());
	EXPECT_FALSE(agi::fs::Exists(large));
}

TEST_F(CacheCleanup, companion_counts_only_towards_bytes) {
	auto old = Add("old.lwi", 3, 2);
	auto side = Add("old.lwi.dovi", 1, 4);
	auto recent = Add("new.lwi", 2);
	auto other = Add("new.lwi.dovi", 2);
	request.max_files = 2;
	request.max_bytes = 8;
	EXPECT_EQ(0, MaintainCache(request).removed_entries);
	request.max_bytes = 7;
	auto result = MaintainCache(request);
	EXPECT_EQ(2, result.scanned);
	EXPECT_EQ(1, result.removed_entries);
	EXPECT_EQ(6, result.removed_bytes);
	EXPECT_EQ(CacheBudget::Within, result.budget);
	EXPECT_FALSE(fs::exists(old));
	EXPECT_FALSE(fs::exists(side));
	EXPECT_TRUE(fs::exists(recent));
	EXPECT_TRUE(fs::exists(other));
}

TEST_F(CacheCleanup, only_matching_regular_files_belong_to_the_budget) {
	fs::create_directory(root / "backup.lwi");
	fs::create_directory(root / "old.lwi.dovi");
	auto old = Add("old.lwi", 3);
	auto recent = Add("字幕.lwi", 1);
	for (auto name : {"video.mp4", "manifest.json", "orphan.lwi.dovi"}) Add(name, 5);
	std::error_code ec;
	fs::create_symlink(recent, root / "link.lwi", ec);
	request.max_files = 1;
	auto result = MaintainCache(request);
	EXPECT_EQ(2, result.scanned);
	EXPECT_EQ(1, result.removed_bytes);
	EXPECT_FALSE(fs::exists(old));
	EXPECT_TRUE(fs::exists(recent));
	EXPECT_TRUE(fs::is_directory(root / "backup.lwi"));
	EXPECT_TRUE(fs::is_directory(root / "old.lwi.dovi"));
	if (!ec) EXPECT_TRUE(fs::is_symlink(root / "link.lwi"));
	for (auto name : {"video.mp4", "manifest.json", "orphan.lwi.dovi"}) EXPECT_TRUE(fs::exists(root / name));
}

TEST_F(CacheCleanup, recent_and_last_entries_can_remain_over_budget) {
	auto old = Add("old.lwi", 48);
	Add("young.lwi", 2);
	auto newest = Add("new.lwi", 1);
	request.max_bytes = 0;
	request.max_files = 1;
	request.preserve_recent = 24h;
	auto result = MaintainCache(request);
	EXPECT_FALSE(fs::exists(old));
	EXPECT_EQ(2, result.protected_entries);
	EXPECT_EQ(CacheBudget::Over, result.budget);
	request.preserve_recent = 0s;
	request.max_files = 0;
	result = MaintainCache(request);
	EXPECT_EQ(1, result.removed_entries);
	EXPECT_EQ(CacheBudget::Over, result.budget);
	EXPECT_TRUE(fs::exists(newest));
}

TEST_F(CacheCleanup, failed_companion_removal_preserves_primary) {
	auto primary = Add("old.lwi", 2);
	auto side = Add("old.lwi.dovi", 2);
	Add("new.lwi", 1);
	request.max_files = 1;
	auto result = MaintainCache(request, [&](auto const& path, std::error_code& ec) {
		if (path != side) return fs::remove(path, ec);
		ec = std::make_error_code(std::errc::permission_denied);
		return false;
	});
	EXPECT_EQ(1, result.failures);
	EXPECT_EQ(1, result.removed_entries);
	EXPECT_EQ(1, result.removed_bytes);
	EXPECT_EQ(CacheBudget::Within, result.budget);
	EXPECT_TRUE(fs::exists(primary));
	EXPECT_TRUE(fs::exists(side));
}

TEST_F(CacheCleanup, disappearance_during_remove_is_not_credited) {
	auto old = Add("old.lwi", 2);
	auto newest = Add("new.lwi", 1);
	request.max_files = 1;
	auto result = MaintainCache(request, [&](auto const& path, std::error_code& ec) {
		fs::remove(old);
		return fs::remove(path, ec);
	});
	EXPECT_FALSE(fs::exists(old));
	EXPECT_TRUE(fs::exists(newest));
	EXPECT_EQ(0, result.removed_bytes);
	EXPECT_EQ(0, result.removed_entries);
	EXPECT_EQ(CacheBudget::Unknown, result.budget);
}

TEST_F(CacheCleanup, changed_candidates_stop_eviction) {
	enum Change : uint8_t { Disappear,
							Resize,
							Touch,
							AddCompanion,
							ReplaceWithDirectory };
	for (auto change : {Disappear, Resize, Touch, AddCompanion, ReplaceWithDirectory}) {
		SCOPED_TRACE(change);
		fs::remove_all(root / "next.lwi.dovi");
		Add("first.lwi", 3);
		auto next = Add("next.lwi", 2);
		auto newest = Add("new.lwi", 1);
		request.max_files = 1;
		auto result = MaintainCache(request, [&](auto const& path, std::error_code& ec) {
			if (path.filename() == "first.lwi") {
				if (change == Disappear) fs::remove(next);
				if (change == Resize) fs::resize_file(next, 4);
				if (change == Touch) fs::last_write_time(next, now);
				if (change == AddCompanion) Add("next.lwi.dovi", 2);
				if (change == ReplaceWithDirectory) {
					fs::remove(next);
					fs::create_directory(next);
				}
			}
			return fs::remove(path, ec);
		});
		EXPECT_EQ(CacheBudget::Unknown, result.budget);
		EXPECT_EQ(1, result.removed_entries);
		EXPECT_EQ(1, result.removed_bytes);
		EXPECT_TRUE(fs::exists(newest));
		EXPECT_EQ(change != Disappear, fs::exists(next));
	}
}

TEST_F(CacheCleanup, queue_uses_snapshot_and_completes_once_even_on_errors) {
	auto file = Add("old.lwi", 2);
	auto newest = Add("new.lwi", 1);
	auto gate = std::make_shared<std::promise<void>>();
	auto calls = std::make_shared<std::atomic<int>>(0);
	CleanCache(request, [calls, ready = gate->get_future().share()](auto const& result) {
		++*calls;
		EXPECT_EQ(0, result.removed_entries);
		EXPECT_EQ(std::future_status::ready, ready.wait_for(5s));
	});
	request.max_files = 1;
	CleanCache(request, [calls](auto const& result) {
		++*calls;
		EXPECT_EQ(1, result.removed_entries);
	});
	request.directory = newest;
	CleanCache(request, [calls](auto const& result) {
		++*calls;
		EXPECT_EQ(CacheBudget::Unknown, result.budget);
		EXPECT_GT(result.failures, 0);
	});
	request.directory = root / "gone";
	fs::create_directory(request.directory);
	CleanCache(request, [calls](auto const& result) {
		++*calls;
		EXPECT_EQ(CacheBudget::Within, result.budget);
		EXPECT_EQ(0, result.scanned);
	});
	fs::remove(request.directory);
	auto done = std::make_shared<std::promise<void>>();
	CleanCache(request, [done](auto const&) { done->set_value(); });
	gate->set_value();
	ASSERT_EQ(std::future_status::ready, done->get_future().wait_for(5s));
	EXPECT_EQ(4, calls->load());
	EXPECT_FALSE(fs::exists(file));
	EXPECT_TRUE(fs::exists(newest));
}
}
