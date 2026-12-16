#include <libaegisub/unicode.h>
#include <libaegisub/break_iterator.h>

#include <limits>
#include <stdexcept>

namespace agi::unicode {
namespace {
using Text = std::basic_string<UChar>;
int32_t length(size_t size) {
	if (size > static_cast<size_t>(std::numeric_limits<int32_t>::max())) throw std::length_error("Text exceeds ICU length limit");
	return static_cast<int32_t>(size);
}
void check(UErrorCode status) {
	if (U_FAILURE(status)) throw std::runtime_error(u_errorName(status));
}
template <class String, class Write>
String buffer(int32_t capacity, Write write) {
	String result(capacity, 0);
	UErrorCode status = U_ZERO_ERROR;
	auto size = write(result.data(), capacity, &status);
	if (status == U_BUFFER_OVERFLOW_ERROR) {
		result.resize(size);
		status = U_ZERO_ERROR;
		size = write(result.data(), size, &status);
	}
	check(status);
	result.resize(size);
	return result;
}
Text decode(std::string_view input, bool replace = false) {
	if (input.empty()) return {};
	auto size = length(input.size());
	Text result(size, 0);
	int32_t used = 0;
	UErrorCode status = U_ZERO_ERROR;
	u_strFromUTF8WithSub(result.data(), size, &used, input.data(), size, replace ? 0xfffd : U_SENTINEL, nullptr, &status);
	if (status == U_INVALID_CHAR_FOUND && !replace) {
		// Boost.Locale skipped malformed sequences. Keep the same policy as the search span mapper.
		used = 0;
		for (int32_t i = 0; i < size;) {
			UChar32 cp;
			U8_NEXT(reinterpret_cast<const uint8_t *>(input.data()), i, size, cp);
			if (cp >= 0) U16_APPEND_UNSAFE(result.data(), used, cp);
		}
	}
	else
		check(status);
	result.resize(used);
	return result;
}
std::string encode(Text const& input) {
	return buffer<std::string>(length(input.size()), [&](char *dest, int32_t cap, UErrorCode *status) {
		int32_t used = 0;
		u_strToUTF8(dest, cap, &used, input.data(), length(input.size()), status);
		return used;
	});
}
std::string folded(Text const& text) {
	return encode(buffer<Text>(length(text.size()), [&](UChar *out, int32_t cap, UErrorCode *status) {
		return u_strFoldCase(out, cap, text.data(), length(text.size()), U_FOLD_CASE_DEFAULT, status);
	}));
}
}
std::string fold(std::string_view text) { return folded(decode(text)); }
std::string filename_key(std::string_view text) { return folded(decode(text, true)); }
std::string normalize(std::string_view input) {
	auto text = decode(input);
	UErrorCode err = U_ZERO_ERROR;
	auto const *nfc = unorm2_getNFCInstance(&err);
	check(err);
	return encode(buffer<Text>(length(text.size()), [&](UChar *out, int32_t cap, UErrorCode *status) {
		return unorm2_normalize(nfc, text.data(), length(text.size()), out, cap, status);
	}));
}
std::string upper(std::string_view input, const char *locale) {
	auto text = decode(input);
	return encode(buffer<Text>(length(text.size()), [&](UChar *out, int32_t cap, UErrorCode *status) {
		return u_strToUpper(out, cap, text.data(), length(text.size()), locale, status);
	}));
}
std::string lower(std::string_view input, const char *locale) {
	auto text = decode(input);
	return encode(buffer<Text>(length(text.size()), [&](UChar *out, int32_t cap, UErrorCode *status) {
		return u_strToLower(out, cap, text.data(), length(text.size()), locale, status);
	}));
}
bool is_rtl(std::string_view input) {
	auto text = decode(input, true);
	return ubidi_getBaseDirection(text.data(), length(text.size())) == UBIDI_RTL;
}
std::string language_name(std::string const& locale) {
	return encode(buffer<Text>(64, [&](UChar *out, int32_t cap, UErrorCode *status) {
		return uloc_getDisplayName(locale.c_str(), locale.c_str(), out, cap, status);
	}));
}
int compare(std::string_view left, std::string_view right, Strength strength) {
	UErrorCode err = U_ZERO_ERROR;
	// ICU maps C.UTF-8 to en_US_POSIX, whose primary weights distinguish
	// ASCII case. Karaoke matching must ignore case even in that locale.
	auto const *locale = uloc_getDefault();
	if (strength == Strength::Primary && std::string_view(locale) == "en_US_POSIX") locale = "root";
	std::unique_ptr<UCollator, decltype(&ucol_close)> collator(ucol_open(locale, &err), ucol_close);
	check(err);
	ucol_setStrength(collator.get(), strength == Strength::Primary ? UCOL_PRIMARY : UCOL_IDENTICAL);
	auto result = ucol_strcollUTF8(collator.get(), left.data(), length(left.size()), right.data(), length(right.size()), &err);
	check(err);
	return result;
}
BreakIterator::BreakIterator(std::string_view text, UBreakIteratorType type) : cursor(nullptr, ubrk_close) {
	UErrorCode err = U_ZERO_ERROR;
	std::unique_ptr<UText, decltype(&utext_close)> input(utext_openUTF8(nullptr, text.empty() ? "" : text.data(), length(text.size()), &err), utext_close);
	check(err);
	cursor.reset(ubrk_open(type, nullptr, nullptr, 0, &err));
	check(err);
	// ICU shallow-clones the UText and keeps borrowing its backing bytes.
	ubrk_setUText(cursor.get(), input.get(), &err);
	check(err);
}
std::vector<std::string_view> graphemes(std::string_view text) {
	std::vector<std::string_view> result;
	BreakIterator cursor(text, UBRK_CHARACTER);
	int32_t start = 0;
	for (auto end = cursor.next(); end != UBRK_DONE; end = cursor.next()) {
		result.emplace_back(text.substr(start, end - start));
		start = end;
	}
	return result;
}
}
