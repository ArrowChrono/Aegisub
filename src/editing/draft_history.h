#pragma once
#include <cstddef>
#include <deque>
#include <optional>
#include <utility>

namespace aegisub::editing {
template <class T, std::size_t Capacity = 100>
class DraftHistory {
	static_assert(Capacity > 0);
	std::deque<T> undo, redo;

	public:
	void Record(T before) {
		undo.push_back(std::move(before));
		if (undo.size() > Capacity) undo.pop_front();
		redo.clear();
	}
	void RecordIfChanged(T before, T const& current) {
		if (before != current) Record(std::move(before));
	}
	[[nodiscard]] bool CanUndo() const { return !undo.empty(); }
	[[nodiscard]] bool CanRedo() const { return !redo.empty(); }
	[[nodiscard]] bool CanStep(bool forward) const { return forward ? CanRedo() : CanUndo(); }
	std::optional<T> Step(bool forward, T current) {
		std::optional<T> result;
		StepWith(forward, [&](T& saved) {
			result.emplace(std::move(saved));
			return std::move(current);
		});
		return result;
	}
	std::optional<T> Undo(T current) { return Step(false, std::move(current)); }
	std::optional<T> Redo(T current) { return Step(true, std::move(current)); }

	// A delta exchanges just the affected fields, becoming its own inverse.
	bool StepWith(bool forward, auto exchange) {
		auto& from = forward ? redo : undo;
		auto& to = forward ? undo : redo;
		if (from.empty()) return false;
		to.push_back(exchange(from.back()));
		from.pop_back();
		return true;
	}
	[[nodiscard]] auto const& Applied() const { return undo; }
	void EraseIf(auto removed) {
		std::erase_if(undo, removed);
		std::erase_if(redo, removed);
	}
	void Clear() {
		undo.clear();
		redo.clear();
	}
};
}
