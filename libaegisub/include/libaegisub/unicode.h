#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace agi::unicode {
std::string normalize(std::string_view text);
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
// Views borrow the original UTF-8 bytes.
std::vector<std::string_view> graphemes(std::string_view text);
}
