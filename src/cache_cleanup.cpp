#include "cache_cleanup.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/log.h>
#include <libaegisub/string_utils.h>

#include <algorithm>
#include <filesystem>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

namespace {
namespace fs = std::filesystem;

struct Snapshot {
	uintmax_t bytes;
	fs::file_time_type modified;
	bool operator==(Snapshot const&) const = default;
};

struct Entry {
	agi::fs::path path;
	Snapshot primary;
	agi::fs::path companion;
	std::optional<Snapshot> side;
};

std::optional<Snapshot> Inspect(agi::fs::path const& path) {
	// symlink_status reports a missing path as not_found, but throws on access errors.
	if (!fs::is_regular_file(fs::symlink_status(path)))
		return {};
	return Snapshot{.bytes = fs::file_size(path), .modified = fs::last_write_time(path)};
}

bool Matches(agi::fs::path const& path, std::string const& suffix) {
#ifdef _WIN32
	return agi::util::strings::iends_with(agi::fs::PathToString(path.filename()), suffix);
#else
	return path.filename().native().ends_with(suffix);
#endif
}
}

CacheResult MaintainCache(CacheRequest const& request, CacheRemoval const& remove) {
	CacheResult result;
	std::vector<Entry> entries;
	uint64_t bytes = 0;
	try {
		// DirectoryIterator masks open errors as an empty range. Only a missing root is empty.
		std::error_code ec;
		fs::directory_iterator it(request.directory, ec);
		if (ec == std::errc::no_such_file_or_directory) {
			result.budget = CacheBudget::Within;
			return result;
		}
		if (ec)
			throw fs::filesystem_error("open cache", request.directory, ec);
		for (auto const& file : it) {
			auto const& path = file.path();
			if (!Matches(path, request.suffix))
				continue;
			auto primary = Inspect(path);
			if (!primary)
				continue;
			Entry entry{.path = path, .primary = *primary};
			if (!request.companion_suffix.empty()) {
				entry.companion = path;
				entry.companion += request.companion_suffix;
				entry.side = Inspect(entry.companion);
			}
			auto const extra = entry.side ? entry.side->bytes : 0;
			auto const available = std::numeric_limits<uint64_t>::max() - bytes;
			if (primary->bytes > available || extra > available - primary->bytes) {
				++result.failures;
				return result;
			}
			bytes += primary->bytes + extra;
			entries.push_back(std::move(entry));
			++result.scanned;
		}

		auto over = [&] {
			return bytes > request.max_bytes || (request.max_files && result.scanned - result.removed_entries > request.max_files);
		};
		if (!over()) {
			result.budget = CacheBudget::Within;
			return result;
		}
		std::ranges::sort(entries, {}, [](Entry const& e) { return e.primary.modified; });
		auto const cutoff = fs::file_time_type::clock::now() - request.preserve_recent;
		auto erase = [&](agi::fs::path const& path, Snapshot const& snapshot) {
			ec.clear();
			if (remove ? remove(path, ec) : fs::remove(path, ec)) {
				bytes -= snapshot.bytes;
				result.removed_bytes += snapshot.bytes;
				return true;
			}
			if (ec) {
				++result.failures;
				LOG_D("utils/clean_cache") << "cannot remove " << agi::fs::PathToString(path) << ": " << ec.message();
			}
			return false;
		};
		for (auto const& entry : entries) {
			if (!over() || result.scanned - result.removed_entries < 2)
				break;
			if (request.preserve_recent.count() && entry.primary.modified >= cutoff) {
				++result.protected_entries;
				continue;
			}
			// A changed candidate invalidates the budget. Never spend stale bytes on newer files.
			if (Inspect(entry.path) != entry.primary || (!entry.companion.empty() && Inspect(entry.companion) != entry.side))
				return result;
			if (entry.side) {
				if (!erase(entry.companion, *entry.side)) {
					if (!ec || Inspect(entry.companion) != entry.side)
						return result;
					continue;
				}
				if (Inspect(entry.path) != entry.primary)
					return result;
			}
			if (erase(entry.path, entry.primary))
				++result.removed_entries;
			else if (!ec || Inspect(entry.path) != entry.primary)
				return result;
		}
		result.budget = over() ? CacheBudget::Over : CacheBudget::Within;
	}
	catch (fs::filesystem_error const& e) {
		++result.failures;
		LOG_D("utils/clean_cache") << e.what();
	}
	return result;
}

void CleanCache(CacheRequest request, CacheCompletion complete) {
	static auto const queue = agi::dispatch::Create();
	queue->Async([request = std::move(request), complete = std::move(complete)] {
		CacheResult result;
		try {
			result = MaintainCache(request);
		}
		catch (agi::Exception const& e) {
			++result.failures;
			LOG_D("utils/clean_cache") << e.GetMessage();
		}
		catch (std::exception const& e) {
			++result.failures;
			LOG_D("utils/clean_cache") << e.what();
		}
		if (!complete)
			return;
		try {
			complete(result);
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
	});
}
