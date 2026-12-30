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

#include "libaegisub/fs.h"
#include "libaegisub/lua/ffi.h"
#include "libaegisub/lua/utils.h"

#include <filesystem>
#include <stdexcept>
#include <system_error>

using namespace agi::fs;
using namespace agi::lua;
namespace bfs = std::filesystem;

namespace agi {
AGI_DEFINE_TYPE_NAME(DirectoryIterator);
}

namespace {
template<typename Func>
auto wrap(char **err, Func f) -> decltype(f()) {
	try {
		return f();
	}
	catch (std::exception const& e) {
		*err = strdup(e.what());
	}
	catch (agi::Exception const& e) {
		*err = strndup(e.GetMessage());
	}
	catch (...) {
		*err = strdup("Unknown error");
	}
	return 0;
}

template<typename Ret>
bool setter(const char *path, char **err, Ret (*f)(bfs::path const&)) {
	return wrap(err, [=]{
		f(PathFromString(path));
		return true;
	});
}

bool lfs_chdir(const char *dir, char **err) {
	return setter(dir, err, &bfs::current_path);
}

char *currentdir(char **err) {
	return wrap(err, []{
		return strndup(PathToString(bfs::current_path()));
	});
}

bool mkdir(const char *dir, char **err) {
	return setter(dir, err, &CreateDirectory);
}

bool lfs_rmdir(const char *dir, char **err) {
	return setter(dir, err, &Remove);
}

bool touch(const char *path, char **err) {
	return setter(path, err, &Touch);
}

char *dir_next(DirectoryIterator &it, char **err) {
	if (it == end(it)) return nullptr;
	return wrap(err, [&]{
		auto str = *it;
		++it;
		return strndup(str);
	});
}

void dir_close(DirectoryIterator &it) {
	it = DirectoryIterator();
}

void dir_free(DirectoryIterator *it) {
	delete it;
}

DirectoryIterator *dir_new(const char *path, char **err) {
	return wrap(err, [=]{
		// DirectoryIterator deliberately treats an unopenable directory as an
		// empty iterator for its other callers. The Lua lfs contract is stricter:
		// lfs.dir must report an error immediately, like vanilla lfs.
		std::error_code ec;
		bfs::directory_iterator(PathFromString(path), ec);
		if (ec)
			throw std::runtime_error("cannot open " + std::string(path) + ": " + ec.message());
		return new DirectoryIterator(PathFromString(path), "");
	});
}

const char *file_mode(bfs::path const& path) {
	switch (bfs::status(path).type()) {
		case bfs::file_type::not_found: return nullptr;
		case bfs::file_type::regular: return "file";
		case bfs::file_type::directory: return "directory";
		case bfs::file_type::symlink: return "link";
		case bfs::file_type::block: return "block device";
		case bfs::file_type::character: return "char device";
		case bfs::file_type::fifo: return "fifo";
		case bfs::file_type::socket: return "socket";
		default: return "other";
	}
}

const char *get_mode(const char *path, char **err) {
	return wrap(err, [=] { return file_mode(PathFromString(path)); });
}

time_t get_mtime(const char *path, char **err) {
	return wrap(err, [=] { return ModifiedTime(PathFromString(path)); });
}

uintmax_t get_size(const char *path, char **err) {
	return wrap(err, [=] { return Size(PathFromString(path)); });
}

// Path operations return nil plus a diagnostic. dir() alone raises it.
template<auto operation>
int filesystem_call(lua_State *L) {
	try {
		return operation(L);
	}
	catch (agi::Exception const& e) {
		lua_pushnil(L);
		push_value(L, e.GetMessage());
	}
	catch (std::exception const& e) {
		lua_pushnil(L);
		push_value(L, e.what());
	}
	return 2;
}

int attributes(lua_State *L) {
	auto path = PathFromString(luaL_checkstring(L, 1));
	auto field = get_string(L, 2);
	if (field == "modification")
		lua_pushnumber(L, static_cast<lua_Number>(ModifiedTime(path)));
	else if (field == "size")
		lua_pushnumber(L, static_cast<lua_Number>(Size(path)));
	else {
		auto mode = file_mode(path);
		if (mode && field != "mode") {
			lua_createtable(L, 0, 3);
			set_field(L, "mode", mode);
			set_field(L, "modification", static_cast<double>(ModifiedTime(path)));
			set_field(L, "size", static_cast<double>(Size(path)));
			return 1;
		}
		lua_pushstring(L, mode);
	}
	lua_pushnil(L);
	return 2;
}

int working_directory(lua_State *L) {
	push_value(L, bfs::current_path());
	lua_pushnil(L);
	return 2;
}

template<auto operation>
int change_path(lua_State *L) {
	operation(PathFromString(luaL_checkstring(L, 1)));
	lua_pushboolean(L, true);
	return 1;
}
}

extern "C" int luaopen_lfs_native(lua_State *L) {
	constexpr auto chdir = static_cast<void (*)(bfs::path const&)>(&bfs::current_path);
	lua_createtable(L, 0, 6);
	set_field<filesystem_call<attributes>>(L, "attributes");
	set_field<filesystem_call<working_directory>>(L, "currentdir");
	set_field<filesystem_call<change_path<chdir>>>(L, "chdir");
	set_field<filesystem_call<change_path<CreateDirectory>>>(L, "mkdir");
	set_field<filesystem_call<change_path<Remove>>>(L, "rmdir");
	set_field<filesystem_call<change_path<Touch>>>(L, "touch");
	return 1;
}

extern "C" int luaopen_lfs_impl(lua_State *L) {
	agi::lua::register_lib_table(L, {"DirectoryIterator"},
		"chdir", lfs_chdir,
		"currentdir", currentdir,
		"mkdir", mkdir,
		"rmdir", lfs_rmdir,
		"touch", touch,
		"get_mtime", get_mtime,
		"get_mode", get_mode,
		"get_size", get_size,
		"dir_new", dir_new,
		"dir_free", dir_free,
		"dir_next", dir_next,
		"dir_close", dir_close);
	return 1;
}
