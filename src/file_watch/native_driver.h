#pragma once
#include "directory_watch.h"
#include "watch_api.h"
#include <string_view>

namespace file_watch {
WatchApi LoadWatchApi(std::string_view name);
std::unique_ptr<Driver> OpenNative(Receive receive);
}
