#include <main.h>
#include "../../src/font_usage_inventory_watcher.h"
#include <libaegisub/fs.h>
#include <memory>
#include <vector>

namespace {
struct Subscription {
	agi::fs::path directory;
	FileSystemWatcherListener *listener = nullptr;
	int resets = 0;
	bool success = true;
};
class Backend final : public FileSystemWatcherBackend {
	std::shared_ptr<Subscription> state;

	public:
	explicit Backend(std::shared_ptr<Subscription> state) : state(std::move(state)) {}
	bool WatchDirectory(agi::fs::path const& directory, FileSystemWatcherListener *listener) override {
		state->directory = directory;
		state->listener = listener;
		return state->success;
	}
	void Reset() override {
		++state->resets;
		state->listener = nullptr;
	}
};
TEST(font_usage_inventory_watcher, injected_backend_arms_before_discovery_and_fills_subscription_gap) {
	std::vector<std::shared_ptr<Subscription>> subscriptions;
	FontUsageInventoryWatcher watcher([] {}, [](auto const&) {}, [&] {
        auto state = std::make_shared<Subscription>();
        subscriptions.push_back(state);
        return std::make_unique<Backend>(state); });
	auto root = std::filesystem::absolute("inventory-fixture").lexically_normal();
	watcher.SetSources({root}, true);
	ASSERT_EQ(1u, subscriptions.size());
	EXPECT_EQ(root.parent_path(), subscriptions[0]->directory);
	EXPECT_TRUE(watcher.UpdateDirectories({root, root / "nested"}));
	ASSERT_EQ(3u, subscriptions.size());
	EXPECT_EQ(1, subscriptions[0]->resets);
	EXPECT_EQ(root, subscriptions[1]->directory);
	EXPECT_EQ(root / "nested", subscriptions[2]->directory);
	EXPECT_FALSE(watcher.UpdateDirectories({root, root / "nested"}));
	watcher.Stop();
	EXPECT_EQ(1, subscriptions[1]->resets);
	EXPECT_EQ(nullptr, subscriptions[1]->listener);
	EXPECT_EQ(1, subscriptions[2]->resets);
}
TEST(font_usage_inventory_watcher, replacing_sources_tears_down_old_subscriptions) {
	std::vector<std::shared_ptr<Subscription>> subscriptions;
	FontUsageInventoryWatcher watcher([] {}, [](auto const&) {}, [&] {
        auto state = std::make_shared<Subscription>();
        subscriptions.push_back(state);
        return std::make_unique<Backend>(state); });
	watcher.SetSources({"first/input.ass"}, false);
	watcher.SetSources({"second/input.ass"}, false);
	ASSERT_EQ(2u, subscriptions.size());
	EXPECT_EQ(1, subscriptions[0]->resets);
	EXPECT_EQ(nullptr, subscriptions[0]->listener);
	EXPECT_EQ(std::filesystem::absolute("second").lexically_normal(), subscriptions[1]->directory);
}
TEST(font_usage_inventory_watcher, unavailable_backend_is_visible_and_retry_rearms) {
	bool success = false;
	int errors = 0;
	FontUsageInventoryWatcher watcher([] {}, [&](auto const&) { ++errors; }, [&] {
        auto state = std::make_shared<Subscription>();
        state->success = success;
        return std::make_unique<Backend>(state); });
	watcher.SetSources({"inventory-fixture/input.ass"}, false);
	EXPECT_FALSE(watcher.IsAvailable());
	EXPECT_EQ(1, errors);
	success = true;
	watcher.SetSources({"inventory-fixture/input.ass"}, false);
	EXPECT_TRUE(watcher.IsAvailable());
	EXPECT_EQ(1, errors);
}
}
