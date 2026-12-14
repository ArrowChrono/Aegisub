#include "watched_file.h"

#include <exception>

void WatchedFile::NotifyError(std::string const& message) {
	if (error_callback)
		error_callback(message);
}

bool WatchedFile::SetTargetPaths(file_watch::Paths paths) {
	if (paths.empty()) {
		ClearTargetPath();
		return false;
	}
	target_path = paths.front();
	try {
		file_watch::Request request{.files = std::move(paths)};
		if (subscription) subscription.Update(std::move(request));
		else subscription = file_watch::Subscribe(std::move(request), [this](file_watch::Notice const& event) {
			if (!event.diagnostic.empty()) NotifyError(event.diagnostic);
			if (event.dirty && changed_callback) changed_callback(target_path);
		});
		return true;
	}
	catch (std::exception const& e) {
		subscription.Cancel();
		NotifyError(e.what());
		return false;
	}
}

bool WatchedFile::SetTargetPath(agi::fs::path const& path) {
	if (path.empty()) {
		ClearTargetPath();
		return false;
	}
	return SetTargetPaths({path});
}

void WatchedFile::ClearTargetPath() {
	subscription.Cancel();
	target_path.clear();
}
