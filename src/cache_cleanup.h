#pragma once

#include <libaegisub/fs_fwd.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <system_error>

struct CacheRequest {
	agi::fs::path directory;
	std::string suffix;
	uint64_t max_bytes;
	uint64_t max_files; // Zero disables only the count limit.
	std::chrono::seconds preserve_recent{};
	std::string companion_suffix;
};

enum class CacheBudget : uint8_t { Within, Over, Unknown };

struct CacheResult {
	uint64_t scanned = 0;
	uint64_t removed_entries = 0;
	uint64_t removed_bytes = 0;
	uint64_t protected_entries = 0;
	uint64_t failures = 0;
	CacheBudget budget = CacheBudget::Unknown;
};

using CacheRemoval = std::function<bool(agi::fs::path const&, std::error_code&)>;
using CacheCompletion = std::function<void(CacheResult const&)>;

/// Synchronous algorithm. The optional removal operation follows filesystem::remove semantics.
CacheResult MaintainCache(CacheRequest const& request, CacheRemoval const& remove = {});

/// Production maintenance is serialized across all caches.
void CleanCache(CacheRequest request, CacheCompletion complete = {});
