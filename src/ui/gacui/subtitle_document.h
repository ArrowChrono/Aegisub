#pragma once

#include "presentation/presentation_contract.h"
#include "subtitle_grid_selection_policy.h"

#include <libaegisub/fs_fwd.h>

#include <cstddef>
#include <memory>
#include <stop_token>
#include <string>
#include <vector>

class AssDialogue;
class AssFile;

namespace aegisub::gacui {

// Owns an immutable ASS snapshot and host-local selection, not an editing session.
class SubtitleDocument {
	std::unique_ptr<AssFile const> file;
	std::vector<AssDialogue const *> rows;
	std::vector<int> selected_rows;
	presentation::Revision revision = 0;
	int active_row = -1;
	int anchor_row = -1;

	void ApplySelection(subtitle_grid_selection_policy::SelectionPlan const& plan);

	public:
	static constexpr int MaxWindowRows = 512;
	static constexpr std::size_t MaxFieldBytes = 4096;

	SubtitleDocument();
	~SubtitleDocument();
	SubtitleDocument(SubtitleDocument const&) = delete;
	SubtitleDocument& operator=(SubtitleDocument const&) = delete;

	// Parsing and indexing finish before replacing the current snapshot. Errors
	// propagate to the host without changing the document or its selection.
	void Load(agi::fs::path const& filename, std::string const& encoding = "UTF-8", std::stop_token const& stop = {});

	// Publish a worker-prepared snapshot with fresh selection and a local revision.
	// The source receives the previous snapshot and remains valid for destruction.
	void Adopt(SubtitleDocument&& loaded);

	[[nodiscard]] bool HasDocument() const { return static_cast<bool>(file); }
	[[nodiscard]] int RowCount() const { return static_cast<int>(rows.size()); }
	[[nodiscard]] presentation::Revision Revision() const { return revision; }
	[[nodiscard]] int ActiveRow() const { return active_row; }
	[[nodiscard]] int AnchorRow() const { return anchor_row; }
	[[nodiscard]] std::vector<int> const& SelectedRows() const { return selected_rows; }

	// Returns at most MaxWindowRows and MaxFieldBytes UTF-8 bytes per string.
	// Truncation adds an ellipsis; the underlying ASS text is never changed.
	[[nodiscard]] presentation::SubtitleGridWindow QueryRows(int first_row, int row_count) const;

	subtitle_grid_selection_policy::SelectionPlan SelectMouse(
		int target_row,
		subtitle_grid_selection_policy::ModifierState modifiers = {},
		bool dragging = false,
		bool double_click = false);
	subtitle_grid_selection_policy::SelectionPlan SelectKeyboard(
		int target_row,
		subtitle_grid_selection_policy::ModifierState modifiers = {});
};

}
