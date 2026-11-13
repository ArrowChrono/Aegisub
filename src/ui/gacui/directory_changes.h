#pragma once

#include "../../watched_file.h"

#include <functional>
#include <memory>

namespace aegisub::gacui {

std::unique_ptr<FileSystemWatcherBackend> CreateDirectoryChangesBackend(
	std::function<agi::fs::path()> target);

}
