// Copyright (c) 2014, Thomas Goyne <plorkyeran@aegisub.org>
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

#include "libaegisub/lua/ffi.h"
#include "libaegisub/lua/utils.h"
#include "libaegisub/make_unique.h"

#include <boost/regex/icu.hpp>
#include <utility>
#if defined(AEGISUB_SYSTEM_ICU) && !defined(AEGISUB_BOOST_REGEX_WINDOWS_ICU)
#error Reinstall Boost.Regex using the Windows ICU overlay in cmake/vcpkg-ports
#endif

using boost::u32regex;
namespace {
// A cmatch with a match range attached to it so that we can return a pointer to
// an int pair without an extra heap allocation each time (LuaJIT can't compile
// ffi calls which return aggregates by value)
struct agi_re_match {
	boost::cmatch m;
	int range[2];
};

struct agi_re_flag {
	const char *name;
	int value;
};
}

namespace agi {
	AGI_DEFINE_TYPE_NAME(u32regex);
	AGI_DEFINE_TYPE_NAME(agi_re_match);
	AGI_DEFINE_TYPE_NAME(agi_re_flag);
}

namespace {
using match = agi_re_match;
bool search(u32regex& re, const char *str, size_t len, int start, boost::cmatch& result) {
	if (start < 0 || std::cmp_greater(start, len))
		throw std::out_of_range("Invalid regular expression start position");
	return u32regex_search(str + start, str + len, result, re,
		start > 0 ? boost::match_prev_avail | boost::match_not_bob : boost::match_default);
}

// boost::regex can throw (for example on invalid UTF-8), and exceptions must
// not unwind through LuaJIT frames. Report them through an out parameter.
template<typename Func>
auto wrap(char **err, Func f) -> decltype(f()) {
	try {
		return f();
	}
	catch (std::exception const& e) {
		*err = strdup(e.what());
	}
	catch (...) {
		*err = strdup("Unknown error");
	}
	return decltype(f()){};
}

match *regex_match(u32regex& re, const char *str, size_t len, int start, char **err) {
	return wrap(err, [&]() -> match * {
		auto result = agi::make_unique<match>();
		if (!search(re, str, len, start, result->m))
			return nullptr;
		return result.release();
	});
}

int *regex_get_match(match& match, size_t idx) {
	if (idx > match.m.size() || !match.m[idx].matched)
		return nullptr;
	match.range[0] = std::distance(match.m.prefix().first, match.m[idx].first) + 1;
	match.range[1] = std::distance(match.m.prefix().first, match.m[idx].second);
	return match.range;
}

int *regex_search(u32regex& re, const char *str, size_t len, size_t start, char **err) {
	return wrap(err, [&]() -> int * {
		boost::cmatch result;
		if (!search(re, str, len, start, result))
			return nullptr;

		auto ret = static_cast<int *>(malloc(sizeof(int) * 2));
		if (!ret) return nullptr;
		ret[0] = start + result.position() + 1;
		ret[1] = start + result.position() + result.length();
		return ret;
	});
}

std::string replace(u32regex& re, const char *replacement, const char *str, size_t len, int max_count) {
	// Boost regex_replace can only do one or unlimited replacements.
	auto match = boost::u32regex_iterator<const char *>(str, str + len, re);
	auto end_it = boost::u32regex_iterator<const char *>();

	auto suffix = str;

	std::string ret;
	auto out = back_inserter(ret);
	while (match != end_it && max_count > 0) {
		copy(suffix, match->prefix().second, out);
		match->format(out, replacement);
		suffix = match->suffix().first;
		++match;
		--max_count;
	}

	ret += suffix;
	return ret;
}

char *regex_replace(u32regex& re, const char *replacement, const char *str, size_t len, int max_count, char **err) {
	return wrap(err, [&] { return agi::lua::strndup(replace(re, replacement, str, len, max_count)); });
}

u32regex compile(const char *pattern, int flags) {
	return boost::make_u32regex(pattern, boost::u32regex::perl | flags);
}

u32regex *regex_compile(const char *pattern, int flags, char **err) {
	return wrap(err, [&] { return new u32regex(compile(pattern, flags)); });
}

void regex_free(u32regex *re) { delete re; }
void match_free(match *m) { delete m; }

const agi_re_flag *get_regex_flags() {
	static const agi_re_flag flags[] = {
		{"ICASE", boost::u32regex::icase},
		{"NOSUB", boost::u32regex::nosubs},
		{"COLLATE", boost::u32regex::collate},
		{"NEWLINE_ALT", boost::u32regex::newline_alt},
		{"NO_MOD_M", boost::u32regex::no_mod_m},
		{"NO_MOD_S", boost::u32regex::no_mod_s},
		{"MOD_S", boost::u32regex::mod_s},
		{"MOD_X", boost::u32regex::mod_x},
		{"NO_EMPTY_SUBEXPRESSIONS", boost::u32regex::no_empty_expressions},
		{nullptr, 0}
	};
	return flags;
}

constexpr char regex_type[] = "aegisub.u32regex";

int destroy_regex(lua_State *L) {
	auto& re = agi::lua::get<u32regex>(L, 1, regex_type);
	lua_pushnil(L);
	lua_setmetatable(L, 1);
	std::destroy_at(&re);
	return 0;
}

int compile_regex(lua_State *L) {
	auto pattern = luaL_checkstring(L, 1);
	auto flags = agi::lua::check_int(L, 2);
	auto *re = agi::lua::make<u32regex>(L, regex_type, compile(pattern, flags));
	lua_pushlightuserdata(L, re);
	return 2;
}

template<bool captures>
int find_regex(lua_State *L) {
	auto& re = agi::lua::get<u32regex>(L, 1, regex_type);
	size_t size;
	auto text = luaL_checklstring(L, 2, &size);
	auto start = agi::lua::check_int(L, 3);
	if (std::cmp_greater(start, size)) return 0;
	match result;
	if (!search(re, text, size, start, result.m)) return 0;
	if constexpr (!captures) {
		lua_pushinteger(L, start + result.m.position() + 1);
		lua_pushinteger(L, start + result.m.position() + result.m.length());
		return 2;
	}
	// Copy offsets while the Lua string is pinned. No match object or borrowed
	// input pointer survives the call, even if a later replacement callback fails.
	lua_createtable(L, static_cast<int>(result.m.size() * 2), 0);
	int slot = 1;
	for (size_t i = 0; i < result.m.size(); ++i) {
		if (!regex_get_match(result, i)) break;
		for (int offset : result.range) {
			lua_pushinteger(L, offset);
			lua_rawseti(L, -2, slot++);
		}
	}
	return 1;
}

int replace_regex(lua_State *L) {
	auto& re = agi::lua::get<u32regex>(L, 1, regex_type);
	size_t size;
	auto text = luaL_checklstring(L, 2, &size);
	auto replacement = luaL_checkstring(L, 3);
	auto result = replace(re, replacement, text, size, agi::lua::check_int(L, 4));
	lua_pushstring(L, result.c_str());
	return 1;
}
}

extern "C" int luaopen_re_native(lua_State *L) {
	luaL_newmetatable(L, regex_type);
	agi::lua::set_field<destroy_regex>(L, "__gc");
	lua_pop(L, 1);
	lua_createtable(L, 0, 4);
	agi::lua::set_field<compile_regex>(L, "compile");
	agi::lua::set_field<find_regex<false>>(L, "search");
	agi::lua::set_field<find_regex<true>>(L, "match");
	agi::lua::set_field<replace_regex>(L, "replace");
	return 1;
}

extern "C" int luaopen_re_impl(lua_State *L) {
	agi::lua::register_lib_table(L, {"agi_re_match", "u32regex"},
		"search", regex_search,
		"match", regex_match,
		"get_match", regex_get_match,
		"replace", regex_replace,
		"compile", regex_compile,
		"get_flags", get_regex_flags,
		"match_free", match_free,
		"regex_free", regex_free);
	return 1;
}
