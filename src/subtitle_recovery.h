#pragma once

#include <libaegisub/fs_fwd.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

class AssFile;

namespace subtitle_recovery {
// Only the controller touches revisions. The worker shares just the result,
// so a document replacement or foreground save can retire it immediately.
class PeriodicSave {
	enum class Result { Writing,
						Failed,
						Written };
	std::shared_ptr<std::atomic<Result>> pending;
	uint64_t document = 0;
	int revision = 0;
	std::optional<int> saved = 0;

	public:
	void Saved(int id) {
		saved = id;
		pending.reset();
	}
	bool Due(uint64_t generation, int current) {
		if (pending) {
			auto result = pending->load();
			if (result == Result::Writing) return false;
			if (result == Result::Written && document == generation) {
				// An intervening edit or undo displaced the previous backup even
				// when the written snapshot no longer matches the live revision.
				if (revision == current)
					saved = revision;
				else
					saved.reset();
			}
			pending.reset();
		}
		return current != saved;
	}
	std::function<void()> Prepare(uint64_t generation, int current, AssFile const& source, std::function<bool(AssFile&)> write);
};

enum class Kind { Periodic,
				  Recovered,
				  Original };
struct Version {
	std::string name;
	std::string timestamp;
	unsigned sequence = 0;
};
agi::fs::path Directory(agi::fs::path configured, agi::fs::path const& source);
agi::fs::path OriginalName(agi::fs::path const& source);
std::optional<Version> Parse(std::string filename, Kind kind);
agi::fs::path WriteCopy(agi::fs::path const& directory, agi::fs::path const& source, Kind kind, std::string const& timestamp, std::function<void(agi::fs::path const&)> const& write);
}
