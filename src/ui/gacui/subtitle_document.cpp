#include "subtitle_document.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_io_core.h"
#include "presentation/subtitle_grid_projection.h"

#include <libaegisub/exception.h>

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace aegisub::gacui {
namespace {

void BoundField(std::string& value) {
	if (value.size() <= SubtitleDocument::MaxFieldBytes)
		return;

	constexpr auto ellipsis = "\xE2\x80\xA6";
	std::size_t length = SubtitleDocument::MaxFieldBytes - 3;
	while (length > 0 && (static_cast<unsigned char>(value[length]) & 0xC0) == 0x80)
		--length;
	std::string bounded(value.data(), length);
	bounded.append(ellipsis);
	value.swap(bounded);
}

}

SubtitleDocument::SubtitleDocument() = default;
SubtitleDocument::~SubtitleDocument() = default;

void SubtitleDocument::Load(agi::fs::path const& filename, std::string const& encoding, std::stop_token const& stop) {
	auto loaded = std::make_unique<AssFile>();
	ReadAssFileForCore(loaded.get(), filename, encoding, stop);

	std::vector<AssDialogue const *> indexed_rows;
	for (auto& line : loaded->Events) {
		if (stop.stop_requested())
			throw agi::UserCancelException("Subtitle loading cancelled");
		if (indexed_rows.size() == static_cast<std::size_t>(std::numeric_limits<int>::max()))
			throw std::length_error("Subtitle document has too many rows");
		line.Row = static_cast<int>(indexed_rows.size());
		indexed_rows.push_back(&line);
	}

	std::vector<int> initial_selection;
	if (!indexed_rows.empty())
		initial_selection.push_back(0);

	if (stop.stop_requested())
		throw agi::UserCancelException("Subtitle loading cancelled");

	file = std::move(loaded);
	rows.swap(indexed_rows);
	selected_rows.swap(initial_selection);
	active_row = rows.empty() ? -1 : 0;
	anchor_row = active_row;
	++revision;
}

void SubtitleDocument::Adopt(SubtitleDocument&& loaded) {
	std::vector<int> initial_selection;
	if (!loaded.rows.empty())
		initial_selection.push_back(0);

	file.swap(loaded.file);
	rows.swap(loaded.rows);
	selected_rows.swap(loaded.selected_rows);
	std::swap(active_row, loaded.active_row);
	std::swap(anchor_row, loaded.anchor_row);
	selected_rows.swap(initial_selection);
	active_row = rows.empty() ? -1 : 0;
	anchor_row = active_row;
	++revision;
	++loaded.revision;
}
presentation::SubtitleGridWindow SubtitleDocument::QueryRows(int first_row, int row_count) const {
	presentation::VisibleSubtitleRowsRequest request;
	request.first_row = std::clamp(first_row, 0, RowCount());
	request.row_count = std::clamp(row_count, 0, std::min(MaxWindowRows, RowCount() - request.first_row));
	auto const *active = active_row >= 0 ? rows[static_cast<std::size_t>(active_row)] : nullptr;

	// The index is built once per immutable snapshot, so scrolling near EOF does
	// not repeatedly walk the ASS intrusive list from the beginning.
	auto window = presentation::BuildSubtitleGridWindow(rows, request, revision, [&](AssDialogue const& line) {
		presentation::SubtitleGridRowState state;
		state.active = &line == active;
		state.selected = std::ranges::binary_search(selected_rows, line.Row);
		state.collides_with_active = active && !state.active && line.CollidesWith(active);
		return state;
	});
	// The shared projection first copies the requested rows' full strings; this
	// bounds retained display data, not transient memory for a very long line.
	for (auto& row : window.rows) {
		BoundField(row.style);
		BoundField(row.actor);
		BoundField(row.effect);
		BoundField(row.text);
	}
	return window;
}

void SubtitleDocument::ApplySelection(subtitle_grid_selection_policy::SelectionPlan const& plan) {
	if (!plan.handled)
		return;

	bool const changed = (plan.set_active && active_row != plan.active_row) || (plan.set_selection && selected_rows != plan.selected_rows) || anchor_row != plan.anchor_row;
	if (plan.set_selection)
		selected_rows = plan.selected_rows;
	if (plan.set_active)
		active_row = plan.active_row;
	anchor_row = plan.anchor_row;
	if (changed)
		++revision;
}

subtitle_grid_selection_policy::SelectionPlan SubtitleDocument::SelectMouse(
	int target_row,
	subtitle_grid_selection_policy::ModifierState modifiers,
	bool dragging,
	bool double_click) {
	subtitle_grid_selection_policy::MouseSelectionInput input;
	input.row_count = RowCount();
	input.target_row = target_row;
	input.anchor_row = anchor_row;
	input.selected_rows = selected_rows;
	input.click = !dragging && !double_click;
	input.double_click = double_click;
	input.dragging = dragging;
	input.modifiers = modifiers;
	auto plan = subtitle_grid_selection_policy::PlanMouseSelection(std::move(input));
	ApplySelection(plan);
	return plan;
}

subtitle_grid_selection_policy::SelectionPlan SubtitleDocument::SelectKeyboard(
	int target_row,
	subtitle_grid_selection_policy::ModifierState modifiers) {
	subtitle_grid_selection_policy::KeyboardSelectionInput input;
	input.row_count = RowCount();
	input.target_row = target_row;
	input.active_row = active_row;
	input.anchor_row = anchor_row;
	input.selected_rows = selected_rows;
	input.modifiers = modifiers;
	auto plan = subtitle_grid_selection_policy::PlanKeyboardSelection(std::move(input));
	ApplySelection(plan);
	return plan;
}

}
