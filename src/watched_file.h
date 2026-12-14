#pragma once

#include "file_watch/directory_watch.h"

#include <utility>

// One logical subtitle and its companion files share a single notification.
class WatchedFile final {
	agi::fs::path target_path;
	std::function<void(agi::fs::path const&)> changed_callback;
	std::function<void(std::string const&)> error_callback;
	file_watch::Subscription subscription;

	void NotifyError(std::string const& message);

public:
	WatchedFile() = default;
	WatchedFile(WatchedFile const&) = delete;
	WatchedFile& operator=(WatchedFile const&) = delete;
	bool SetTargetPaths(file_watch::Paths paths);
	bool SetTargetPath(agi::fs::path const& path);
	void ClearTargetPath();

	agi::fs::path const& GetTargetPath() const { return target_path; }
	void SetChangedCallback(std::function<void(agi::fs::path const&)> callback) {
		changed_callback = std::move(callback);
	}
	void SetErrorCallback(std::function<void(std::string const&)> callback) {
		error_callback = std::move(callback);
	}
};
