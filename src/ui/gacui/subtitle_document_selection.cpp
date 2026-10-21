#include "subtitle_document.h"
#include "ass_dialogue.h"
#include "subtitle_matcher.h"
#include <libaegisub/vfr.h>
#include <libaegisub/scope_exit.h>
#include <algorithm>
#include <iterator>
#include <functional>
#include <stdexcept>

namespace aegisub::gacui {

std::optional<int> SubtitleDocument::SelectionRowById(int line_id) const {
	auto const found = std::ranges::find(rows, line_id, &AssDialogue::Id);
	return found == rows.end() ? std::nullopt : std::optional{(*found)->Row};
}

void SubtitleDocument::ResetSelectionNavigation() {
	selection_navigation.Clear();
	pinned_selection_anchor.Clear();
	navigation_active_id = ActiveLine() ? ActiveLine()->Id : 0;
}

void SubtitleDocument::SyncSelectionNavigation() {
	auto const current = ActiveLine() ? ActiveLine()->Id : 0;
	if (!restoring_selection_navigation)
		selection_navigation.RecordTransition(navigation_active_id, current);
	navigation_active_id = current;
	pinned_selection_anchor.Refresh([this](int id) { return SelectionRowById(id); });
}

bool SubtitleDocument::CanNavigateSelectionBack() const {
	return selection_navigation.CanGoBack(ActiveLine() ? ActiveLine()->Id : 0, [this](int id) { return SelectionRowById(id).has_value(); });
}

bool SubtitleDocument::CanNavigateSelectionForward() const {
	return selection_navigation.CanGoForward(ActiveLine() ? ActiveLine()->Id : 0, [this](int id) { return SelectionRowById(id).has_value(); });
}

bool SubtitleDocument::NavigateSelectionHistory(bool forward) {
	auto const current = ActiveLine() ? ActiveLine()->Id : 0;
	auto const is_live = [this](int id) { return SelectionRowById(id).has_value(); };
	auto const target = forward ? selection_navigation.GoForward(current, is_live) : selection_navigation.GoBack(current, is_live);
	if (!target)
		return false;
	auto const row = SelectionRowById(*target).value();
	bool const previous = restoring_selection_navigation;
	restoring_selection_navigation = true;
	auto restore = agi::make_scope_exit([this, previous] { restoring_selection_navigation = previous; });
	ApplySelection({.handled = true, .set_active = true, .set_selection = true, .active_row = row, .anchor_row = row, .selected_rows = {row}});
	return true;
}

bool SubtitleDocument::NavigateSelectionBack() {
	return NavigateSelectionHistory(false);
}

bool SubtitleDocument::NavigateSelectionForward() {
	return NavigateSelectionHistory(true);
}

std::optional<selection_anchor::Snapshot> SubtitleDocument::GetSelectionAnchor() const {
	return pinned_selection_anchor.Peek([this](int id) { return SelectionRowById(id); });
}

SubtitleDocument::AnchorResult SubtitleDocument::ToggleSelectionAnchor() {
	if (!pinned_selection_anchor.IsSet()) {
		if (!ActiveLine())
			return {};
		pinned_selection_anchor.Set(ActiveLine()->Id, active_row);
		return {.action = AnchorAction::Pinned, .row = active_row};
	}
	auto const anchor = pinned_selection_anchor.Refresh([this](int id) { return SelectionRowById(id); }).value();
	pinned_selection_anchor.Clear();
	if (!anchor.available)
		return {.action = AnchorAction::Missing, .row = anchor.row};
	if (anchor.row == active_row)
		return {.action = AnchorAction::Cleared, .row = anchor.row};
	ApplySelection({.handled = true, .set_active = true, .set_selection = true, .active_row = anchor.row, .anchor_row = anchor.row, .selected_rows = {anchor.row}});
	return {.action = AnchorAction::Returned, .row = anchor.row};
}

bool SubtitleDocument::MoveActiveLine(bool forward) {
	if (!ActiveLine())
		return false;
	auto const current_display = SourceToDisplayRow(active_row);
	if (current_display < 0)
		throw std::logic_error("The active subtitle is not visible");
	auto const target = DisplayToSourceRow(current_display + (forward ? 1 : -1));
	if (target < 0)
		return false;
	ApplySelection({.handled = true, .set_active = true, .set_selection = true, .active_row = target, .anchor_row = target, .selected_rows = {target}});
	return true;
}

std::size_t SubtitleDocument::SelectLines(SearchReplaceSettings const& settings, bool invert, bool dialogue, bool comments, SelectLinesAction action) {
	auto predicate = MakeSubtitleMatcher(settings);
	std::vector<int> matches;
	for (int row = 0; row < RowCount(); ++row) {
		auto const *line = rows[row];
		if ((line->Comment && !comments) || (!line->Comment && !dialogue))
			continue;
		if (invert != static_cast<bool>(predicate(line, 0)))
			matches.push_back(row);
	}
	subtitle_grid_selection_policy::SelectionPlan plan;
	plan.handled = plan.set_selection = plan.set_active = true;
	plan.active_row = active_row;
	plan.anchor_row = anchor_row;
	auto& result = plan.selected_rows;
	switch (action) {
		case SelectLinesAction::Set: result = std::move(matches); break;
		case SelectLinesAction::Add:
			std::ranges::set_union(selected_rows, matches, std::back_inserter(result));
			break;
		case SelectLinesAction::Subtract:
			std::ranges::set_difference(selected_rows, matches, std::back_inserter(result));
			break;
		case SelectLinesAction::Intersect:
			std::ranges::set_intersection(selected_rows, matches, std::back_inserter(result));
			break;
	}
	if (!result.empty() && !std::ranges::binary_search(result, active_row)) {
		plan.active_row = *std::ranges::min_element(result, [this](int a, int b) { return std::less<AssDialogue const *>{}(rows[a], rows[b]); });
		plan.anchor_row = plan.active_row;
	}
	auto count = action == SelectLinesAction::Set ? result.size() : action == SelectLinesAction::Add ? result.size() - selected_rows.size()
																									 : selected_rows.size() - result.size();
	ApplySelection(plan);
	return count;
}

void SubtitleDocument::SelectVisibleLines(int frame, agi::vfr::Framerate const& fps) {
	subtitle_grid_selection_policy::SelectionPlan plan;
	plan.handled = plan.set_selection = true;
	plan.active_row = active_row;
	plan.anchor_row = anchor_row;
	for (int row = 0; row < RowCount(); ++row) {
		auto const *line = rows[row];
		if (fps.FrameAtTime(line->Start, agi::vfr::START) <= frame && fps.FrameAtTime(line->End, agi::vfr::END) >= frame)
			plan.selected_rows.push_back(row);
	}
	if (!plan.selected_rows.empty()) {
		plan.set_active = true;
		plan.active_row = plan.anchor_row = plan.selected_rows.front();
	}
	ApplySelection(plan);
}
}
