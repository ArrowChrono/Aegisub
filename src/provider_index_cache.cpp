#include "provider_index_cache.h"

#include "options.h"

#include <libaegisub/crc32.h>
#include <libaegisub/fs.h>
#include <libaegisub/log.h>
#include <libaegisub/path.h>

#include <filesystem>
#include <utility>

namespace aegisub::provider_index_cache {
namespace {

constexpr int kDefaultCacheSizeMb = 42;
constexpr int kDefaultCacheFiles = 20;

bool IsTokenPath(std::string const& path) {
	return !path.empty() && path[0] == '?';
}

agi::fs::path FallbackCachePath(std::string path) {
	if (IsTokenPath(path))
		path.erase(0, 1);
	for (auto& ch : path) {
		if (ch == '?' || ch == ':')
			ch = '_';
	}
	return std::filesystem::temp_directory_path() / "aegisub-core-cache" / agi::fs::PathFromString(path);
}

agi::fs::path DecodeCachePath(std::string const& path) {
	if (config::path) {
		auto decoded = config::path->Decode(path);
		if (!IsTokenPath(path) || !IsTokenPath(agi::fs::PathToString(decoded)))
			return decoded;
	}

	if (IsTokenPath(path))
		return FallbackCachePath(path);

	return agi::fs::PathFromString(path);
}

}

agi::fs::path BuildFilename(agi::fs::path const& media_filename, Description const& cache,
                            std::vector<std::string> const& parts) {
	auto filename = std::to_string(agi::util::crc32(agi::fs::PathToString(media_filename)))
		+ "_" + std::to_string(agi::fs::Size(media_filename))
		+ "_" + std::to_string(agi::fs::ModifiedTime(media_filename));
	for (auto const& part : parts)
		filename += "_" + part;
	return CacheDirectory(cache) / agi::fs::PathFromString(filename + cache.suffix);
}

agi::fs::path CacheDirectory(Description const& cache) {
	auto directory = DecodeCachePath(cache.directory);
	agi::fs::CreateDirectory(directory);
	return directory;
}

void Clean(Description const& cache, CacheCompletion complete) {
	auto const mib = config::GetIntOptionOrDefault(cache.size_option, kDefaultCacheSizeMb);
	auto const files = config::GetIntOptionOrDefault(cache.files_option, kDefaultCacheFiles);
	CleanCache({.directory = DecodeCachePath(cache.directory), .suffix = cache.suffix,
		.max_bytes = static_cast<uint64_t>(mib) << 20, .max_files = static_cast<uint64_t>(files),
		.companion_suffix = cache.companion_suffix}, std::move(complete));
}

void TouchAndClean(Description const& cache, agi::fs::path const& index) {
	try {
		agi::fs::Touch(index);
		Clean(cache);
	}
	catch (agi::Exception const& e) {
		LOG_W("provider/cache") << "Index maintenance failed: " << e.GetMessage();
	}
	catch (std::exception const& e) {
		LOG_W("provider/cache") << "Index maintenance failed: " << e.what();
	}
}

}
