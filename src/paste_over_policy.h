#pragma once

#include <cstddef>
#include <vector>

class AssDialogue;

namespace aegisub::paste_over_policy {

inline constexpr std::size_t FieldCount = 11;

enum FieldIndex : std::size_t {
	Comment = 0,
	Layer = 1,
	StartTime = 2,
	EndTime = 3,
	Style = 4,
	Actor = 5,
	MarginLeft = 6,
	MarginRight = 7,
	MarginVertical = 8,
	Effect = 9,
	Text = 10,
};

std::vector<bool> NormalizeFields(std::vector<bool> fields);
std::vector<bool> BuildAllFields(bool checked);
std::vector<bool> BuildTimesFields();
std::vector<bool> BuildTextFields();

struct Plan {
	std::vector<int> targets;
	std::size_t available_count = 0;
	bool requires_confirmation = false;
};

// selected_rows must contain unique, ascending indices within [0, row_count).
// A single selection targets rows downward from active_row, falling back to the
// selected row if active_row is unavailable. Multiple selections target only
// the selected rows. Targets are truncated to the source/destination capacity.
// Empty input has no targets and does not require confirmation.
[[nodiscard]] Plan BuildPlan(int row_count, int active_row, std::vector<int> const& selected_rows, std::size_t source_count);

// Apply the normalized 11-field mask with exact-millisecond time comparisons.
// Returns whether selected values changed; preserves Id, Row and ExtradataIds.
[[nodiscard]] bool ApplyFields(AssDialogue& destination, AssDialogue const& source, std::vector<bool> const& fields);

} // namespace aegisub::paste_over_policy
