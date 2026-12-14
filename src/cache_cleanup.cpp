#include "cache_cleanup.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/log.h>

#include <algorithm>
#include <ctime>
#include <exception>
#include <filesystem>
#include <functional>
#include <limits>
#include <utility>
#include <vector>

namespace {
bool IsCacheFile(agi::fs::path const& path) {
	std::error_code ec;
	auto const status = std::filesystem::symlink_status(path, ec);
	if (ec && ec != std::errc::no_such_file_or_directory)
		LOG_D("utils/clean_cache") << "cannot inspect " << agi::fs::PathToString(path) << ": " << ec.message();
	return std::filesystem::is_regular_file(status);
}
}

void CleanCache(
	agi::fs::path const& directory,
	std::string const& file_type,
	uint64_t max_size,
	uint64_t max_files,
	uint64_t preserve_recent_seconds,
	std::function<void()> after_clean,
	std::string const& companion_extension) {
	static auto const queue = agi::dispatch::Create();

	max_size <<= 20;
	if (max_files == 0)
		max_files = std::numeric_limits<uint64_t>::max();
	queue->Async([=] {
		auto run_after_clean = [&] {
			if (!after_clean)
				return;

			try {
				after_clean();
			}
			catch (agi::Exception const& e) {
				LOG_D("utils/clean_cache") << "post-clean callback failed: " << e.GetMessage();
			}
			catch (std::exception const& e) {
				LOG_D("utils/clean_cache") << "post-clean callback failed: " << e.what();
			}
			catch (...) {
				LOG_D("utils/clean_cache") << "post-clean callback failed";
			}
		};

		LOG_D("utils/clean_cache") << "cleaning " << agi::fs::PathToString(directory / file_type);
		uint64_t total_size = 0;
		time_t const preserve_recent_cutoff = preserve_recent_seconds == 0
			? 0
			: std::max<time_t>(0, std::time(nullptr) - static_cast<time_t>(preserve_recent_seconds));
		struct cache_item {
			int64_t modified_time = 0;
			agi::fs::path path;
			agi::fs::path companion;
			uint64_t size = 0;
			bool preserve_recent = false;
		};
		std::vector<cache_item> cachefiles;
		for (auto const& file : agi::fs::DirectoryIterator(directory, file_type)) {
			cache_item item;
			item.path = directory / agi::fs::PathFromString(file);
			if (!IsCacheFile(item.path))
				continue;
			try {
				item.modified_time = agi::fs::ModifiedTime(item.path);
				item.size = agi::fs::Size(item.path);
			}
			catch (agi::fs::FileNotFound const&) {
				continue;
			}
			catch (agi::fs::NotAFile const&) {
				continue;
			}
			if (!companion_extension.empty()) {
				auto candidate = item.path;
				candidate += companion_extension;
				if (IsCacheFile(candidate)) {
					try {
						item.size += agi::fs::Size(candidate);
						item.companion = std::move(candidate);
					}
					catch (agi::fs::FileNotFound const&) {
						// The companion disappeared during the scan. The index still counts.
					}
					catch (agi::fs::NotAFile const&) {
						// A directory replaced the companion during the scan.
					}
				}
			}
			item.preserve_recent = preserve_recent_cutoff != 0 && item.modified_time >= preserve_recent_cutoff;
			total_size += item.size;
			cachefiles.push_back(std::move(item));
		}

		if (cachefiles.size() <= max_files && total_size <= max_size) {
			LOG_D("utils/clean_cache")
				<< "cache does not need cleaning (maxsize=" << max_size
				<< ", cursize=" << total_size
				<< ", maxfiles=" << max_files
				<< ", numfiles=" << cachefiles.size()
				<< "), exiting";
			run_after_clean();
			return;
		}

		sort(begin(cachefiles), end(cachefiles), [](cache_item const& a, cache_item const& b) {
			return a.modified_time < b.modified_time;
		});

		auto remaining = cachefiles.size();
		for (auto const& i : cachefiles) {
			if ((total_size <= max_size && remaining <= max_files) || remaining < 2)
				break;
			if (i.preserve_recent)
				continue;

			try {
				// Remove also accepts empty directories. Recheck after sorting.
				if (IsCacheFile(i.path)) {
					if (!i.companion.empty() && IsCacheFile(i.companion))
						agi::fs::Remove(i.companion);
					if (agi::fs::Remove(i.path))
						LOG_D("utils/clean_cache") << "deleted " << agi::fs::PathToString(i.path);
				}
			}
			catch (agi::Exception const& e) {
				LOG_D("utils/clean_cache") << "failed to delete file " << agi::fs::PathToString(i.path) << ": " << e.GetMessage();
				continue;
			}

			total_size -= i.size;
			--remaining;
		}

		LOG_D("utils/clean_cache") << remaining << " cache entries remaining, exiting";
		run_after_clean();
	});
}
