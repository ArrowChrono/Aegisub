#include "../../src/subtitle_matcher.h"

#include <gtest/gtest.h>
#include <libaegisub/exception.h>

#include "../../src/ass_dialogue.h"

#include <string>

namespace {
// "é" as a single precomposed code point (U+00E9): C3 A9
const std::string precomposed_e = "caf\xC3\xA9";
// "é" as a base letter + combining acute (U+0065 U+0301): 65 CC 81
const std::string decomposed_e = "caf\x65\xCC\x81";

SearchReplaceSettings base_settings(std::string find) {
	SearchReplaceSettings s;
	s.find = std::move(find);
	s.replace_with = "";
	s.field = SearchReplaceSettings::Field::TEXT;
	s.limit_to = SearchReplaceSettings::Limit::ALL;
	s.match_case = false;
	s.use_regex = false;
	s.use_unicode_escapes = false;
	s.ignore_comments = false;
	s.skip_tags = false;
	s.exact_match = false;
	return s;
}

AssDialogue make_line(std::string text) {
	AssDialogue line;
	line.Style = "Default";
	line.Text = std::move(text);
	return line;
}

// Run a matcher against a line and report whether it matched.
bool matched(const std::function<MatchState(const AssDialogue *, size_t)> &m,
             const AssDialogue &line) {
	return static_cast<bool>(m(&line, 0));
}
}

// ----------------------------------------------------------------------------
// Case-insensitive (default) path: normalization is applied to both sides, so
// precomposed and decomposed forms of the same text must match regardless of
// ASCII case.
// ----------------------------------------------------------------------------
TEST(subtitle_matcher, icase_matches_across_unicode_forms) {
	auto s = base_settings("CAF\xC3\x89"); // "CAFÉ" precomposed, upper
	auto matcher = MakeSubtitleMatcher(s);

	EXPECT_TRUE(matched(matcher, make_line(precomposed_e)));
	EXPECT_TRUE(matched(matcher, make_line(decomposed_e)));
}

// ----------------------------------------------------------------------------
// Regression: match_case must compare raw bytes. Precomposed and decomposed
// forms have different byte sequences, so they must NOT match when the needle
// is in the other form, even though they render identically.
//
// Before the fix, the needle was always NFC-normalized, which silently folded
// these forms together and broke the "match case" contract.
// ----------------------------------------------------------------------------
TEST(subtitle_matcher, match_case_is_byte_exact_for_unicode_forms) {
	// Needle precomposed, haystack decomposed -> different bytes -> no match.
	auto s_pre = base_settings(precomposed_e);
	s_pre.match_case = true;
	EXPECT_FALSE(matched(MakeSubtitleMatcher(s_pre), make_line(decomposed_e)));

	// Needle decomposed, haystack precomposed -> different bytes -> no match.
	auto s_de = base_settings(decomposed_e);
	s_de.match_case = true;
	EXPECT_FALSE(matched(MakeSubtitleMatcher(s_de), make_line(precomposed_e)));

	// Same form on both sides still matches (sanity check).
	EXPECT_TRUE(matched(MakeSubtitleMatcher(s_pre), make_line(precomposed_e)));
	EXPECT_TRUE(matched(MakeSubtitleMatcher(s_de), make_line(decomposed_e)));
}

// ----------------------------------------------------------------------------
// match_case must be ASCII-case sensitive: differing ASCII case must not match.
// ----------------------------------------------------------------------------
TEST(subtitle_matcher, match_case_is_ascii_case_sensitive) {
	auto s = base_settings("Needle");
	s.match_case = true;
	EXPECT_TRUE(matched(MakeSubtitleMatcher(s), make_line("Find Needle here")));
	EXPECT_FALSE(matched(MakeSubtitleMatcher(s), make_line("Find needle here")));
	EXPECT_FALSE(matched(MakeSubtitleMatcher(s), make_line("Find NEEDLE here")));
}

// ----------------------------------------------------------------------------
// Case-insensitive path folds ASCII case.
// ----------------------------------------------------------------------------
TEST(subtitle_matcher, icase_folds_ascii_case) {
	auto s = base_settings("Needle");
	EXPECT_TRUE(matched(MakeSubtitleMatcher(s), make_line("Find needle here")));
	EXPECT_TRUE(matched(MakeSubtitleMatcher(s), make_line("Find NEEDLE here")));
	EXPECT_FALSE(matched(MakeSubtitleMatcher(s), make_line("No match here")));
}

// ----------------------------------------------------------------------------
// Match offsets point into the (possibly normalized) haystack consistently.
// ----------------------------------------------------------------------------
TEST(subtitle_matcher, reports_match_offsets) {
	auto s = base_settings("world");
	auto matcher = MakeSubtitleMatcher(s);
	AssDialogue line = make_line("hello world!");

	auto ms = matcher(&line, 0);
	ASSERT_TRUE(ms);
	EXPECT_EQ(6u, ms.start);
	EXPECT_EQ(11u, ms.end);
}

TEST(subtitle_matcher, regex_replacement_scope_distinguishes_replace_next_and_all) {
	auto s = base_settings("a");
	s.use_regex = true;
	s.replace_with = "$'";
	auto matcher = MakeSubtitleMatcher(s);
	AssDialogue line = make_line("abc");

	auto ms = matcher(&line, 0);
	ASSERT_TRUE(ms);
	EXPECT_EQ("", ExpandSubtitleMatchReplacement(
		ms, s, SubtitleMatchReplacementScope::MATCH_ONLY));
	EXPECT_EQ("bc", ExpandSubtitleMatchReplacement(
		ms, s, SubtitleMatchReplacementScope::SEARCH_CONTEXT));
}

// ----------------------------------------------------------------------------
// An empty replace_with short-circuits the per-match regex format expansion
// (the Find-report recompute path never reads replacements). The match is still
// reported and marked, but both replacement fields stay empty — pinning this
// so a future change to the short-circuit does not silently regress the
// per-keystroke cost.
// ----------------------------------------------------------------------------
TEST(subtitle_matcher, empty_replace_with_short_circuits_format_expansion) {
	auto s = base_settings("\\w+");
	s.use_regex = true;
	// replace_with is "" (base_settings default) — the short-circuit path.
	auto enumerate = MakeSubtitleMatchEnumerator(s);
	AssDialogue line = make_line("abc def");

	auto matches = enumerate(line);
	ASSERT_EQ(2u, matches.size());
	for (auto const& ms : matches) {
		EXPECT_TRUE(ms.has_regex_replacement);
		EXPECT_EQ("", ms.match_only_replacement);
		EXPECT_EQ("", ms.search_context_replacement);
		// ExpandSubtitleMatchReplacement must agree (returns empty for both scopes).
		EXPECT_EQ("", ExpandSubtitleMatchReplacement(
			ms, s, SubtitleMatchReplacementScope::MATCH_ONLY));
		EXPECT_EQ("", ExpandSubtitleMatchReplacement(
			ms, s, SubtitleMatchReplacementScope::SEARCH_CONTEXT));
	}
}

namespace {
void expect_range(MatchState const& hit, size_t start, size_t end, size_t search_end) {
	ASSERT_TRUE(hit);
	EXPECT_EQ(start, hit.start);
	EXPECT_EQ(end, hit.end);
	EXPECT_EQ(search_end, hit.search_end);
}
}

TEST(subtitle_matcher, first_hit_agrees_with_search_order_and_original_ranges) {
	auto check = [](SearchReplaceSettings const& settings, std::string const& text,
	                size_t start, size_t end, size_t search_end) {
		SCOPED_TRACE(text);
		auto line = make_line(text);
		auto first = MakeSubtitleMatcher(settings)(&line, 0);
		auto hits = MakeSubtitleMatchEnumerator(settings)(line);
		ASSERT_FALSE(hits.empty());
		expect_range(first, start, end, search_end);
		expect_range(hits.front(), start, end, search_end);
	};
	check(base_settings("abc"), "xAbc abc", 1, 4, 4);
	check(base_settings(precomposed_e), decomposed_e, 0, 6, 5);
	auto s = base_settings("\\u754C");
	s.use_unicode_escapes = true;
	s.skip_tags = true;
	check(s, "{\\i1}\xE7\x95\x8C", 5, 8, 3);
	s = base_settings(".");
	s.use_regex = true;
	check(s, "\xF0\x9F\x98\x80!", 0, 4, 4);
	s.find = "^$";
	check(s, "", 0, 0, 0);
	for (bool regex : {false, true}) {
		s = base_settings("absent");
		s.use_regex = regex;
		for (auto text : {"", "nothing here"}) {
			auto line = make_line(text);
			EXPECT_FALSE(MakeSubtitleMatcher(s)(&line, 0));
			EXPECT_TRUE(MakeSubtitleMatchEnumerator(s)(line).empty());
		}
	}
}

TEST(subtitle_matcher, cursor_inside_hidden_blocks_starts_before_the_next_visible_character) {
	auto line = make_line(R"(x{\i1}{note}ab{\b1}c)");
	for (bool regex : {false, true}) {
		auto settings = base_settings(regex ? "(?<=x)abc" : "abc");
		settings.use_regex = regex;
		settings.skip_tags = true;
		auto match = MakeSubtitleMatcher(settings);
		for (size_t cursor = 1; cursor <= 12; ++cursor) {
			SCOPED_TRACE(cursor);
			expect_range(match(&line, cursor), 12, 20, 4);
		}
		EXPECT_FALSE(match(&line, 13));
	}
}

TEST(subtitle_matcher, exact_selection_compares_the_entire_searchable_suffix) {
	for (bool sensitive : {false, true}) {
		auto s = base_settings(sensitive ? "ABC" : "abc");
		s.match_case = sensitive;
		s.exact_match = true;
		auto match = MakeSubtitleMatcher(s);
		auto all = MakeSubtitleMatchEnumerator(s);
		auto line = make_line("ABC");
		expect_range(match(&line, 0), 0, 3, 3);
		ASSERT_EQ(1u, all(line).size());
		line.Text = "\xE7\x95\x8C" "ABC";
		EXPECT_FALSE(match(&line, 0));
		EXPECT_TRUE(all(line).empty());
		expect_range(match(&line, 3), 3, 6, 6);
		line.Text = "ABC!";
		EXPECT_FALSE(match(&line, 0));
		EXPECT_TRUE(all(line).empty());
	}
}

TEST(subtitle_matcher, exact_selection_uses_the_requested_field) {
	auto line = make_line("unrelated");
	line.Actor = "Stra\xC3\x9F" "e";
	auto s = base_settings("STRASSE");
	s.field = SearchReplaceSettings::Field::ACTOR;
	s.exact_match = true;
	expect_range(MakeSubtitleMatcher(s)(&line, 0), 0, 7, 7);
	auto hits = MakeSubtitleMatchEnumerator(s)(line);
	ASSERT_EQ(1u, hits.size());
	expect_range(hits.front(), 0, 7, 7);
}

TEST(subtitle_matcher, nfc_reordering_preserves_search_order_before_report_sorting) {
	auto line = make_line("q\xCC\x81\xCC\xA7");
	auto s = base_settings(".");
	s.use_regex = true;
	auto hits = MakeSubtitleMatchEnumerator(s)(line);
	ASSERT_EQ(3u, hits.size());
	expect_range(hits[0], 0, 1, 1);
	expect_range(hits[1], 3, 5, 3);
	expect_range(hits[2], 1, 3, 5);
	expect_range(MakeSubtitleMatcher(s)(&line, 1), 3, 5, 3);
}

TEST(subtitle_matcher, empty_resume_keeps_consuming_alternative_and_remaps_insertions) {
	auto s = base_settings("(?=a)|a");
	s.use_regex = true;
	s.skip_tags = true;
	auto line = make_line("{\\i1}a");
	auto first = MakeSubtitleMatcher(s)(&line, 0);
	auto hits = MakeSubtitleMatchEnumerator(s)(line);
	ASSERT_EQ(2u, hits.size());
	expect_range(first, 5, 5, 0);
	expect_range(hits[0], 5, 5, 0);
	expect_range(hits[1], 5, 6, 1);
	expect_range(MakeSubtitleMatcher(s, first.search_end)(&line, first.end), 5, 6, 1);
	line.Text = "{\\i1}e\xCC\x81" "a";
	expect_range(MakeSubtitleMatcherAfterInsertion(s)(&line, 8), 8, 9, 3);
	s.find = "$";
	auto last = MakeSubtitleMatcher(s)(&line, 0);
	expect_range(last, 9, 9, 3);
	EXPECT_FALSE(MakeSubtitleMatcher(s, last.search_end)(&line, last.end));
	EXPECT_EQ(1u, MakeSubtitleMatchEnumerator(s)(line).size());
}

TEST(subtitle_matcher, regex_keeps_lookbehind_and_replacement_context) {
	auto s = base_settings("(?<=x)(a)");
	s.use_regex = true;
	s.replace_with = "<$1>$'";
	auto line = make_line("xabc");
	auto hits = MakeSubtitleMatchEnumerator(s)(line);
	ASSERT_EQ(1u, hits.size());
	for (auto const& hit : {MakeSubtitleMatcher(s)(&line, 0), MakeSubtitleMatcher(s)(&line, 1), hits.front()}) {
		expect_range(hit, 1, 2, 2);
		EXPECT_EQ("<a>", ExpandSubtitleMatchReplacement(hit, s, SubtitleMatchReplacementScope::MATCH_ONLY));
		EXPECT_EQ("<a>bc", ExpandSubtitleMatchReplacement(hit, s, SubtitleMatchReplacementScope::SEARCH_CONTEXT));
	}
	s.replace_with = "$`<$1>$'";
	auto first = MakeSubtitleMatcher(s)(&line, 0);
	auto all = MakeSubtitleMatchEnumerator(s)(line);
	ASSERT_TRUE(first);
	ASSERT_EQ(1u, all.size());
	EXPECT_EQ("<a>", ExpandSubtitleMatchReplacement(first, s, SubtitleMatchReplacementScope::MATCH_ONLY));
	EXPECT_EQ("x<a>bc", ExpandSubtitleMatchReplacement(all.front(), s, SubtitleMatchReplacementScope::SEARCH_CONTEXT));
	s.find = "^a";
	EXPECT_FALSE(MakeSubtitleMatcher(s)(&line, 1));
}

TEST(subtitle_matcher, invalid_queries_fail_when_compiled) {
	auto s = base_settings("(");
	s.use_regex = true;
	EXPECT_THROW(MakeSubtitleMatcher(s), boost::regex_error);
	EXPECT_THROW(MakeSubtitleMatchEnumerator(s), boost::regex_error);
	s.find = "\\u12";
	s.use_unicode_escapes = true;
	EXPECT_THROW(MakeSubtitleMatcher(s), agi::InvalidInputException);
	EXPECT_THROW(MakeSubtitleMatchEnumerator(s), agi::InvalidInputException);
}
