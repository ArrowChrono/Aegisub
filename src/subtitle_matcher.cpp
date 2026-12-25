// Copyright (c) 2026
// Copyright (c) 2013, Thomas Goyne <plorkyeran@aegisub.org>
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
// ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
//
// Aegisub Project http://www.aegisub.org/

/// @file subtitle_matcher.cpp
/// @see subtitle_matcher.h

#include "subtitle_matcher.h"

#include "ass_dialogue.h"

#include <libaegisub/exception.h>
#include <libaegisub/string_utils.h>
#include <libaegisub/util.h>

#include <libaegisub/unicode.h>

#include <libaegisub/icu.h>

#include <algorithm>
#include <iterator>
#include <optional>
#include <variant>
#include <vector>

auto SubtitleSearchField(SearchReplaceSettings::Field field) -> decltype(&AssDialogueBase::Text) {
	switch (field) {
		case SearchReplaceSettings::Field::TEXT: return &AssDialogueBase::Text;
		case SearchReplaceSettings::Field::STYLE: return &AssDialogueBase::Style;
		case SearchReplaceSettings::Field::ACTOR: return &AssDialogueBase::Actor;
		case SearchReplaceSettings::Field::EFFECT: return &AssDialogueBase::Effect;
	}
	throw agi::InternalError("Bad field for search");
}

namespace {
static const size_t bad_pos = -1;
static const MatchState bad_match{0, bad_pos};

std::string const& get_field_text(const AssDialogue *diag, decltype(&AssDialogueBase::Text) field) {
	return (diag->*field).get();
}

typedef std::function<MatchState(const AssDialogue *, size_t)> matcher;

struct nfc_offset_map {
	std::string normalized;
	std::vector<agi::unicode::SourceSpan> source;
	std::vector<size_t> orig_to_nfc;

	void build(std::string const& original) {
		normalized = agi::unicode::normalize_with_spans(original, source);
		orig_to_nfc.clear();
		if (source.empty()) return;

		// Advance only through the prefix fully covered by the original cursor.
		// Reordered marks may put later source bytes before earlier ones.
		orig_to_nfc.resize(original.size() + 1);
		size_t pos = 0;
		for (size_t i = 0; i <= original.size(); ++i) {
			while (pos < source.size() && source[pos].end <= i) ++pos;
			orig_to_nfc[i] = pos;
		}
	}

	[[nodiscard]] size_t to_nfc(size_t orig_pos) const {
		if (source.empty()) return std::min(orig_pos, normalized.size());
		return orig_to_nfc[std::min(orig_pos, orig_to_nfc.size() - 1)];
	}

	[[nodiscard]] std::pair<size_t, size_t> to_orig_range(size_t start, size_t end) const {
		start = std::min(start, normalized.size());
		end = std::min(end, normalized.size());
		if (source.empty()) return {start, end};
		if (start >= end) {
			auto cursor = start < source.size() ? source[start].begin : source.back().end;
			return {cursor, cursor};
		}
		auto range = source[start];
		for (size_t i = start + 1; i < end; ++i) {
			range.begin = std::min(range.begin, source[i].begin);
			range.end = std::max(range.end, source[i].end);
		}
		return {range.begin, range.end};
	}
};

class noop_accessor {
	boost::flyweight<std::string> AssDialogueBase::*field;
	size_t nfc_view_start = 0;
	std::string haystack;
	bool do_normalize;
	nfc_offset_map nfc_map;
	std::string cached_raw;

public:
	noop_accessor(SearchReplaceSettings::Field f, bool normalize)
	: field(SubtitleSearchField(f)), do_normalize(normalize) { }

	void ensure_map(std::string const& raw) {
		if (!do_normalize) {
			haystack = raw;
			return;
		}
		if (cached_raw == raw && !nfc_map.normalized.empty()) {
			haystack = nfc_map.normalized;
			return;
		}
		cached_raw = raw;
		nfc_map.build(raw);
		haystack = nfc_map.normalized;
	}

	void prepare(const AssDialogue *d) {
		ensure_map(get_field_text(d, field));
	}

	std::string const& full_haystack() const { return haystack; }

	size_t orig_to_search(size_t orig_start) const {
		return do_normalize ? nfc_map.to_nfc(orig_start) : orig_start;
	}

	agi::util::strings::view get_view(const AssDialogue *d, size_t orig_start) {
		prepare(d);
		nfc_view_start = orig_to_search(orig_start);
		return agi::util::strings::subview(haystack, nfc_view_start);
	}

	std::string get_string(const AssDialogue *d, size_t s) {
		return std::string(get_view(d, s));
	}

	/// `abs_s`/`abs_e` are offsets in full_haystack().
	MatchState make_match_state_abs(size_t abs_s, size_t abs_e) {
		MatchState ms;
		ms.search_end = abs_e;
		if (do_normalize) {
			auto range = nfc_map.to_orig_range(abs_s, abs_e);
			ms.start = range.first;
			ms.end = range.second;
		}
		else {
			ms.start = abs_s;
			ms.end = abs_e;
		}
		return ms;
	}

	MatchState make_match_state(size_t s, size_t e) {
		return make_match_state_abs(nfc_view_start + s, nfc_view_start + e);
	}
};

class skip_tags_accessor {
	boost::flyweight<std::string> AssDialogueBase::*field;
	agi::util::tagless_find_helper helper;
	std::string haystack;
	std::string stripped;
	size_t plain_view_start = 0;
	bool do_normalize;
	nfc_offset_map nfc_map;
	std::string cached_raw;

public:
	skip_tags_accessor(SearchReplaceSettings::Field f, bool normalize)
	: field(SubtitleSearchField(f)), do_normalize(normalize) { }

	void ensure_map(std::string const& raw) {
		if (!do_normalize) {
			haystack = raw;
			return;
		}
		if (cached_raw == raw && !nfc_map.normalized.empty()) {
			haystack = nfc_map.normalized;
			return;
		}
		cached_raw = raw;
		nfc_map.build(raw);
		haystack = nfc_map.normalized;
	}

	void prepare(const AssDialogue *d) {
		ensure_map(get_field_text(d, field));
		// Full tagless surface so lookbehind can see plain text before the cursor.
		stripped = helper.strip_tags(haystack, 0);
	}

	std::string const& full_haystack() const { return stripped; }

	/// Map original-field cursor into the full tag-stripped string.
	size_t orig_to_search(size_t orig_start) const {
		size_t hay = do_normalize ? nfc_map.to_nfc(orig_start) : orig_start;
		return helper.stripped_offset(std::min(hay, haystack.size()));
	}

	agi::util::strings::view get_view(const AssDialogue *d, size_t orig_start) {
		prepare(d);
		plain_view_start = orig_to_search(orig_start);
		return agi::util::strings::subview(stripped, plain_view_start);
	}

	std::string get_string(const AssDialogue *d, size_t s) {
		return std::string(get_view(d, s));
	}

	MatchState make_match_state_abs(size_t abs_s, size_t abs_e) {
		MatchState ms;
		ms.search_end = abs_e;
		size_t s = abs_s;
		size_t e = abs_e;
		helper.map_range(s, e);
		if (do_normalize) {
			auto range = nfc_map.to_orig_range(s, e);
			ms.start = range.first;
			ms.end = range.second;
		}
		else {
			ms.start = s;
			ms.end = e;
		}
		return ms;
	}

	MatchState make_match_state(size_t s, size_t e) {
		return make_match_state_abs(plain_view_start + s, plain_view_start + e);
	}
};

using utf8_iterator = std::string::const_iterator;
using u32_iterator = boost::u8_to_u32_iterator<utf8_iterator, UChar32>;
using u32_match = boost::match_results<u32_iterator>;

std::string format_regex_match(u32_match const& source, boost::u32regex const& regex,
                               std::string const& format, bool match_only) {
	auto result = source;
	if (match_only) {
		auto const match_begin = result[0].first;
		auto const match_end = result[0].second;
		// match_results exposes stored sub-matches as const references even on a
		// mutable result. This is a private copy, so narrowing its context is safe.
		auto& prefix = const_cast<u32_match::value_type&>(result.prefix());
		auto& suffix = const_cast<u32_match::value_type&>(result.suffix());
		prefix.first = prefix.second = match_begin;
		prefix.matched = false;
		suffix.first = suffix.second = match_end;
		suffix.matched = false;
	}

	std::vector<UChar32> u32_format;
	u32_format.assign(
		u32_iterator(format.cbegin(), format.cbegin(), format.cend()),
		u32_iterator(format.cend(), format.cbegin(), format.cend()));

	std::string output;
	boost::utf8_output_iterator<std::back_insert_iterator<std::string>> out(std::back_inserter(output));
	auto const* format_begin = u32_format.empty() ? static_cast<UChar32 const*>(nullptr) : u32_format.data();
	auto const* format_end = u32_format.empty() ? static_cast<UChar32 const*>(nullptr)
	                                           : u32_format.data() + u32_format.size();
	boost::BOOST_REGEX_DETAIL_NS::regex_format_imp(
		out, result, format_begin, format_end, boost::format_default, regex.get_traits());
	return output;
}

void set_regex_replacements(MatchState& ms, u32_match const& result,
                            boost::u32regex const& regex, std::string const& format) {
	ms.has_regex_replacement = true;
	// Short-circuit an empty format: format_regex_match does two UTF-32
	// traversals per call, and a Find report (or any search with no replace
	// string) never consumes the result. Avoiding the work matters on the
	// per-keystroke recompute path, where the enumerator runs once per edited
	// line per keystroke.
	if (format.empty()) {
		ms.match_only_replacement.clear();
		ms.search_context_replacement.clear();
		return;
	}
	ms.match_only_replacement = format_regex_match(result, regex, format, true);
	ms.search_context_replacement = format_regex_match(result, regex, format, false);
}

std::string prepare_search_text(SearchReplaceSettings const& settings) {
	if (!settings.use_unicode_escapes)
		return settings.find;

	std::string expanded;
	if (!agi::util::strings::expand_unicode_codepoint_escapes(settings.find, expanded))
		throw agi::InvalidInputException("Invalid Unicode escape. Use \\uXXXX, \\UXXXXXXXX, u+XXXX, or U+XXXX.");
	return expanded;
}

using agi::util::strings::sized_match;
using agi::util::strings::utf8_icase_searcher;
using CompiledSearch = std::variant<std::string, utf8_icase_searcher, boost::u32regex>;

CompiledSearch compile_search(SearchReplaceSettings const& settings) {
	auto text = prepare_search_text(settings);
	if (!settings.match_case)
		text = agi::unicode::normalize(text);
	if (settings.use_regex) {
		int flags = boost::u32regex::perl;
		if (!settings.match_case)
			flags |= boost::u32regex::icase;
		return boost::make_u32regex(text, flags);
	}
	if (!settings.match_case)
		return utf8_icase_searcher(text);
	return text;
}

sized_match literal_find(CompiledSearch const& query, std::string_view suffix, bool exact) {
	if (auto const* literal = std::get_if<std::string>(&query)) {
		if (exact && suffix != *literal)
			return {};
		auto const pos = exact ? 0 : agi::util::strings::find(suffix, *literal);
		if (pos == agi::util::strings::npos)
			return {};
		return {.offset = pos, .length = literal->size()};
	}
	auto const hit = std::get<utf8_icase_searcher>(query).find(suffix);
	if (exact && (hit.offset != 0 || hit.length != suffix.size()))
		return {};
	return hit;
}

bool regex_search_from(std::string const& full, size_t from, boost::u32regex const& regex,
                       bool reject_initial_empty, u32_match& result) {
	// Retain the complete field as the base for lookbehind and mid-field anchors.
	auto const begin = full.cbegin();
	auto const end = full.cend();
	u32_iterator const base(begin, begin, end);
	u32_iterator const first(begin + static_cast<std::ptrdiff_t>(from), begin, end);
	u32_iterator const last(end, begin, end);
	auto flags = from > 0
		? (boost::match_not_bol | boost::match_not_bob | boost::match_prev_avail)
		: boost::match_default;
	// A consuming alternative at the same position is still eligible.
	if (reject_initial_empty)
		flags |= boost::regex_constants::match_not_initial_null;
	return boost::regex_search(first, last, result, regex, flags, base);
}

template<typename Accessor>
matcher get_matcher(SearchReplaceSettings const& settings, Accessor a,
                    std::optional<size_t> search_after_empty = std::nullopt, bool after_insertion = false) {
	return [query = compile_search(settings), a = std::move(a), field = SubtitleSearchField(settings.field),
	        exact = settings.exact_match, format = settings.use_regex ? settings.replace_with : std::string{}, search_after_empty, after_insertion]
	       (AssDialogue const* diag, size_t start) mutable -> MatchState {
		size_t search_at = start;
		size_t const limit = get_field_text(diag, field).size() + 1;
		while (search_at <= limit) {
			MatchState ms;
			if (auto const* regex = std::get_if<boost::u32regex>(&query)) {
				a.prepare(diag);
				auto const& full = a.full_haystack();
				auto const from = search_after_empty ? *search_after_empty : a.orig_to_search(search_at);
				bool const reject_empty = search_after_empty || (after_insertion && search_at == start);
				u32_match result;
				if (from > full.size() || !regex_search_from(full, from, *regex, reject_empty, result))
					return bad_match;
				ms = a.make_match_state_abs(result[0].first.base() - full.cbegin(),
				                            result[0].second.base() - full.cbegin());
				if (search_after_empty || ms.start >= start) {
					set_regex_replacements(ms, result, *regex, format);
					return ms;
				}
			}
			else {
				auto const hit = literal_find(query, a.get_view(diag, search_at), exact);
				if (!hit)
					return bad_match;
				ms = a.make_match_state(hit.offset, hit.offset + hit.length);
				if (ms.start >= start)
					return ms;
			}

			// NFC reordering can map a hit behind the original-field cursor.
			if (ms.end > search_at)
				search_at = ms.end;
			else
				++search_at;
			if (ms.end == ms.start && search_at == ms.end)
				++search_at;
		}
		return bad_match;
	};
}

size_t advance_search_utf8(std::string const& text, size_t pos) {
	if (pos >= text.size())
		return text.size() + 1;
	size_t next = pos + 1;
	while (next < text.size() && (static_cast<unsigned char>(text[next]) & 0xC0) == 0x80)
		++next;
	return next;
}

template<typename Accessor>
std::vector<MatchState> enumerate_with_accessor(AssDialogue const& line, CompiledSearch const& query,
                                                bool exact, std::string const& format, Accessor& a) {
	std::vector<MatchState> out;
	a.prepare(&line);
	auto const& full = a.full_haystack();
	size_t search_pos = 0;
	bool previous_match_empty = false;
	while (search_pos <= full.size()) {
		if (auto const* regex = std::get_if<boost::u32regex>(&query)) {
			u32_match result;
			if (!regex_search_from(full, search_pos, *regex, previous_match_empty, result))
				break;
			auto const& hit = result[0];
			auto ms = a.make_match_state_abs(hit.first.base() - full.cbegin(), hit.second.base() - full.cbegin());
			set_regex_replacements(ms, result, *regex, format);
			previous_match_empty = hit.first == hit.second;
			out.push_back(std::move(ms));
		}
		else {
			auto const hit = literal_find(query, agi::util::strings::subview(full, search_pos), exact);
			if (!hit)
				break;
			if (previous_match_empty && hit.offset == 0 && hit.length == 0) {
				search_pos = advance_search_utf8(full, search_pos);
				previous_match_empty = false;
				continue;
			}
			auto const start = search_pos + hit.offset;
			out.push_back(a.make_match_state_abs(start, start + hit.length));
			previous_match_empty = hit.length == 0;
		}
		search_pos = out.back().search_end;
	}
	return out;
}

template<typename Accessor>
SubtitleMatchEnumerator get_match_enumerator(SearchReplaceSettings const& settings, Accessor a) {
	return [query = compile_search(settings), a = std::move(a), exact = settings.exact_match,
	        format = settings.use_regex ? settings.replace_with : std::string{}](AssDialogue const& line) mutable {
		return enumerate_with_accessor(line, query, exact, format, a);
	};
}

} // namespace

std::function<MatchState(const AssDialogue *, size_t)>
MakeSubtitleMatcher(SearchReplaceSettings const& settings) {
	const bool normalize = !settings.match_case;
	if (settings.skip_tags)
		return get_matcher(settings, skip_tags_accessor(settings.field, normalize));
	return get_matcher(settings, noop_accessor(settings.field, normalize));
}

std::function<MatchState(const AssDialogue *, size_t)>
MakeSubtitleMatcher(SearchReplaceSettings const& settings, size_t search_after_empty) {
	const bool normalize = !settings.match_case;
	if (settings.skip_tags)
		return get_matcher(settings, skip_tags_accessor(settings.field, normalize), search_after_empty);
	return get_matcher(settings, noop_accessor(settings.field, normalize), search_after_empty);
}

std::function<MatchState(const AssDialogue *, size_t)>
MakeSubtitleMatcherAfterInsertion(SearchReplaceSettings const& settings) {
	if (settings.skip_tags)
		return get_matcher(settings, skip_tags_accessor(settings.field, !settings.match_case), std::nullopt, true);
	return get_matcher(settings, noop_accessor(settings.field, !settings.match_case), std::nullopt, true);
}

SubtitleMatchEnumerator
MakeSubtitleMatchEnumerator(SearchReplaceSettings const& settings) {
	const bool normalize = !settings.match_case;
	if (settings.skip_tags)
		return get_match_enumerator(settings, skip_tags_accessor(settings.field, normalize));
	return get_match_enumerator(settings, noop_accessor(settings.field, normalize));
}

std::string ExpandSubtitleMatchReplacement(MatchState const& ms,
                                           SearchReplaceSettings const& settings,
                                           SubtitleMatchReplacementScope scope) {
	if (!ms.has_regex_replacement)
		return settings.replace_with;
	return scope == SubtitleMatchReplacementScope::MATCH_ONLY
		? ms.match_only_replacement
		: ms.search_context_replacement;
}
