#include "subtitle_document.h"
#include "ass_dialogue.h"
#include "subtitle_matcher.h"
#include <algorithm>
#include <iterator>
#include <functional>

namespace aegisub::gacui {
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
}
