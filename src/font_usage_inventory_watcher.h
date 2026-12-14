#pragma once

#include "file_watch/directory_watch.h"

class FontUsageInventoryWatcher final {
	file_watch::Subscription subscription;
	file_watch::Paths sources;
	file_watch::Paths discovered_directories;
	std::function<void()> changed;
	std::function<void(std::string const&)> error;
	bool recursive = false;
	bool available = true;
	bool has_directory_plan = false;

	bool UpdateSubscription();

	public:
	FontUsageInventoryWatcher(std::function<void()> changed, std::function<void(std::string const&)> error);
	~FontUsageInventoryWatcher();
	void SetSources(file_watch::Paths const& inputs, bool recursive);
	bool UpdateDirectories(file_watch::Paths const& directories);
	void Stop();
	bool IsAvailable() const { return available; }
};
