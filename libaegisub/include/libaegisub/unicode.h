#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace agi::unicode {
std::string normalize(std::string_view text);
struct SourceSpan {
	size_t begin;
	size_t end;
};
// For changed NFC text, each output byte carries its original UTF-8 range.
// An empty map means identity or empty output. Spans can overlap or reorder.
std::string normalize_with_spans(std::string_view text, std::vector<SourceSpan>& spans);
std::string fold(std::string_view text);
std::string upper(std::string_view text, const char *locale = nullptr);
std::string lower(std::string_view text, const char *locale = nullptr);
// Filename keys historically replace malformed UTF-8 instead of skipping it.
std::string filename_key(std::string_view text);
bool is_rtl(std::string_view text);
std::string language_name(std::string const& locale);
enum class Strength : std::uint8_t {
	Primary,
	Identical
};
int compare(std::string_view left, std::string_view right, Strength strength);
struct GraphemePosition {
	size_t offset;
	size_t count;
};
// Return the byte offset and actual count after at most limit graphemes.
GraphemePosition advance_graphemes(std::string_view text, size_t limit = std::string_view::npos);
// Visit each original UTF-8 byte range (offset, length).
void for_each_grapheme(std::string_view text, std::function<void(size_t, size_t)> const& visit);
// Views borrow the original UTF-8 bytes.
std::vector<std::string_view> graphemes(std::string_view text);
}
