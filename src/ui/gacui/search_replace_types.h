#pragma once
#include "subtitle_match_report.h"
#include "presentation/presentation_contract.h"
#include <optional>

namespace aegisub::gacui {
enum class SearchOperation { FindNext,
							 FindAll,
							 ReplaceNext,
							 ReplaceAll };
struct SearchCursor {
	std::optional<SearchReplaceSettings> settings;
	presentation::Revision revision = 0;
	int line_id = 0;
	std::size_t empty_position = 0;
	std::size_t search_position = 0;
	bool empty = false;
};
struct SearchResult {
	bool found = false;
	std::size_t replacements = 0;
	std::vector<subtitle_match_report::MatchHit> matches;
	std::vector<subtitle_match_report::ReplacementLine> replaced;
};
}
