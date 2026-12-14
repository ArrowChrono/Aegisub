#pragma once

#include "watched_file.h"

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

class UiTimerHost;

class FontUsageInventoryWatcher final {
	struct Binding;
	file_watch::Subscription subscription;
	bool managed = false;
	std::vector<agi::fs::path> sources;
	std::vector<agi::fs::path> discovered_directories;
	std::map<std::string, std::unique_ptr<Binding>> subscriptions;
	using BackendFactory = std::function<std::unique_ptr<FileSystemWatcherBackend>()>;
	BackendFactory create_backend;
	std::unique_ptr<UiTimer> debounce;
	std::unique_ptr<UiTimer> deadline;
	std::function<void()> changed;
	std::function<void(std::string const&)> error;
	bool recursive = false;
	bool pending = false;
	bool available = true;
	bool has_directory_plan = false;
	std::set<std::string> rebind;

	bool Reconcile();
	bool UpdateSubscription();
	void Flush();
	bool AffectsSources(agi::fs::path const& path) const;
	void OnFileSystemWatchEvent(FileSystemWatchEvent const& event);

	public:
	FontUsageInventoryWatcher(std::function<void()> changed, std::function<void(std::string const&)> error);
	FontUsageInventoryWatcher(std::function<void()> changed, std::function<void(std::string const&)> error,
							  UiTimerHost& timers, BackendFactory create_backend);
	~FontUsageInventoryWatcher();
	void SetSources(std::vector<agi::fs::path> const& inputs, bool recursive);
	bool UpdateDirectories(std::vector<agi::fs::path> const& directories);
	void Stop();
	bool IsAvailable() const { return available; }
};
