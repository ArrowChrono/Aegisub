#include <libaegisub/string_utils.h>
#include <libaegisub/unicode.h>

#include <main.h>

#include <array>

namespace {
using agi::util::strings::sized_match;
using agi::util::strings::expand_unicode_codepoint_escapes;
using agi::util::strings::find;
using agi::util::strings::is_unicode_trim_character;
using agi::util::strings::npos;
using agi::util::strings::trim_utf8_copy;
using agi::util::strings::trim_utf8_left_copy;
using agi::util::strings::trim_utf8_right_copy;
using agi::util::strings::utf8_find_icase;
using agi::util::strings::utf8_icase_searcher;

void expect_same_match(sized_match const& actual, sized_match const& expected) {
	EXPECT_EQ(expected.offset, actual.offset);
	EXPECT_EQ(expected.length, actual.length);
}
}

TEST(lagi_string_utils, unicode_transforms_preserve_byte_policies) {
	using namespace agi::unicode;
	EXPECT_EQ("é", normalize("e\xff\xcc\x81"));
	EXPECT_EQ("aß", normalize("a\xe2\x82ß"));
	EXPECT_EQ("ass", fold("A\xe2\x82ß"));
	EXPECT_EQ("a\xef\xbf\xbdss", filename_key("A\xe2\x82ß"));
	EXPECT_EQ(std::string("a\0ss", 4), fold(std::string_view("A\0ß", 4)));
	EXPECT_EQ(std::string("é\0X", 4), normalize(std::string_view("e\xcc\x81\0X", 5)));
	EXPECT_EQ("ssi\u0307ffiσσι\u0308\u0301", fold("ẞİﬃΣςΐ"));
	EXPECT_EQ("Ａﬃ", normalize("Ａﬃ"));
}

TEST(lagi_string_utils, nfc_spans_track_composition_decomposition_and_reuse) {
	std::vector<agi::unicode::SourceSpan> spans;
	auto normalized = agi::unicode::normalize_with_spans("각\u0344", spans);
	ASSERT_EQ("각\u0308\u0301", normalized);
	ASSERT_EQ(normalized.size(), spans.size());
	for (size_t i = 0; i < spans.size(); ++i) {
		EXPECT_EQ(i < 3 ? 0u : 9u, spans[i].begin);
		EXPECT_EQ(i < 3 ? 9u : 11u, spans[i].end);
	}
	EXPECT_EQ(normalized, agi::unicode::normalize_with_spans(normalized, spans));
	EXPECT_TRUE(spans.empty());
}

TEST(lagi_string_utils, nfc_reorders_an_unbounded_combining_sequence) {
	std::string marks;
	for (int i = 0; i < 300; ++i) marks += "\u0301";
	EXPECT_EQ("q\u0327" + marks, agi::unicode::normalize("q" + marks + "\u0327"));
}

TEST(lagi_string_utils, lowercase_preserves_utf8_while_folding_ascii) {
	EXPECT_EQ("e\xCC\x81-\xC3\xA9-z", agi::util::strings::to_lower_copy("E\xCC\x81-\xC3\xA9-Z"));
}

TEST(lagi_string_utils, utf8_icase_matches_whole_folds_in_original_bytes) {
	struct sample {
		char const* haystack;
		char const* needle;
		sized_match expected;
		bool equal;
	};

	std::array const samples = {
		sample{.haystack = "", .needle = "", .expected = {.offset = 0, .length = 0}, .equal = true},
		sample{.haystack = "abc", .needle = "", .expected = {.offset = 0, .length = 0}, .equal = false},
		sample{.haystack = "", .needle = "a", .expected = {}, .equal = false},
		sample{.haystack = "Alpha Beta Needle Omega", .needle = "needle", .expected = {.offset = 11, .length = 6}, .equal = false},
		sample{.haystack = "Alpha Beta Gamma Omega", .needle = "needle", .expected = {}, .equal = false},
		sample{.haystack = "\xC3\x84", .needle = "\xC3\xA4", .expected = {.offset = 0, .length = 2}, .equal = true},
		sample{.haystack = "Stra\xC3\x9F""e", .needle = "STRASSE", .expected = {.offset = 0, .length = 7}, .equal = true},
		sample{.haystack = "\xE1\xBA\x9E", .needle = "ss", .expected = {.offset = 0, .length = 3}, .equal = true},
		sample{.haystack = "ss", .needle = "\xE1\xBA\x9E", .expected = {.offset = 0, .length = 2}, .equal = true},
		sample{.haystack = "\xE1\xBA\x9E", .needle = "s", .expected = {}, .equal = false},
		sample{.haystack = " \xE1\xBA\x9E s ", .needle = "s", .expected = {.offset = 5, .length = 1}, .equal = false},
		sample{.haystack = "s\xE1\xBA\x9E", .needle = "ss", .expected = {.offset = 1, .length = 3}, .equal = false},
		sample{.haystack = "\xEF\xAC\x86", .needle = "st", .expected = {.offset = 0, .length = 3}, .equal = true},
		sample{.haystack = "s\xEF\xAC\x86", .needle = "ss", .expected = {}, .equal = false},
		sample{.haystack = " \xD6\x87 a ", .needle = "A", .expected = {.offset = 4, .length = 1}, .equal = false},
		sample{.haystack = " \xEF\xAC\x80 a ", .needle = "A", .expected = {.offset = 5, .length = 1}, .equal = false},
		sample{.haystack = "\xE4\xBD\xA0\xE5\xA5\xBD\xE4\xB8\x96\xE7\x95\x8C", .needle = "\xE4\xB8\x96\xE7\x95\x8C", .expected = {.offset = 6, .length = 6}, .equal = false},
	};

	for (auto const& sample : samples) {
		SCOPED_TRACE(sample.haystack);
		SCOPED_TRACE(sample.needle);
		expect_same_match(utf8_find_icase(sample.haystack, sample.needle), sample.expected);
		utf8_icase_searcher searcher(sample.needle);
		expect_same_match(searcher.find(sample.haystack), sample.expected);
		auto copy = searcher;
		searcher = utf8_icase_searcher("other");
		expect_same_match(copy.find(sample.haystack), sample.expected);
		EXPECT_EQ(sample.equal, agi::util::strings::utf8_iequals(sample.haystack, sample.needle));
	}
}

TEST(lagi_string_utils, utf8_icase_searcher_can_be_reused) {
	utf8_icase_searcher searcher("STRASSE");

	expect_same_match(utf8_find_icase("Stra\xC3\x9F""e", searcher), sized_match{0, 7});
	expect_same_match(utf8_find_icase("prefix Stra\xC3\x9F""e suffix", searcher), sized_match{7, 7});
	expect_same_match(utf8_find_icase("plain ascii only", searcher), sized_match{});
}

TEST(lagi_string_utils, expand_unicode_codepoint_escapes_supports_search_forms) {
	std::string expanded;

	ASSERT_TRUE(expand_unicode_codepoint_escapes("\\u4F60\\u597D", expanded));
	EXPECT_EQ("\xE4\xBD\xA0\xE5\xA5\xBD", expanded);

	ASSERT_TRUE(expand_unicode_codepoint_escapes("u+4f60/U+1F600", expanded));
	EXPECT_EQ("\xE4\xBD\xA0/\xF0\x9F\x98\x80", expanded);

	ASSERT_TRUE(expand_unicode_codepoint_escapes("prefix U+0041 suffix", expanded));
	EXPECT_EQ("prefix A suffix", expanded);
}

TEST(lagi_string_utils, expand_unicode_codepoint_escapes_rejects_invalid_input) {
	std::string expanded;

	EXPECT_FALSE(expand_unicode_codepoint_escapes("\\u12", expanded));
	EXPECT_FALSE(expand_unicode_codepoint_escapes("u+110000", expanded));
	EXPECT_FALSE(expand_unicode_codepoint_escapes("U+D800", expanded));
}

TEST(lagi_string_utils, unicode_trim_characters_include_white_space_and_bom) {
	EXPECT_TRUE(is_unicode_trim_character(U' '));
	EXPECT_TRUE(is_unicode_trim_character(U'\u00A0'));
	EXPECT_TRUE(is_unicode_trim_character(U'\u3000'));
	EXPECT_TRUE(is_unicode_trim_character(U'\uFEFF'));
	EXPECT_FALSE(is_unicode_trim_character(U'\u200B'));
	EXPECT_FALSE(is_unicode_trim_character(U'A'));
}

TEST(lagi_string_utils, utf8_trim_handles_unicode_boundary_characters) {
	std::string const boundaries = "\t\xC2\xA0\xE3\x80\x80\xEF\xBB\xBF\n";
	std::string const text = boundaries + "center" + boundaries;

	EXPECT_EQ("center" + boundaries, trim_utf8_left_copy(text));
	EXPECT_EQ(boundaries + "center", trim_utf8_right_copy(text));
	EXPECT_EQ("center", trim_utf8_copy(text));
}

TEST(lagi_string_utils, utf8_trim_preserves_invalid_utf8_at_boundaries) {
	std::string const invalid_prefix = "\xFF value";
	std::string const invalid_suffix = "value \xFF";

	EXPECT_EQ(invalid_prefix, trim_utf8_left_copy(invalid_prefix));
	EXPECT_EQ(invalid_suffix, trim_utf8_right_copy(invalid_suffix));
}

// find() is the case-sensitive primitive the search engine relies on for its
// "Match case" path (search_replace_engine.cpp:163). It must be byte-exact and
// must NOT fold ASCII case.
TEST(lagi_string_utils, find_is_case_sensitive_ascii) {
	EXPECT_EQ(0u, find("Foo", "Foo"));
	EXPECT_EQ(4u, find("abc Foo xyz", "Foo"));

	// Differing case must not match.
	EXPECT_EQ(npos, find("foo", "Foo"));
	EXPECT_EQ(npos, find("FOO", "Foo"));
	EXPECT_EQ(npos, find("Foo", "foo"));
}

TEST(lagi_string_utils, find_handles_empty_and_missing) {
	// Empty needle: matches at the starting position (mirrors string_view::find).
	EXPECT_EQ(0u, find("Foo", ""));
	EXPECT_EQ(2u, find("Foo", "", 2));
	EXPECT_EQ(npos, find("", "Foo"));
	EXPECT_EQ(npos, find("abc", "Foo"));
}

// Regression: utf8_find_icase(view, view) previously fell back to a
// case-sensitive find() when StringZilla was disabled, which silently broke
// the search engine's case-insensitive path. This pins its behavior in both
// build configurations.
TEST(lagi_string_utils, utf8_find_icase_is_case_insensitive_ascii) {
	expect_same_match(utf8_find_icase("Foo Bar", "foo"), sized_match{0, 3});
	expect_same_match(utf8_find_icase("Foo Bar", "BAR"), sized_match{4, 3});
	expect_same_match(utf8_find_icase("FOO", "foo"), sized_match{0, 3});
	expect_same_match(utf8_find_icase("foo", "FOO"), sized_match{0, 3});
	expect_same_match(utf8_find_icase("Hello World", "xyz"), sized_match{});
}

// Regression: the cached utf8_icase_searcher path had the same broken fallback.
TEST(lagi_string_utils, utf8_icase_searcher_is_case_insensitive_ascii) {
	utf8_icase_searcher searcher("Foo");

	expect_same_match(utf8_find_icase("Hello Foo Bar", searcher), sized_match{6, 3});
	expect_same_match(utf8_find_icase("FOO at start", searcher), sized_match{0, 3});
	expect_same_match(utf8_find_icase("ends with foo", searcher), sized_match{10, 3});
	expect_same_match(utf8_find_icase("no match here", searcher), sized_match{});
}
