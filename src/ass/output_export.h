#pragma once
#include "output_optimization.h"
#include <libaegisub/fs_fwd.h>
#include <stop_token>

class AssFile;
namespace aegisub::ass {
// Compare persisted ASS fields in file order, ignoring in-memory identities.
bool SameScript(AssFile const& expected, AssFile const& actual);

// Only Consolidate may join selected events in the detached output copy.
enum class OutputPreset : std::uint8_t { Editable,
										 Compact,
										 PreserveSources,
										 Consolidate };
struct ExportSettings {
	std::vector<Target> targets;
	OutputPreset preset = OutputPreset::Editable;
	Fields protected_sources = 0;
	OutputBudget budget;
};
enum class OutputStatus : std::uint8_t { Changed,
										 Unchanged,
										 Comment,
										 Effect,
										 Animation,
										 Karaoke,
										 Drawing,
										 Unsupported,
										 Merged };
struct OutputRow {
	size_t ordinal;
	int start_ms, end_ms, output_end_ms;
	size_t merged_into = 0;
	std::string before, after;
	OutputStatus status = OutputStatus::Unchanged;
	size_t candidates = 0;
	double error = 0;
	std::optional<TargetFailure> failure;
};
class OutputExport {
	LineVersion version;
	std::vector<int> selected, order;
	ExportSettings settings;
	std::shared_ptr<AssFile const> original;
	std::vector<OutputRow> rows;

	public:
	OutputExport(AssFile& file, LineVersion version, std::vector<int> selected, ExportSettings settings);
	[[nodiscard]] std::span<OutputRow const> Rows() const { return rows; }
	void Publish(AssFile& live, LineVersion current, std::span<int const> selection, agi::fs::path const& path, std::stop_token stop = {}) const;
};
}