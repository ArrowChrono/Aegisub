#include "subtitle_document.h"
#include "translation_service.h"
#include "text_offsets.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include <libaegisub/exception.h>
#include <algorithm>

namespace aegisub::gacui {
namespace {
auto Field(SearchReplaceSettings::Field field) -> decltype(&AssDialogueBase::Text) {
	switch (field) {
		case SearchReplaceSettings::Field::TEXT: return &AssDialogueBase::Text;
		case SearchReplaceSettings::Field::STYLE: return &AssDialogueBase::Style;
		case SearchReplaceSettings::Field::ACTOR: return &AssDialogueBase::Actor;
		case SearchReplaceSettings::Field::EFFECT: return &AssDialogueBase::Effect;
	}
	throw agi::InternalError("Bad field for search");
}
bool SameQuery(SearchReplaceSettings const& a, SearchReplaceSettings const& b) {
	return a.find == b.find && a.replace_with == b.replace_with && a.field == b.field && a.limit_to == b.limit_to && a.match_case == b.match_case && a.use_regex == b.use_regex && a.use_unicode_escapes == b.use_unicode_escapes && a.ignore_comments == b.ignore_comments && a.skip_tags == b.skip_tags && a.exact_match == b.exact_match && a.match_styles == b.match_styles;
}
}
std::string SubtitleDocument::SelectedText() const {
	auto const& text = ActiveText();
	auto first = ByteOffsetOf(text, std::min(text_selection.selection_start, text_selection.selection_end));
	auto last = ByteOffsetOf(text, std::max(text_selection.selection_start, text_selection.selection_end));
	return text.substr(first, last - first);
}
SearchResult SubtitleDocument::SearchReplace(SearchReplaceSettings const& settings, SearchOperation operation, SearchCursor& cursor) {
	SearchResult result;
	if (!file || settings.find.empty() || rows.empty())
		return result;
	auto const field = Field(settings.field);
	auto const eligible = [&](int row, bool selection_only) {
		return (!selection_only || std::ranges::binary_search(selected_rows, row)) && subtitle_match_report::LineIsEligible(*rows[row], settings);
	};
	if (operation == SearchOperation::FindAll || operation == SearchOperation::ReplaceAll) {
		auto enumerate = MakeSubtitleMatchEnumerator(settings);
		std::vector<std::pair<AssDialogue *, std::unique_ptr<AssDialogue>>> pending;
		std::vector<subtitle_match_report::ReplacementHit> replacements;
		for (int row = 0; row < RowCount(); ++row) {
			if (!eligible(row, settings.limit_to == SearchReplaceSettings::Limit::SELECTED))
				continue;
			if (operation == SearchOperation::FindAll)
				subtitle_match_report::FindInLine(*rows[row], settings, enumerate, result.matches);
			else {
				auto prepared = std::make_unique<AssDialogue>(static_cast<AssDialogueBase const&>(*rows[row]));
				result.replacements += subtitle_match_report::ReplaceInLine(*prepared, settings, enumerate, replacements);
				if ((prepared.get()->*field).get() != (rows[row]->*field).get())
					pending.emplace_back(const_cast<AssDialogue *>(rows[row]), std::move(prepared));
			}
		}
		result.replaced = subtitle_match_report::AggregateReplacementLines(replacements);
		result.found = !result.matches.empty() || result.replacements != 0;
		if (!pending.empty()) {
			RetireFontPreview();
			EnsureHistory();
			UpdateHistoryBookmark();
			std::vector<AssDialogue const *> changed;
			changed.reserve(pending.size());
			for (auto& [line, prepared] : pending) {
				line->*field = prepared.get()->*field;
				changed.push_back(line);
			}
			RecordChange(changed, AssFile::COMMIT_DIAG_TEXT, _("replace"));
		}
		cursor = {};
		return result;
	}
	if (active_row < 0 || active_row >= RowCount())
		return result;
	auto matcher = MakeSubtitleMatcher(settings);
	bool const text_field = settings.field == SearchReplaceSettings::Field::TEXT;
	bool const selection_only = selected_rows.size() > 1 && settings.limit_to == SearchReplaceSettings::Limit::SELECTED;
	int const initial_row = active_row;
	int row = initial_row;
	std::size_t position = text_field ? ByteOffsetOf(ActiveText(), text_selection.selection_end) : 0;
	bool const repeated_empty = operation == SearchOperation::FindNext && settings.use_regex && cursor.empty && cursor.settings && SameQuery(*cursor.settings, settings) && cursor.revision == revision && cursor.line_id == rows[row]->Id && position == cursor.empty_position && text_selection.selection_start == text_selection.selection_end;
	bool continuing_empty = repeated_empty;
	if (continuing_empty)
		matcher = MakeSubtitleMatcher(settings, cursor.search_position);
	MatchState replacement;
	auto select_match = [&](int target, MatchState const& match) {
		subtitle_grid_selection_policy::SelectionPlan plan;
		plan.handled = plan.set_active = true;
		plan.set_selection = !selection_only;
		plan.active_row = target;
		plan.anchor_row = target;
		if (!selection_only)
			plan.selected_rows = {target};
		ApplySelection(plan);
		if (text_field) {
			auto const& text = ActiveText();
			SetTextSelection({.insertion_point = TextOffsetOf(text, static_cast<int>(match.end)), .selection_start = TextOffsetOf(text, static_cast<int>(match.start)), .selection_end = TextOffsetOf(text, static_cast<int>(match.end))});
		}
		cursor.settings = settings;
		cursor.revision = revision;
		cursor.line_id = rows[target]->Id;
		cursor.empty_position = match.end;
		cursor.search_position = match.search_end;
		cursor.empty = operation == SearchOperation::FindNext && settings.use_regex && text_field && match.start == match.end;
		result.found = true;
	};
	if (operation == SearchOperation::ReplaceNext && eligible(row, settings.limit_to == SearchReplaceSettings::Limit::SELECTED)) {
		position = text_field ? ByteOffsetOf(ActiveText(), text_selection.selection_start) : 0;
		if (auto match = matcher(rows[row], position)) {
			auto end = text_field ? ByteOffsetOf(ActiveText(), text_selection.selection_end) : match.end;
			if (!text_field || (position == match.start && static_cast<std::size_t>(end) == match.end)) {
				auto expanded = ExpandSubtitleMatchReplacement(match, settings, SubtitleMatchReplacementScope::MATCH_ONLY);
				auto next = (rows[row]->*field).get();
				next.replace(match.start, match.end - match.start, expanded);
				replacement = match;
				replacement.end = match.start + expanded.size();
				position = replacement.end;
				result.replacements = 1;
				if (next != (rows[row]->*field).get()) {
					auto prepared = boost::flyweight<std::string>(std::move(next));
					RetireFontPreview();
					EnsureHistory();
					UpdateHistoryBookmark();
					const_cast<AssDialogue *>(rows[row])->*field = prepared;
					if (text_field) {
						auto const& text = ActiveText();
						text_selection = {.insertion_point = TextOffsetOf(text, static_cast<int>(replacement.end)), .selection_start = TextOffsetOf(text, static_cast<int>(replacement.start)), .selection_end = TextOffsetOf(text, static_cast<int>(replacement.end))};
					}
					RecordChange({rows[row]}, AssFile::COMMIT_DIAG_TEXT, _("replace"));
				}
			}
			else {
				select_match(row, match);
				return result;
			}
		}
	}
	else if (!text_field)
		row = (row + 1) % RowCount();
	int const start_row = row;
	do {
		if (continuing_empty && row != initial_row) {
			matcher = MakeSubtitleMatcher(settings);
			continuing_empty = false;
		}
		if (eligible(row, selection_only) && position <= (rows[row]->*field).get().size()) {
			if (auto match = matcher(rows[row], position)) {
				select_match(row, match);
				return result;
			}
		}
		position = 0;
		row = (row + 1) % RowCount();
	} while (row != initial_row && row != start_row);
	if (replacement && text_field) {
		auto const& text = ActiveText();
		text_selection = {.insertion_point = TextOffsetOf(text, static_cast<int>(replacement.end)), .selection_start = TextOffsetOf(text, static_cast<int>(replacement.start)), .selection_end = TextOffsetOf(text, static_cast<int>(replacement.end))};
	}
	if (replacement)
		SetTextSelection(text_selection);
	if (!repeated_empty)
		cursor = {};
	return result;
}
}
