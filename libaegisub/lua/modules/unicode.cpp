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

#include <libaegisub/lua/ffi.h>
#include <libaegisub/lua/utils.h>

#include <libaegisub/unicode.h>

#include <utility>

namespace {
int grapheme_len(lua_State *L) {
	size_t size;
	auto data = luaL_checklstring(L, 1, &size);
	agi::lua::push_value(L, agi::unicode::advance_graphemes({data, size}).count);
	return 1;
}

int next_grapheme(lua_State *L) {
	size_t size;
	auto data = lua_tolstring(L, lua_upvalueindex(1), &size);
	auto const offset = static_cast<size_t>(lua_tointeger(L, lua_upvalueindex(2)));
	if (offset == size) return 0;
	auto const length = agi::unicode::advance_graphemes({data + offset, size - offset}, 1).offset;
	lua_pushlstring(L, data + offset, length);
	lua_pushinteger(L, lua_tointeger(L, lua_upvalueindex(3)) + 1);
	lua_pushvalue(L, -1);
	lua_replace(L, lua_upvalueindex(3));
	agi::lua::push_value(L, offset + length);
	lua_replace(L, lua_upvalueindex(2));
	return 2;
}

int graphemes(lua_State *L) {
	luaL_checktype(L, 1, LUA_TSTRING);
	lua_pushvalue(L, 1);
	lua_pushinteger(L, 0);
	lua_pushinteger(L, 0);
	lua_pushcclosure(L, agi::lua::exception_wrapper<next_grapheme>, 3);
	return 1;
}

int charwidth(lua_State *L) {
	size_t size;
	auto text = luaL_checklstring(L, 1, &size);
	auto index = luaL_optinteger(L, 2, 1);
	if (index < 0) index += static_cast<lua_Integer>(size) + 1;
	// Out-of-range positions count as one byte, including in karaskel.
	auto byte = index > 0 && std::cmp_less_equal(index, size) ? static_cast<unsigned char>(text[index - 1]) : 0;
	lua_pushinteger(L, byte < 128 ? 1 : byte < 224 ? 2 : byte < 240 ? 3 : 4);
	return 1;
}

template<auto func>
int convert(lua_State *L) {
	// Like the original FFI call, case conversion ends at the first NUL.
	agi::lua::push_value(L, func(luaL_checkstring(L, 1)));
	return 1;
}

auto upper(const char *text) { return agi::unicode::upper(text); }
auto lower(const char *text) { return agi::unicode::lower(text); }

template<auto func>
char *wrap(const char *str, char **err) {
	try {
		return agi::lua::strndup(func(str));
	} catch (std::exception const& e) {
		*err = strdup(e.what());
		return nullptr;
	}
}
}

extern "C" int luaopen_unicode_native(lua_State *L) {
	lua_createtable(L, 0, 6);
	agi::lua::set_field<charwidth>(L, "charwidth");
	agi::lua::set_field<graphemes>(L, "graphemes");
	agi::lua::set_field<grapheme_len>(L, "grapheme_len");
	agi::lua::set_field<convert<upper>>(L, "to_upper_case");
	agi::lua::set_field<convert<lower>>(L, "to_lower_case");
	agi::lua::set_field<convert<agi::unicode::fold>>(L, "to_fold_case");
	return 1;
}

extern "C" int luaopen_unicode_impl(lua_State *L) {
	agi::lua::register_lib_table(L, {},
		"to_upper_case", wrap<upper>,
		"to_lower_case", wrap<lower>,
		"to_fold_case", wrap<agi::unicode::fold>);
	agi::lua::set_field<graphemes>(L, "graphemes");
	agi::lua::set_field<grapheme_len>(L, "grapheme_len");
	return 1;
}
