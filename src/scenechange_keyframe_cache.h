#pragma once

#include <libaegisub/fs_fwd.h>

#include <string>

namespace scenechange::cache {

agi::fs::path GetFilename(agi::fs::path const& video, std::string const& backend_token);
bool IsCachePath(agi::fs::path const& path);
void Record(agi::fs::path const& cache, agi::fs::path const& video);
void Clean();
void RemoveInvalid(agi::fs::path const& cache);

}
