#include "cache_cleanup.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/log.h>

#include <algorithm>
#include <ctime>
#include <exception>
#include <functional>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

void CleanCache(
	agi::fs::path const& directory,
	std::string const& file_type,
	uint64_t max_size,
	uint64_t max_files,
	uint64_t preserve_recent_seconds,
	std::function<void()> after_clean,
	std::string const& companion_extension) {
	static std::unique_ptr<agi::dispatch::Queue> queue;
	if (!queue)
		queue = agi::dispatch::Create();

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
			agi::fs::path path = directory / agi::fs::PathFromString(file);
			auto const modified_time = agi::fs::ModifiedTime(path);
			agi::fs::path companion;
			uint64_t size = agi::fs::Size(path);
			if (!companion_extension.empty()) {
				auto candidate = path;
				candidate += companion_extension;
				if (agi::fs::FileExists(candidate)) {
					size += agi::fs::Size(candidate);
					companion = std::move(candidate);
				}
			}
			cachefiles.push_back({
				.modified_time = modified_time,
				.path = std::move(path),
				.companion = std::move(companion),
				.size = size,
				.preserve_recent = preserve_recent_cutoff != 0 && modified_time >= preserve_recent_cutoff
			});
			total_size += size;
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

		int deleted = 0;
		for (auto const& i : cachefiles) {
			if ((total_size <= max_size && cachefiles.size() - deleted <= max_files) || cachefiles.size() - deleted < 2)
				break;
			if (i.preserve_recent)
				continue;

			try {
				if (!i.companion.empty()) {
					agi::fs::Remove(i.companion);
				}
				agi::fs::Remove(i.path);
				LOG_D("utils/clean_cache") << "deleted " << agi::fs::PathToString(i.path);
			}
			catch (agi::Exception const& e) {
				LOG_D("utils/clean_cache") << "failed to delete file " << agi::fs::PathToString(i.path) << ": " << e.GetMessage();
				continue;
			}

			total_size -= i.size;
			++deleted;
		}

		LOG_D("utils/clean_cache") << "deleted " << deleted << " files, exiting";
		run_after_clean();
	});
}
