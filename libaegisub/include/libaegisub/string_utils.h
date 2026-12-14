// Copyright (c) 2026

#pragma once

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstddef>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace agi { namespace util { namespace strings {

constexpr std::size_t npos = static_cast<std::size_t>(-1);

struct sized_match {
	std::size_t offset = npos;
	std::size_t length = 0;

	explicit operator bool() const { return offset != npos; }
};

using view = std::string_view;

inline view subview(view value, std::size_t pos, std::size_t count = npos) {
	if (pos > value.size()) return view();
	return value.substr(pos, count);
}

inline char ascii_to_lower(char value) {
	return static_cast<char>(std::tolower(static_cast<unsigned char>(value)));
}

inline bool ascii_iequals(char left, char right) {
	return ascii_to_lower(left) == ascii_to_lower(right);
}

inline bool is_space(char value) {
	return std::isspace(static_cast<unsigned char>(value)) != 0;
}

inline bool is_any_of(char value, view chars) {
	return chars.find(value) != npos;
}

std::size_t find(view haystack, char needle, std::size_t pos = 0);
std::size_t find(view haystack, view needle, std::size_t pos = 0);

inline bool contains(view haystack, char needle) {
	return find(haystack, needle) != npos;
}

inline bool contains(view haystack, view needle) {
	return find(haystack, needle) != npos;
}

inline bool starts_with(view haystack, view prefix) {
	return haystack.starts_with(prefix);
}

inline bool ends_with(view haystack, view suffix) {
	return haystack.ends_with(suffix);
}

inline bool iequals(view left, view right) {
	return left.size() == right.size() &&
		std::equal(left.data(), left.data() + left.size(), right.data(), ascii_iequals);
}

inline bool istarts_with(view haystack, view prefix) {
	return haystack.size() >= prefix.size() &&
		std::equal(prefix.data(), prefix.data() + prefix.size(), haystack.data(), ascii_iequals);
}

inline bool iends_with(view haystack, view suffix) {
	return haystack.size() >= suffix.size() &&
		std::equal(suffix.data(), suffix.data() + suffix.size(), haystack.data() + haystack.size() - suffix.size(), ascii_iequals);
}

/// ASCII case-insensitive substring search. Returns the byte offset of the
/// first occurrence of `needle` in `haystack` (ignoring ASCII case), or `npos`.
/// Non-ASCII bytes are compared as-is (only ASCII A-Z/a-z are folded).
inline std::size_t ascii_icase_find(view haystack, view needle) {
	if (needle.empty()) return 0;
	if (haystack.size() < needle.size()) return npos;
	const std::size_t last = haystack.size() - needle.size();
	for (std::size_t i = 0; i <= last; ++i) {
		if (std::equal(needle.data(), needle.data() + needle.size(),
		               haystack.data() + i, ascii_iequals))
			return i;
	}
	return npos;
}

void to_lower_inplace(std::string& value);

inline std::string to_lower_copy(view value) {
	std::string copy(value);
	to_lower_inplace(copy);
	return copy;
}

inline void trim_left_inplace(std::string& value) {
	value.erase(value.begin(), std::find_if_not(value.begin(), value.end(), is_space));
}

inline void trim_right_inplace(std::string& value) {
	value.erase(std::find_if_not(value.rbegin(), value.rend(), is_space).base(), value.end());
}

inline void trim_inplace(std::string& value) {
	trim_right_inplace(value);
	trim_left_inplace(value);
}

inline std::string trim_copy(view value) {
	std::string copy(value);
	trim_inplace(copy);
	return copy;
}

inline std::string trim_left_copy(view value) {
	std::string copy(value);
	trim_left_inplace(copy);
	return copy;
}

inline std::string trim_right_copy(view value) {
	std::string copy(value);
	trim_right_inplace(copy);
	return copy;
}

/// Unicode White_Space plus U+FEFF, which is commonly treated as a BOM or
/// zero-width no-break space at text boundaries.
bool is_unicode_trim_character(char32_t codepoint);

/// Trim Unicode boundary characters from UTF-8 text. Invalid UTF-8 bytes are
/// preserved and stop trimming at that edge.
std::string trim_utf8_left_copy(view value);
std::string trim_utf8_right_copy(view value);
std::string trim_utf8_copy(view value);

inline void replace_all_inplace(std::string& value, view needle, view replacement) {
	if (needle.empty()) return;
	std::size_t pos = 0;
	while ((pos = find(value, needle, pos)) != npos) {
		value.replace(pos, needle.size(), replacement.data(), replacement.size());
		pos += replacement.size();
	}
}

inline std::string replace_all_copy(view value, view needle, view replacement) {
	std::string copy(value);
	replace_all_inplace(copy, needle, replacement);
	return copy;
}

inline void ireplace_all_ascii_inplace(std::string& value, view needle, view replacement) {
	if (needle.empty()) return;
	for (std::size_t pos = 0; pos + needle.size() <= value.size(); ) {
		if (istarts_with(view(value.data() + pos, value.size() - pos), needle)) {
			value.replace(pos, needle.size(), replacement.data(), replacement.size());
			pos += replacement.size();
		}
		else {
			++pos;
		}
	}
}

inline void replace_range_inplace(std::string& value, std::size_t begin, std::size_t end, view replacement) {
	value.replace(begin, end - begin, replacement.data(), replacement.size());
}

template<typename Integer>
inline typename std::enable_if<std::is_integral<Integer>::value, bool>::type parse_integer(view value, Integer& out) {
	auto first = value.data();
	auto last = value.data() + value.size();
	auto result = std::from_chars(first, last, out);
	return result.ec == std::errc() && result.ptr == last;
}

template<typename Floating>
inline typename std::enable_if<std::is_floating_point<Floating>::value, bool>::type parse_decimal(view value, Floating& out) {
	std::string copy(value);
	char* end = nullptr;
	if constexpr (std::is_same<Floating, float>::value)
		out = std::strtof(copy.c_str(), &end);
	else if constexpr (std::is_same<Floating, long double>::value)
		out = std::strtold(copy.c_str(), &end);
	else
		out = std::strtod(copy.c_str(), &end);
	return end == copy.c_str() + copy.size();
}

template<typename Func>
void for_each_split_any(view value, view delimiters, Func&& func) {
	std::size_t pos = 0;
	while (pos < value.size()) {
		while (pos < value.size() && is_any_of(value[pos], delimiters))
			++pos;
		if (pos >= value.size())
			return;

		auto end = pos;
		while (end < value.size() && !is_any_of(value[end], delimiters))
			++end;

		func(subview(value, pos, end - pos));
		pos = end;
	}
}

template<typename Func>
void for_each_split_any(view value, view delimiters, bool skip_empty, Func&& func) {
	if (skip_empty) {
		for_each_split_any(value, delimiters, std::forward<Func>(func));
		return;
	}

	std::size_t pos = 0;
	while (pos <= value.size()) {
		auto end = pos;
		while (end < value.size() && !is_any_of(value[end], delimiters))
			++end;

		func(subview(value, pos, end - pos));
		if (end == value.size())
			return;
		pos = end + 1;
	}
}

inline std::vector<std::string> split_any(view value, view delimiters, bool skip_empty = true) {
	std::vector<std::string> parts;
	for_each_split_any(value, delimiters, skip_empty, [&](view part) {
		parts.emplace_back(part);
	});
	return parts;
}

template<typename Range>
std::string join(Range const& values, view delimiter) {
	std::size_t total_size = 0;
	bool first = true;
	for (auto const& value : values) {
		view part(value);
		total_size += part.size();
		if (!first)
			total_size += delimiter.size();
		first = false;
	}

	std::string result;
	result.reserve(total_size);
	first = true;
	for (auto const& value : values) {
		view part(value);
		if (!first)
			result.append(delimiter.data(), delimiter.size());
		result.append(part.data(), part.size());
		first = false;
	}
	return result;
}

inline bool parse_hex_byte(view value, unsigned char& out) {
	unsigned int tmp = 0;
	auto first = value.data();
	auto last = value.data() + value.size();
	auto result = std::from_chars(first, last, tmp, 16);
	if (result.ec != std::errc() || result.ptr != last || tmp > 0xFF)
		return false;
	out = static_cast<unsigned char>(tmp);
	return true;
}

inline bool is_valid_unicode_scalar(char32_t codepoint) {
	return codepoint <= 0x10FFFF && !(codepoint >= 0xD800 && codepoint <= 0xDFFF);
}

inline bool append_utf8_codepoint(std::string& out, char32_t codepoint) {
	if (!is_valid_unicode_scalar(codepoint))
		return false;

	if (codepoint <= 0x7F) {
		out.push_back(static_cast<char>(codepoint));
		return true;
	}
	if (codepoint <= 0x7FF) {
		out.push_back(static_cast<char>(0xC0 | (codepoint >> 6)));
		out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
		return true;
	}
	if (codepoint <= 0xFFFF) {
		out.push_back(static_cast<char>(0xE0 | (codepoint >> 12)));
		out.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
		return true;
	}

	out.push_back(static_cast<char>(0xF0 | (codepoint >> 18)));
	out.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F)));
	out.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
	out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
	return true;
}

struct unicode_codepoint_escape {
	std::size_t consumed = 0;
	char32_t codepoint = 0;
	bool invalid = false;

	explicit operator bool() const { return consumed != 0; }
};

inline unicode_codepoint_escape parse_unicode_codepoint_escape(view value) {
	auto parse_fixed = [&](std::size_t offset, std::size_t digits) {
		if (value.size() < offset + digits)
			return unicode_codepoint_escape{0, 0, true};

		unsigned int raw_codepoint = 0;
		auto result = std::from_chars(value.data() + offset, value.data() + offset + digits, raw_codepoint, 16);
		char32_t codepoint = static_cast<char32_t>(raw_codepoint);
		if (result.ec != std::errc() || result.ptr != value.data() + offset + digits || !is_valid_unicode_scalar(codepoint))
			return unicode_codepoint_escape{0, 0, true};
		return unicode_codepoint_escape{offset + digits, codepoint, false};
	};

	if (value.size() >= 2 && value[0] == '\\' && value[1] == 'u')
		return parse_fixed(2, 4);
	if (value.size() >= 2 && value[0] == '\\' && value[1] == 'U')
		return parse_fixed(2, 8);
	if (value.size() >= 2 && (value[0] == 'u' || value[0] == 'U') && value[1] == '+') {
		std::size_t digits = 0;
		while (digits < 6 && 2 + digits < value.size() && std::isxdigit(static_cast<unsigned char>(value[2 + digits])) != 0)
			++digits;
		if (digits == 0)
			return {0, 0, true};

		unsigned int raw_codepoint = 0;
		auto result = std::from_chars(value.data() + 2, value.data() + 2 + digits, raw_codepoint, 16);
		char32_t codepoint = static_cast<char32_t>(raw_codepoint);
		if (result.ec != std::errc() || result.ptr != value.data() + 2 + digits || !is_valid_unicode_scalar(codepoint))
			return {0, 0, true};
		return {2 + digits, codepoint, false};
	}

	return {};
}

inline bool expand_unicode_codepoint_escapes(view value, std::string& out) {
	out.clear();
	out.reserve(value.size());

	for (std::size_t pos = 0; pos < value.size(); ) {
		auto match = parse_unicode_codepoint_escape(subview(value, pos));
		if (match) {
			if (match.invalid || !append_utf8_codepoint(out, match.codepoint))
				return false;
			pos += match.consumed;
			continue;
		}

		bool looks_like_escape =
			(value[pos] == '\\' && pos + 1 < value.size() && (value[pos + 1] == 'u' || value[pos + 1] == 'U')) ||
			((value[pos] == 'u' || value[pos] == 'U') && pos + 1 < value.size() && value[pos + 1] == '+');
		if (looks_like_escape)
			return false;

		out.push_back(value[pos]);
		++pos;
	}

	return true;
}

/// Owns its query. Copies have independent search metadata.
class utf8_icase_searcher {
	struct impl;
	std::unique_ptr<impl> state;

public:
	utf8_icase_searcher();
	explicit utf8_icase_searcher(view value);
	utf8_icase_searcher(utf8_icase_searcher const&);
	utf8_icase_searcher& operator=(utf8_icase_searcher const&);
	utf8_icase_searcher(utf8_icase_searcher&&) noexcept;
	utf8_icase_searcher& operator=(utf8_icase_searcher&&) noexcept;
	~utf8_icase_searcher();

	[[nodiscard]] sized_match find(view haystack) const;
};

bool utf8_iequals(view left, view right);

inline sized_match utf8_find_icase(view haystack, utf8_icase_searcher const& needle) {
	return needle.find(haystack);
}

/// Match whole case folds and return the original UTF-8 byte offset and length.
sized_match utf8_find_icase(view haystack, view needle);

inline bool utf8_istarts_with(view haystack, view prefix) {
	auto match = utf8_find_icase(haystack, prefix);
	return match && match.offset == 0;
}

} } } // namespace agi::util::strings
