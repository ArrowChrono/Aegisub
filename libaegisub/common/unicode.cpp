#include <libaegisub/unicode.h>
#include <libaegisub/break_iterator.h>

#ifdef AEGISUB_USE_STRINGZILLA
#include <stringzilla/stringzilla.h>
#endif

#include <boost/container/small_vector.hpp>

#include <algorithm>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <utility>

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
void append_utf8(std::string& out, UChar32 cp) {
	uint8_t bytes[U8_MAX_LENGTH];
	int32_t n = 0;
	U8_APPEND_UNSAFE(bytes, n, cp);
	out.append(reinterpret_cast<char const *>(bytes), n);
}

std::string folded(std::string_view input, bool replace) {
#ifdef AEGISUB_USE_STRINGZILLA
	std::string result;
	result.reserve(input.size());
	size_t copied = 0;
	for (size_t i = 0; i < input.size();) {
		auto start = i;
		if (static_cast<unsigned char>(input[i]) < 128) {
			result.append(input.substr(copied, start - copied));
			do {
				result.push_back(static_cast<char>(sz_ascii_fold_(input[i++])));
			} while (i < input.size() && static_cast<unsigned char>(input[i]) < 128);
			copied = i;
			continue;
		}
		auto cp = next(input, i);
		// Unified ideographs and Hangul syllables have no case mappings.
		if ((cp >= 0x4e00 && cp <= 0x9fff) || (cp >= 0xac00 && cp <= 0xd7a3)) continue;
		// Default full folding expands one scalar to at most three scalars.
		sz_rune_t runes[3];
		auto n = cp < 0 ? 0 : sz_unicode_fold_codepoint_(cp, runes);
		if (n == 1 && std::cmp_equal(runes[0], cp)) continue;
		result.append(input.substr(copied, start - copied));
		if (cp < 0 && replace) append_utf8(result, 0xfffd);
		for (size_t j = 0; j < n; ++j) append_utf8(result, runes[j]);
		copied = i;
	}
	result.append(input.substr(copied));
	return result;
#else
	auto text = decode(input, replace);
	return encode(buffer<Text>(length(text.size()), [&](UChar *out, int32_t cap, UErrorCode *status) {
		return u_strFoldCase(out, cap, text.data(), length(text.size()), U_FOLD_CASE_DEFAULT, status);
	}));
#endif
}

struct NfcUnit {
	UChar32 cp;
	uint8_t ccc;
	SourceSpan source;
};

#ifdef AEGISUB_USE_STRINGZILLA
// A Yes starter ends any preceding normalization segment. Keep a clean
// prefix verbatim and use the bulk API only for bounded, well-formed runs.
// Larger runs need the unbounded ordering pass used by the source mapper.
bool quick_nfc(std::string_view input, bool mapping, std::string& result) {
	// Even if every byte decomposed to the maximum number of scalars,
	// neither StringZilla's segment nor its 18x output bound can overflow.
	constexpr size_t max_bytes = sz_utf8_norm_seg_cap_k / sz_utf8_norm_decomp_max_k;
	char buffer[max_bytes * sz_utf8_norm_decomp_max_k];
	size_t copied = 0;
	size_t starter = 0;
	bool dirty = false;
	for (size_t i = 0;;) {
		auto start = i;
		// Treat end-of-input as a boundary so the final run is flushed too.
		auto cp = i == input.size() ? 0 : next(input, i);
		if (cp < 0) return false;
		if (cp >= 128 && !sz_utf8_norm_is_safe_boundary_(cp, sz_normal_form_nfc_k)) {
			if (mapping || i - starter > max_bytes) return false;
			dirty = true;
			continue;
		}
		if (dirty) {
			result.append(input.substr(copied, starter - copied));
			result.append(buffer, sz_utf8_norm(input.data() + starter, start - starter, sz_normal_form_nfc_k, buffer));
			copied = start;
			dirty = false;
		}
		if (start == input.size()) break;
		starter = start;
	}
	result.append(input.substr(copied));
	return true;
}
#endif

std::string nfc(std::string_view input, std::vector<SourceSpan> *spans) {
	if (spans) spans->clear();
	std::string result;
#ifdef AEGISUB_USE_STRINGZILLA
	result.reserve(input.size());
	if (quick_nfc(input, spans != nullptr, result)) return result;
	result.clear();
#else
	UErrorCode err = U_ZERO_ERROR;
	auto const *normalizer = unorm2_getNFCInstance(&err);
	check(err);
	auto text = decode(input);
	auto normalized = encode(buffer<Text>(length(text.size()), [&](UChar *out, int32_t cap, UErrorCode *status) {
		return unorm2_normalize(normalizer, text.data(), length(text.size()), out, cap, status);
	}));
	if (!spans || normalized == input) return normalized;
	result.reserve(input.size());
#endif
	// Use the same decomposition and composition data for queries and mapped
	// fields. StringZilla's bulk normalizer flushes runs after 256 scalars.
	// Short decomposed or malformed strings usually fit inline.
	boost::container::small_vector<NfcUnit, 16> units;
	units.reserve(std::min<size_t>(input.size(), 1024));
	for (size_t i = 0; i < input.size();) {
		auto start = i;
		auto cp = next(input, i);
		if (cp < 0) continue;
		SourceSpan const source{.begin = start, .end = i};
#ifdef AEGISUB_USE_STRINGZILLA
		sz_rune_t runes[sz_utf8_norm_decomp_max_k];
		sz_u8_t classes[sz_utf8_norm_decomp_max_k];
		auto n = sz_utf8_norm_decompose_rune_(cp, sz_false_k, runes, classes);
		for (size_t j = 0; j < n; ++j) {
			units.push_back({.cp = static_cast<UChar32>(runes[j]), .ccc = classes[j], .source = source});
		}
#else
		UChar decomp[32];
		auto n = unorm2_getDecomposition(normalizer, cp, decomp, 32, &err);
		check(err);
		if (n < 0) units.push_back({.cp = cp, .ccc = u_getCombiningClass(cp), .source = source});
		for (int32_t j = 0; j < n;) {
			UChar32 part;
			U16_NEXT(decomp, j, n, part);
			units.push_back({.cp = part, .ccc = u_getCombiningClass(part), .source = source});
		}
#endif
	}

	// Canonical order is stable among marks of the same combining class.
	for (auto it = units.begin(); it != units.end();) {
		if (it->ccc == 0) {
			++it;
			continue;
		}
		auto first = it;
		while (it != units.end() && it->ccc != 0) ++it;
		if (!std::ranges::is_sorted(first, it, {}, &NfcUnit::ccc))
			std::ranges::stable_sort(first, it, {}, &NfcUnit::ccc);
	}

	// After ordering, only the last uncomposed class can block a pair.
	NfcUnit *starter = nullptr;
	uint8_t previous = 0;
	size_t written = 0;
	for (auto const& unit : units) {
		if (starter && (previous == 0 || previous < unit.ccc)) {
#ifdef AEGISUB_USE_STRINGZILLA
			auto composed = sz_utf8_norm_compose_pair_(starter->cp, unit.cp);
#else
			auto composed = unorm2_composePair(normalizer, starter->cp, unit.cp);
#endif
			if (composed > 0) {
				starter->cp = composed;
				starter->source.begin = std::min(starter->source.begin, unit.source.begin);
				starter->source.end = std::max(starter->source.end, unit.source.end);
				continue;
			}
		}
		if (unit.ccc == 0) starter = &units[written];
		previous = unit.ccc;
		units[written++] = unit;
	}
	if (spans) spans->reserve(input.size());
	for (size_t i = 0; i < written; ++i) {
		append_utf8(result, units[i].cp);
		if (spans) spans->resize(result.size(), units[i].source);
	}
	if (spans && result == input) spans->clear();
	return result;
}
}
std::string fold(std::string_view text) { return folded(text, false); }
std::string filename_key(std::string_view text) { return folded(text, true); }
std::string normalize(std::string_view input) { return nfc(input, nullptr); }
std::string normalize_with_spans(std::string_view text, std::vector<SourceSpan>& spans) {
	return nfc(text, &spans);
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

namespace {
#ifdef AEGISUB_USE_STRINGZILLA
// StringZilla 5.1.2's scalar lookup linearly searches 348 supplementary
// ranges. Use the same sorted tables until upstream speeds up emoji lookup.
sz_u8_t grapheme_property(UChar32 cp) {
	if (cp < 0x10000) {
		return sz_rune_grapheme_break_property(cp < 0 ? 0xfffd : cp);
	}
	auto const& ends = sz_utf8_grapheme_break_astral_hi_;
	auto rune = static_cast<sz_u32_t>(cp);
	auto i = std::ranges::lower_bound(ends, rune) - std::begin(ends);
	if (i == sz_utf8_grapheme_break_astral_count_k || rune < sz_utf8_grapheme_break_astral_lo_[i]) {
		return 0;
	}
	return sz_utf8_grapheme_break_id_to_desc_[sz_utf8_grapheme_break_astral_id_[i]];
}
#endif

template<class Visit>
GraphemePosition scan_graphemes(std::string_view text, size_t limit, Visit const& visit) {
	GraphemePosition pos{};
	if (text.empty() || limit == 0) {
		return pos;
	}
	auto emit = [&](size_t end) {
		visit(pos.offset, end - pos.offset);
		pos.offset = end;
		++pos.count;
	};
#ifdef AEGISUB_USE_STRINGZILLA
	// Only emit an ASCII prefix up to a known boundary. The last byte may
	// combine with a following mark, and CR may start a CRLF pair.
	while (pos.offset + 1 < text.size() && text[pos.offset] != '\r' &&
	       static_cast<unsigned char>(text[pos.offset]) < 128 && static_cast<unsigned char>(text[pos.offset + 1]) < 128) {
		emit(pos.offset + 1);
		if (pos.count == limit) {
			return pos;
		}
	}

	// Use the scalar state machine directly so indexing can stop at a boundary
	// and ICU's checked UTF-8 decoder can preserve malformed byte spans.
	sz_grapheme_serial_state_t state{};
	size_t offset = pos.offset;
	sz_grapheme_serial_advance_(&state, grapheme_property(next(text, offset)));
	while (offset < text.size()) {
		auto start = offset;
		auto property = grapheme_property(next(text, offset));
		if (sz_grapheme_serial_boundary_(&state, property)) {
			emit(start);
			if (pos.count == limit) {
				return pos;
			}
		}
		sz_grapheme_serial_advance_(&state, property);
	}
	emit(text.size());
#else
	BreakIterator cursor(text, UBRK_CHARACTER);
	while (pos.count < limit) {
		auto end = cursor.next();
		if (end == UBRK_DONE) break;
		emit(end);
	}
#endif
	return pos;
}
}

GraphemePosition advance_graphemes(std::string_view text, size_t limit) {
	return scan_graphemes(text, limit, [](size_t, size_t) {});
}

void for_each_grapheme(std::string_view text, std::function<void(size_t, size_t)> const& visit) {
	scan_graphemes(text, std::string_view::npos, visit);
}

std::vector<std::string_view> graphemes(std::string_view text) {
	std::vector<std::string_view> result;
	scan_graphemes(text, std::string_view::npos, [&](size_t start, size_t size) {
		result.emplace_back(text.substr(start, size));
	});
	return result;
}
}
