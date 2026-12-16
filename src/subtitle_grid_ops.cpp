#include "subtitle_grid_ops.h"

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <unordered_set>

namespace {

template<class T, class U>
bool move_one(T begin, T end, U const& to_move, bool swap) {
	size_t move_count = 0;
	auto prev = end;
	for (auto it = begin; it != end; ++it) {
		auto cur = &*it;
		if (!to_move.count(cur))
			prev = it;
		else if (prev != end) {
			it->swap_nodes(*prev);
			if (swap)
				std::swap(prev, it);
			else
				prev = it;
			if (++move_count == to_move.size())
				break;
		}
	}

	return move_count > 0;
}

}

namespace aegisub::subtitle_grid_ops {

std::optional<SelectionRange> SelectionBounds(Selection const& selection) {
	if (selection.empty())
		return {};
	auto [first, last] = std::ranges::minmax_element(selection, {}, &AssDialogue::Row);
	return SelectionRange{.first = *first, .last = *last};
}

JumpResult FindJumpTarget(EntryList<AssDialogue>& events, Selection const& selection,
						  JumpDirection direction, JumpField field) {
	auto range = SelectionBounds(selection);
	if (!range)
		return {.status = JumpStatus::NotFound};

	auto find = [&](auto matches) {
		auto scan = [&](auto it, auto const& end) -> JumpResult {
			for (; it != end; ++it) {
				if (matches(*it))
					return {.status = JumpStatus::Found, .target = &*it};
			}
			return {.status = JumpStatus::NotFound};
		};
		if (direction == JumpDirection::Next)
			return scan(std::next(events.iterator_to(*range->last)), events.end());
		using Reverse = EntryList<AssDialogue>::reverse_iterator;
		return scan(Reverse(events.iterator_to(*range->first)), events.rend());
	};
	auto different = [&](auto key) {
		std::unordered_set<decltype(key(*range->first))> excluded;
		excluded.reserve(selection.size());
		for (auto const *line : selection)
			excluded.insert(key(*line));
		return find([&](AssDialogue const& line) { return !excluded.contains(key(line)); });
	};

	switch (field) {
		case JumpField::Text:
			return different([](AssDialogue const& line) { return line.GetStrippedText(); });
		case JumpField::Style:
			return different([](AssDialogue const& line) { return std::string_view(line.Style.get()); });
		case JumpField::Actor:
			return different([](AssDialogue const& line) { return std::string_view(line.Actor.get()); });
		case JumpField::Effect:
			return different([](AssDialogue const& line) { return std::string_view(line.Effect.get()); });
		case JumpField::Layer:
			return different([](AssDialogue const& line) { return line.Layer; });
		case JumpField::SameStart: {
			int const start = range->first->Start.GetMillisecond();
			auto same = [start](AssDialogue const& line) { return line.Start.GetMillisecond() == start; };
			for (auto const *line : selection) {
				if (!same(*line))
					return {.status = JumpStatus::MixedStarts};
			}
			return find(same);
		}
		case JumpField::Comment:
			return find([](AssDialogue const& line) { return line.Comment; });
	}
	throw std::logic_error("Unknown jump field");
}

std::unique_ptr<AssDialogue> CreateLineAfter(AssDialogue const& current, int default_duration) {
	auto line = std::make_unique<AssDialogue>();
	line->Start = current.End;
	line->End = current.End + default_duration;
	line->Style = current.Style;
	return line;
}

bool MoveSelectionUp(EntryList<AssDialogue>& events, Selection const& selection) {
	return move_one(events.begin(), events.end(), selection, false);
}

bool MoveSelectionDown(EntryList<AssDialogue>& events, Selection const& selection) {
	return move_one(events.rbegin(), events.rend(), selection, true);
}

bool SwapSelection(Selection const& selection) {
	if (selection.size() != 2)
		return false;

	(*selection.begin())->swap_nodes(**selection.rbegin());
	return true;
}

}
