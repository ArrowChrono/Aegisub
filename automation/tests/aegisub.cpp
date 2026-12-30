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

#include <libaegisub/lua/modules.h>
#include <libaegisub/lua/script_reader.h>
#include <libaegisub/lua/utils.h>

#include <libaegisub/dispatch.h>
#include <libaegisub/log.h>

#include <cstdio>
#include <cstdlib>
#include <memory>

using namespace agi::lua;

namespace {
void print_error(lua_State *L) {
	fprintf(stderr, "%s\n", get_string_or_default(L, -1).c_str());
}

int close_and_exit(lua_State *L) {
	int status = lua_tointeger(L, 1);
	lua_close(L);
	exit(status);
}
}

int main(int argc, char **argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: aegisub-lua <script> [args]\n");
		return 1;
	}

	agi::dispatch::Init([](agi::dispatch::Thunk f) { });
	agi::log::log = new agi::log::LogSink;

	// Init lua state
	std::unique_ptr<lua_State, decltype(&lua_close)> state{luaL_newstate(), lua_close};
	lua_State *L = state.get();
	if (!L) {
		fprintf(stderr, "Failed to create Lua state\n");
		return 1;
	}

	preload_modules(L);
	if (!Install(L, {"include"}, "include")) {
		print_error(L);
		return 1;
	}

	// Patch os.exit to close the lua state first since busted calls it when
	// it's done
	lua_getglobal(L, "os");
	lua_pushcfunction(L, close_and_exit);
	lua_setfield(L, -2, "exit");
	lua_pop(L, 1);

	// Build arg table for scripts
	lua_createtable(L, argc - 1, 0);
	for (int i = 1; i < argc; ++i) {
		lua_pushstring(L, argv[i]);
		lua_rawseti(L, -2, i - 1);
	}
	lua_setglobal(L, "arg");

	// Stack needs to be error handler -> function -> args
	lua_pushcfunction(L, add_stack_trace);

	try {
		if (!LoadMainFile(L, argv[1])) {
			print_error(L);
			return 1;
		}
	} catch (agi::Exception const& e) {
		fprintf(stderr, "%s\n", e.GetMessage().c_str());
		return 1;
	}

	for (int i = 2; i < argc; ++i)
		lua_pushstring(L, argv[i]);

	int base = lua_gettop(L) - argc + 1;
	int status = lua_pcall(L, argc - 2, LUA_MULTRET, base);
	if (status && !lua_isnil(L, -1)) {
		print_error(L);
		return status;
	}
}

