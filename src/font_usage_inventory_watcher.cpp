#include "font_usage_inventory_watcher.h"

#include "threaded_ui_timer.h"

#include <libaegisub/fs.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <utility>

namespace {
agi::fs::path Absolute(agi::fs::path const& path) {
	if (path.is_absolute()) return path.lexically_normal();
	std::error_code error;
	auto result = std::filesystem::absolute(path, error);
	return (error ? path : result).lexically_normal();
}

std::string Key(agi::fs::path const& path) {
	auto normalized = Absolute(path);
#ifdef _WIN32
	auto wide = normalized.native();
	std::ranges::transform(wide, wide.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
	normalized = wide;
#endif
	auto key = agi::fs::PathToGenericString(normalized);
	while (key.size() > agi::fs::PathToGenericString(normalized.root_path()).size() && key.back() == '/') key.pop_back();
	return key;
}

bool SameOrBelow(agi::fs::path const& path, agi::fs::path const& root) {
	auto child = Key(path);
	auto parent = Key(root);
	return child == parent || (child.size() > parent.size() && child.starts_with(parent) &&
							   (parent.back() == '/' || child[parent.size()] == '/'));
}

}

struct FontUsageInventoryWatcher::Binding final : FileSystemWatcherListener {
	FontUsageInventoryWatcher& owner;
	std::string key;
	std::unique_ptr<FileSystemWatcherBackend> backend;

	Binding(FontUsageInventoryWatcher& owner, std::string key)
		: owner(owner), key(std::move(key)), backend(owner.create_backend()) {}
	~Binding() override { if (backend) backend->Reset(); }

	void OnFileSystemWatchEvent(FileSystemWatchEvent const& event) override {
		owner.OnFileSystemWatchEvent(event);
	}
	void OnFileSystemWatchWarning(std::string const& message) override {
		if (owner.error) owner.error(message);
	}
	void OnFileSystemWatchError(std::string const& message) override {
		owner.available = false;
		owner.rebind.insert(key);
		if (owner.error) owner.error(message);
	}
};

FontUsageInventoryWatcher::FontUsageInventoryWatcher(std::function<void()> changed,
													 std::function<void(std::string const&)> error)
	: managed(file_watch::Current() != nullptr), create_backend(CreateWxFileSystemWatcherBackend),
	  changed(std::move(changed)), error(std::move(error)) {
	if (!managed) {
		auto timers = CreateThreadedUiTimerHost();
		debounce = timers->CreateTimer([this] { Flush(); });
		deadline = timers->CreateTimer([this] { Flush(); });
	}
}

FontUsageInventoryWatcher::FontUsageInventoryWatcher(std::function<void()> changed, std::function<void(std::string const&)> error,
													 UiTimerHost& timers, BackendFactory create_backend)
	: create_backend(std::move(create_backend)),
	  debounce(timers.CreateTimer([this] { Flush(); })),
	  deadline(timers.CreateTimer([this] { Flush(); })),
	  changed(std::move(changed)), error(std::move(error)) {
}

FontUsageInventoryWatcher::~FontUsageInventoryWatcher() { Stop(); }

void FontUsageInventoryWatcher::SetSources(std::vector<agi::fs::path> const& inputs, bool recurse) {
	Stop();
	recursive = recurse;
	for (auto const& path : inputs) sources.push_back(Absolute(path));
	Reconcile();
}

bool FontUsageInventoryWatcher::UpdateDirectories(std::vector<agi::fs::path> const& directories) {
	if (managed && subscription && available && has_directory_plan && discovered_directories == directories) return false;
	discovered_directories = directories;
	has_directory_plan = true;
	return Reconcile();
}

bool FontUsageInventoryWatcher::UpdateSubscription() {
	if (sources.empty()) return false;
	file_watch::Request request{.inventory = true};
	for (auto const& source : sources) {
		std::error_code ec;
		if (!std::filesystem::is_directory(source, ec)) {
			request.files.push_back(source);
			continue;
		}
		request.directories.push_back(source);
#ifdef _WIN32
		if (recursive && source != source.root_path()) request.trees.push_back(source);
#endif
		// Scan owns enumeration and link exclusion. Its ancestor hints are
		// already covered by the service and must not match unrelated siblings.
		if (recursive)
			for (auto const& path : discovered_directories)
				if (SameOrBelow(path, source) && Key(path) != Key(source)) request.directories.push_back(path);
	}
	try {
		if (subscription) return subscription.Update(std::move(request));
		subscription = file_watch::Current()->Subscribe(std::move(request), [this](file_watch::Notice const& event) {
			available = !event.unavailable;
			if (!event.diagnostic.empty() && error) error(event.diagnostic);
			if (event.dirty && changed) changed();
		});
		available = true;
		return true;
	}
	catch (std::exception const& e) {
		subscription.Cancel();
		available = false;
		if (error) error(e.what());
		return false;
	}
}

bool FontUsageInventoryWatcher::Reconcile() {
	if (managed) return UpdateSubscription();
	std::map<std::string, agi::fs::path> desired;
	auto add = [&](agi::fs::path const& path) {
		if (!path.empty()) desired.try_emplace(Key(path), Absolute(path));
	};
	if (has_directory_plan)
		for (auto const& directory : discovered_directories) add(directory);
	else
		for (auto const& source : sources) add(source.parent_path());
	bool modified = false;
	for (auto entry = subscriptions.begin(); entry != subscriptions.end();) {
		if (!desired.contains(entry->first) || rebind.contains(entry->first)) {
			entry = subscriptions.erase(entry);
			modified = true;
		}
		else
			++entry;
	}
	rebind.clear();
	available = true;
	for (auto const& [key, path] : desired) {
		if (subscriptions.contains(key)) continue;
		auto binding = std::make_unique<Binding>(*this, key);
		if (binding->backend && binding->backend->WatchDirectory(path, binding.get())) {
			subscriptions.emplace(key, std::move(binding));
			modified = true;
		}
		else {
			available = false;
			if (error) error("Failed to watch directory: " + agi::fs::PathToString(path));
		}
	}
	return modified;
}

void FontUsageInventoryWatcher::Stop() {
	subscription.Cancel();
	if (debounce) debounce->Stop();
	if (deadline) deadline->Stop();
	pending = false;
	subscriptions.clear();
	discovered_directories.clear();
	sources.clear();
	rebind.clear();
	has_directory_plan = false;
	available = true;
}

bool FontUsageInventoryWatcher::AffectsSources(agi::fs::path const& path) const {
	if (path.empty()) return false;
	for (auto const& source : sources) {
		if (Key(path) == Key(source) || SameOrBelow(source, path)) return true;
		if (recursive ? SameOrBelow(path, source) : Key(path.parent_path()) == Key(source)) return true;
	}
	return false;
}

void FontUsageInventoryWatcher::OnFileSystemWatchEvent(FileSystemWatchEvent const& event) {
	if (!AffectsSources(event.path) && !AffectsSources(event.new_path)) return;
	// Overflow loses notifications, but the directory binding remains live.
	if (event.kind == FileSystemWatchEventKind::Created || event.kind == FileSystemWatchEventKind::Deleted ||
		event.kind == FileSystemWatchEventKind::Renamed) {
		if (!event.path.empty() && subscriptions.contains(Key(event.path))) rebind.insert(Key(event.path));
		if (!event.new_path.empty() && subscriptions.contains(Key(event.new_path))) rebind.insert(Key(event.new_path));
	}
	if (!pending) {
		pending = true;
		deadline->StartOnce(1000);
	}
	debounce->StartOnce(150);
}

void FontUsageInventoryWatcher::Flush() {
	if (!pending) return;
	pending = false;
	debounce->Stop();
	deadline->Stop();
	if (changed) changed();
}
