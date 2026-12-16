#pragma once

#include <libaegisub/icu.h>
#include <memory>
#include <string_view>

namespace agi::unicode {
// Each cursor borrows its own UTF-8 input, including during nested calls.
class BreakIterator {
	std::unique_ptr<UBreakIterator, decltype(&ubrk_close)> cursor;

	public:
	BreakIterator(std::string_view text, UBreakIteratorType type);
	int32_t next() { return ubrk_next(cursor.get()); }
	[[nodiscard]] bool is_letter_word() const {
		auto rule = ubrk_getRuleStatus(cursor.get());
		return rule >= UBRK_WORD_LETTER && rule < UBRK_WORD_IDEO_LIMIT;
	}
};
}
