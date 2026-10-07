#pragma once

#include <algorithm>
#include <string>
#include <unicode/utf8.h>

namespace aegisub::gacui {
inline int ByteOffsetOf(std::string const& text, int text_offset) {
	std::size_t byte = 0;
	int units = 0;
	while (byte < text.size()) {
		if (units >= text_offset)
			break;
		UChar32 character;
		U8_NEXT(text.data(), byte, text.size(), character);
		units += character > 0xFFFF ? 2 : 1;
	}
	return static_cast<int>(byte);
}
inline int TextOffsetOf(std::string const& text, int byte_offset) {
	auto const limit = std::clamp(static_cast<std::size_t>(std::max(byte_offset, 0)), std::size_t(), text.size());
	std::size_t byte = 0;
	int units = 0;
	while (byte < limit) {
		UChar32 character;
		U8_NEXT(text.data(), byte, text.size(), character);
		units += character > 0xFFFF ? 2 : 1;
	}
	return units;
}
}
