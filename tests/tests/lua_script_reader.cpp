#include <libaegisub/fs.h>
#include <libaegisub/lua/modules.h>
#include <libaegisub/lua/script_reader.h>
#include <libaegisub/path.h>

#include <gtest/gtest.h>

#include "../../vendor/luajit/src/lua.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {
struct LuaStateCloser {
	void operator()(lua_State *L) const {
		if (L)
			lua_close(L);
	}
};

using LuaStatePtr = std::unique_ptr<lua_State, LuaStateCloser>;

LuaStatePtr CreateLuaState() {
	LuaStatePtr state(luaL_newstate());
	if (!state)
		return state;

	agi::lua::preload_modules(state.get());
	std::vector<agi::fs::path> include_path{
		std::filesystem::path(AEGISUB_PROJECT_SOURCE_DIR) / "automation" / "include"
	};
	if (!agi::lua::Install(state.get(), include_path, include_path.front()))
		return LuaStatePtr();

	return state;
}

std::string GetPackageField(lua_State *L, char const* field) {
	lua_getglobal(L, "package");
	lua_getfield(L, -1, field);
	size_t len = 0;
	char const* value = lua_tolstring(L, -1, &len);
	std::string result(value ? value : "", len);
	lua_pop(L, 2);
	return result;
}

void SetPackageField(lua_State *L, char const* field, std::string const& value) {
	lua_getglobal(L, "package");
	lua_pushlstring(L, value.c_str(), value.size());
	lua_setfield(L, -2, field);
	lua_pop(L, 1);
}

std::pair<std::string, bool> CallFfiLoad(lua_State *L, std::string const& name, bool global) {
	lua_settop(L, 0);
	lua_pushlstring(L, name.c_str(), name.size());
	lua_setglobal(L, "__test_name");
	lua_pushboolean(L, global);
	lua_setglobal(L, "__test_global");

	auto status = luaL_dostring(L, R"lua(
local ffi = require('ffi')
ffi.__aegisub_original_load = function(resolved_name, resolved_global)
  return resolved_name, resolved_global
end
return ffi.load(__test_name, __test_global)
)lua");
	EXPECT_EQ(0, status) << (lua_isstring(L, -1) ? lua_tostring(L, -1) : "luaL_dostring failed");
	if (status != 0)
		return {};

	size_t len = 0;
	char const* resolved_name = lua_tolstring(L, -2, &len);
	bool resolved_global = !!lua_toboolean(L, -1);
	std::string result(resolved_name ? resolved_name : "", len);
	lua_settop(L, 0);
	return { result, resolved_global };
}

struct TempDirectory {
	std::filesystem::path path;

	TempDirectory() {
		auto unique = std::to_string(
			static_cast<long long>(std::chrono::steady_clock::now().time_since_epoch().count()));
		path = std::filesystem::temp_directory_path()
			/ std::filesystem::path("aegisub-lua-script-reader-test-" + unique);
		std::filesystem::create_directories(path);
	}

	~TempDirectory() {
		std::error_code ec;
		std::filesystem::remove_all(path, ec);
	}
};

void TouchFile(std::filesystem::path const& path) {
	std::filesystem::create_directories(path.parent_path());
	std::ofstream file(path, std::ios::binary);
	file << "x";
}
}

TEST(lua_script_reader, standard_modules_follow_the_live_search_path) {
	TempDirectory temp;
	auto root = temp.path / agi::fs::PathFromString("標準");
	auto user = temp.path / "user";
	std::filesystem::create_directories(user / "aegisub");
	auto file = user / "aegisub" / "argcheck.lua";
	std::ofstream(file) << "return 'user'";
	for (bool user_first : {true, false}) {
		LuaStatePtr state(luaL_newstate());
		auto *L = state.get();
		ASSERT_TRUE(L);
		agi::lua::preload_modules(L);
		std::vector<agi::fs::path> paths = {root, root};
		paths.insert(user_first ? paths.begin() : paths.end(), user);
		ASSERT_TRUE(agi::lua::Install(L, paths, root));
		std::string uri, source;
		agi::lua::SetScriptSourceObserver(L, [&](auto const& path, auto text) {
			uri = agi::fs::PathToString(path);
			source = text;
		});
		ASSERT_EQ(0, luaL_dostring(L, "return require 'aegisub.argcheck'")) << lua_tostring(L, -1);
		if (user_first) {
			EXPECT_STREQ("user", lua_tostring(L, -1));
			EXPECT_EQ(agi::fs::Canonicalize(file), agi::fs::PathFromString(uri));
		}
		else {
			EXPECT_TRUE(lua_isfunction(L, -1));
			EXPECT_EQ("aegisub-builtin://aegisub/argcheck.lua", uri);
			EXPECT_NE(std::string::npos, source.find("Expected "));
		}
		ASSERT_EQ(0, luaL_dostring(L, R"lua(
local old = require 'aegisub.argcheck'
package.path, package.cpath = '', ''
assert(require('aegisub.argcheck') == old)
package.loaded['aegisub.argcheck'] = nil
assert(not pcall(require, 'aegisub.argcheck'))
package.preload['aegisub.argcheck'] = function() return 'preloaded' end
assert(require('aegisub.argcheck') == 'preloaded')
)lua")) << lua_tostring(L, -1);
	}
}

TEST(lua_script_reader, moonscript_debug_info_matches_the_observed_compiler_source) {
	std::string source;
	auto state = CreateLuaState();
	ASSERT_TRUE(state);
	auto *L = state.get();
	agi::lua::SetScriptSourceObserver(L, [&](auto const& path, auto text) {
		if (agi::fs::PathToString(path) == "aegisub-builtin://moonscript.lua")
			source = text;
	});
	ASSERT_EQ(0, luaL_dostring(L, R"lua(
local info = debug.getinfo(require('moonscript').loadstring, 'S')
assert(info.source == 'aegisub-builtin://moonscript.lua')
return info.linedefined
)lua")) << lua_tostring(L, -1);
	ASSERT_FALSE(source.empty());
	auto line = lua_tointeger(L, -1);
	ASSERT_GT(line, 0);
	std::istringstream lines(source);
	std::string definition;
	for (lua_Integer i = 0; i < line; ++i)
		ASSERT_TRUE(std::getline(lines, definition));
	EXPECT_NE(std::string::npos, definition.find("loadstring = function"));
}

TEST(lua_script_reader, moon_main_reload_keeps_line_maps_and_respects_source_and_compiler_changes) {
	TempDirectory temp;
	auto script = temp.path / "main.moon";
	auto const filename = agi::fs::PathToString(agi::fs::Canonicalize(temp.path) / "main.moon");
	auto load = [&](int expected, bool compiled) {
		SCOPED_TRACE(expected);
		auto state = CreateLuaState();
		ASSERT_TRUE(state);
		auto *L = state.get();
		auto root = temp.path / "builtin";
		ASSERT_TRUE(agi::lua::Install(L, {temp.path, root}, root));
		lua_pushstring(L, agi::fs::PathToString(root).c_str());
		lua_setglobal(L, "builtin_path");
		ASSERT_EQ(0, luaL_dostring(L, R"lua(
compiled = false
debug.sethook(function()
  local moon = package.loaded.moonscript
  if type(moon) == 'table' and debug.getinfo(2, 'f').func == moon.loadstring then compiled = true end
end, 'c')
)lua"));
		ASSERT_TRUE(agi::lua::LoadMainFile(L, script)) << lua_tostring(L, -1);
		lua_sethook(L, nullptr, 0, 0);
		lua_getglobal(L, "compiled");
		EXPECT_EQ(compiled, lua_toboolean(L, -1) != 0);
		lua_pop(L, 1);
		ASSERT_EQ(0, lua_pcall(L, 0, 1, 0)) << lua_tostring(L, -1);
		EXPECT_EQ(expected, lua_tointeger(L, -1));
		lua_pushstring(L, filename.c_str());
		lua_setglobal(L, "filename");
		ASSERT_EQ(0, luaL_dostring(L, R"lua(
local lines = require('moonscript.line_tables')[filename]
assert(lines[2] == 33)
lines[2] = -1
)lua")) << lua_tostring(L, -1);
	};

	std::ofstream(script, std::ios::binary) << "export count = (count or 0) + 1\ncount + 41";
	load(42, true);
	load(42, false);
	std::ofstream(script, std::ios::binary) << "export count = (count or 0) + 1\ncount + 42";
	load(43, true);

	std::ofstream(temp.path / "moonscript.lua") << R"lua(
local path = package.path
package.path = builtin_path .. '/?.lua'
local builtin = assert(package.loaders[2]('moonscript'))()
package.path = path
return {loadstring = function(_, name) return builtin.loadstring('export count = (count or 0) + 1\n99', name) end}
)lua";
	load(99, true);
	std::filesystem::remove(temp.path / "moonscript.lua");
	load(43, false);
}

TEST(lua_script_reader, disk_errors_are_terminal_at_the_standard_location) {
	TempDirectory temp;
	auto root = temp.path;
	std::filesystem::create_directories(root / "aegisub");
	for (auto const *source : {"error('broken override')", "return )"}) {
		std::ofstream(root / "aegisub" / "argcheck.lua") << source;
		auto state = CreateLuaState();
		ASSERT_TRUE(state);
		auto *L = state.get();
		ASSERT_TRUE(agi::lua::Install(L, {root}, root));
		ASSERT_NE(0, luaL_dostring(L, "require 'aegisub.argcheck'"));
		std::string error = lua_tostring(L, -1);
		EXPECT_NE(std::string::npos, error.find(source[0] == 'e' ? "broken override" : "unexpected symbol")) << error;
	}
}

TEST(lua_script_reader, install_prepends_runtime_directories_to_package_cpath) {
#ifndef _WIN32
	GTEST_SKIP();
#else
	auto state = CreateLuaState();
	ASSERT_TRUE(state);

	agi::Path path;
	auto const expected_prefix =
		(agi::fs::PathToString(path.Decode("?user/runtimes")) + "/?.dll;" +
		 agi::fs::PathToString(path.Decode("?data/runtimes")) + "/?.dll;");

	auto const cpath = GetPackageField(state.get(), "cpath");
	EXPECT_EQ(0u, cpath.rfind(expected_prefix, 0));
#endif
}

TEST(lua_script_reader, ffi_load_resolves_bare_library_names_using_package_cpath) {
#ifndef _WIN32
	GTEST_SKIP();
#else
	auto state = CreateLuaState();
	ASSERT_TRUE(state);

	TempDirectory temp;
	auto root = temp.path / "missing";
	ASSERT_TRUE(agi::lua::Install(state.get(), {root}, root));
	auto library = temp.path / "sample.dll";
	TouchFile(library);

	auto const current_cpath = GetPackageField(state.get(), "cpath");
	SetPackageField(state.get(), "cpath", agi::fs::PathToGenericString(library.parent_path()) + "/?.dll;" + current_cpath);

	auto const [resolved_name, resolved_global] = CallFfiLoad(state.get(), "sample", true);
	EXPECT_EQ(agi::fs::PathToGenericString(library), agi::fs::PathToGenericString(agi::fs::PathFromString(resolved_name)));
	EXPECT_TRUE(resolved_global);

	auto const [resolved_suffixed_name, resolved_suffixed_global] = CallFfiLoad(state.get(), "sample.dll", false);
	EXPECT_EQ(agi::fs::PathToGenericString(library), agi::fs::PathToGenericString(agi::fs::PathFromString(resolved_suffixed_name)));
	EXPECT_FALSE(resolved_suffixed_global);
#endif
}

TEST(lua_script_reader, ffi_load_preserves_explicit_paths) {
#ifndef _WIN32
	GTEST_SKIP();
#else
	auto state = CreateLuaState();
	ASSERT_TRUE(state);

	auto const [resolved_name, resolved_global] = CallFfiLoad(state.get(), "subdir\\sample.dll", true);
	EXPECT_EQ("subdir\\sample.dll", resolved_name);
	EXPECT_TRUE(resolved_global);
#endif
}
