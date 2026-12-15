#include "libaegisub/string_utils.h"

#ifdef AEGISUB_USE_STRINGZILLA
#include <stringzilla/stringzilla.h>
#else
#include "libaegisub/util.h"
#endif

#include <unicode/uchar.h>
#include <unicode/utf8.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <utility>

namespace {

struct decoded_codepoint {
	char32_t value;
	size_t length;
};

std::optional<decoded_codepoint> decode_first(std::string_view text) {
	int32_t offset = 0;
	int32_t const length = static_cast<int32_t>(std::min<size_t>(text.size(), U8_MAX_LENGTH));
	UChar32 codepoint;
	U8_NEXT(reinterpret_cast<uint8_t const *>(text.data()), offset, length, codepoint);
	if (codepoint < 0)
		return std::nullopt;
	return decoded_codepoint{static_cast<char32_t>(codepoint), static_cast<size_t>(offset)};
}

std::optional<decoded_codepoint> decode_last(std::string_view text) {
	size_t const window_start = text.size() > U8_MAX_LENGTH ? text.size() - U8_MAX_LENGTH : 0;
	auto const window = text.substr(window_start);
	int32_t offset = static_cast<int32_t>(window.size());
	UChar32 codepoint;
	U8_PREV(reinterpret_cast<uint8_t const *>(window.data()), 0, offset, codepoint);
	if (codepoint < 0)
		return std::nullopt;
	return decoded_codepoint{static_cast<char32_t>(codepoint), window.size() - static_cast<size_t>(offset)};
}

std::pair<size_t, size_t> trim_utf8_bounds(std::string_view text, bool trim_left, bool trim_right) {
	size_t begin = 0;
	size_t end = text.size();

	if (trim_left) {
		while (begin < end) {
			auto codepoint = decode_first(text.substr(begin, end - begin));
			if (!codepoint || !agi::util::strings::is_unicode_trim_character(codepoint->value))
				break;
			begin += codepoint->length;
		}
	}

	if (trim_right) {
		while (begin < end) {
			auto codepoint = decode_last(text.substr(begin, end - begin));
			if (!codepoint || !agi::util::strings::is_unicode_trim_character(codepoint->value))
				break;
			end -= codepoint->length;
		}
	}

	return {begin, end};
}

std::string trim_utf8(std::string_view text, bool trim_left, bool trim_right) {
	auto const [begin, end] = trim_utf8_bounds(text, trim_left, trim_right);
	return std::string(text.substr(begin, end - begin));
}

}

namespace agi::util::strings {

std::size_t find(view haystack, char needle, std::size_t pos) {
	if (pos >= haystack.size()) return npos;
#ifdef AEGISUB_USE_STRINGZILLA
	auto result = sz_find_byte(haystack.data() + pos, haystack.size() - pos, &needle);
	return result ? static_cast<std::size_t>(result - haystack.data()) : npos;
#else
	return haystack.find(needle, pos);
#endif
}

std::size_t find(view haystack, view needle, std::size_t pos) {
	if (needle.empty()) return pos <= haystack.size() ? pos : npos;
	if (pos >= haystack.size()) return npos;
#ifdef AEGISUB_USE_STRINGZILLA
	auto result = sz_find(haystack.data() + pos, haystack.size() - pos, needle.data(), needle.size());
	return result ? static_cast<std::size_t>(result - haystack.data()) : npos;
#else
	return haystack.find(needle, pos);
#endif
}

void to_lower_inplace(std::string& value) {
#ifdef AEGISUB_USE_STRINGZILLA
	// StringZilla's Latin-1 lowercase table would also change UTF-8 lead bytes.
	static constexpr auto lower = [] {
		std::array<char, 256> table{};
		for (size_t i = 0; i < table.size(); ++i) {
			table[i] = static_cast<char>(i >= 'A' && i <= 'Z' ? i + ('a' - 'A') : i);
		}
		return table;
	}();
	if (!value.empty())
		sz_lookup(value.data(), value.size(), value.data(), lower.data());
#else
	std::ranges::transform(value, value.begin(), ascii_to_lower);
#endif
}

namespace {
struct search_metadata {
#ifdef AEGISUB_USE_STRINGZILLA
	sz_utf8_case_insensitive_needle_metadata_t data{};
#endif
};

sized_match find_folded(view haystack, view needle, search_metadata& metadata) {
	if (needle.empty()) return {.offset = 0, .length = 0};
	if (haystack.empty()) return {};
#ifdef AEGISUB_USE_STRINGZILLA
	auto remaining = haystack;
	while (!remaining.empty()) {
		sz_size_t length = 0;
		auto ptr = sz_utf8_case_insensitive_find(remaining.data(), remaining.size(), needle.data(), needle.size(),
		                                         &metadata.data, &length);
		if (!ptr || !length) break;
		// StringZilla can return a slice of a multi-character fold (e.g. s in U+1E9E).
		// Only a non-ASCII boundary can split a fold. Retry one code point
		// after the start so overlapping candidates such as ss in s + U+1E9E survive.
		if ((static_cast<unsigned char>(*ptr) < 0x80 && static_cast<unsigned char>(ptr[length - 1]) < 0x80)
		    || utf8_iequals({ptr, length}, needle))
			return {.offset = static_cast<std::size_t>(ptr - haystack.data()), .length = length};
		remaining.remove_prefix(static_cast<std::size_t>(ptr - remaining.data()) + 1);
		while (!remaining.empty() && (static_cast<unsigned char>(remaining.front()) & 0xC0) == 0x80)
			remaining.remove_prefix(1);
	}
	return {};
#else
	(void)metadata;
	auto const ascii = [](view text) {
		return std::ranges::all_of(text, [](unsigned char c) { return c < 0x80; });
	};
	if (ascii(haystack) && ascii(needle)) {
		auto pos = ascii_icase_find(haystack, needle);
		return pos == npos ? sized_match{} : sized_match{.offset = pos, .length = needle.size()};
	}
	auto const [start, end] = agi::util::ifind(std::string(haystack), std::string(needle));
	return start == npos ? sized_match{} : sized_match{.offset = start, .length = end - start};
#endif
}
}

struct utf8_icase_searcher::impl {
	std::string needle;
	search_metadata metadata;
#ifdef AEGISUB_USE_STRINGZILLA
	bool invariant;
#endif

	explicit impl(view value) : needle(value) {
#ifdef AEGISUB_USE_STRINGZILLA
		invariant = sz_utf8_case_invariant(needle.data(), needle.size()) == sz_true_k;
#endif
	}
};

utf8_icase_searcher::utf8_icase_searcher() = default;
utf8_icase_searcher::utf8_icase_searcher(view value)
: state(value.empty() ? nullptr : std::make_unique<impl>(value)) { }
utf8_icase_searcher::utf8_icase_searcher(utf8_icase_searcher const& other)
: state(other.state ? std::make_unique<impl>(*other.state) : nullptr) { }
utf8_icase_searcher& utf8_icase_searcher::operator=(utf8_icase_searcher const& other) {
	return *this = utf8_icase_searcher(other);
}
utf8_icase_searcher::utf8_icase_searcher(utf8_icase_searcher&&) noexcept = default;
utf8_icase_searcher& utf8_icase_searcher::operator=(utf8_icase_searcher&&) noexcept = default;
utf8_icase_searcher::~utf8_icase_searcher() = default;

sized_match utf8_icase_searcher::find(view haystack) const {
	if (!state) return {.offset = 0, .length = 0};
#ifdef AEGISUB_USE_STRINGZILLA
	if (state->invariant) {
		auto const pos = strings::find(haystack, state->needle);
		return pos == npos ? sized_match{} : sized_match{.offset = pos, .length = state->needle.size()};
	}
#endif
	return find_folded(haystack, state->needle, state->metadata);
}

sized_match utf8_find_icase(view haystack, view needle) {
	search_metadata metadata;
	return find_folded(haystack, needle, metadata);
}

bool utf8_iequals(view left, view right) {
#ifdef AEGISUB_USE_STRINGZILLA
	return sz_utf8_case_insensitive_order(left.data(), left.size(), right.data(), right.size()) == sz_equal_k;
#else
	auto const match = utf8_find_icase(left, right);
	return match.offset == 0 && match.length == left.size();
#endif
}

bool is_unicode_trim_character(char32_t codepoint) {
	return codepoint == 0xFEFF
		|| (is_valid_unicode_scalar(codepoint) && u_isUWhiteSpace(static_cast<UChar32>(codepoint)));
}

std::string trim_utf8_left_copy(view value) {
	return trim_utf8(value, true, false);
}

std::string trim_utf8_right_copy(view value) {
	return trim_utf8(value, false, true);
}

std::string trim_utf8_copy(view value) {
	return trim_utf8(value, true, true);
}

}
