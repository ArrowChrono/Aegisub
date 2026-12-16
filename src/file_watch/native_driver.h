#pragma once
#include "directory_watch.h"
#include "watch_api.h"
#include <string_view>

#ifdef AEGISUB_STATIC_RUNTIME
extern "C" int32_t AGI_WATCH_CALL aegisub_watch_get_api(uint32_t, WatchApi *);
#endif

namespace file_watch {
WatchApi LoadWatchApi(std::string_view name);
std::unique_ptr<Driver> OpenNative(Receive receive);
}
