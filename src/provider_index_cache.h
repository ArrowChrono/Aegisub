#pragma once

#include "cache_cleanup.h"

#include <string>
#include <vector>

namespace aegisub::provider_index_cache {

struct Description {
	std::string directory;
	std::string suffix;
	std::string size_option;
	std::string files_option;
	std::string companion_suffix;
};

agi::fs::path BuildFilename(agi::fs::path const& media_filename, Description const& cache,
                            std::vector<std::string> const& parts = {});
agi::fs::path CacheDirectory(Description const& cache);
void Clean(Description const& cache, CacheCompletion complete = {});
void TouchAndClean(Description const& cache, agi::fs::path const& index);

}
