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

#include "libaegisub/lua/script_reader.h"

#include "libaegisub/file_mapping.h"
#include "libaegisub/log.h"
#include "libaegisub/path.h"
#include "libaegisub/lua/utils.h"
#include "libaegisub/split.h"
#include "libaegisub/string_utils.h"

#include "automation_scripts.h"

#include <lauxlib.h>
#include <algorithm>
#include <list>
#include <memory>
#include <mutex>
#include <span>

namespace agi { namespace lua {
namespace {
constexpr char builtin_moon_key[] = "aegisub.builtin_moon";
constexpr char builtin_root_key[] = "aegisub.builtin_root";
struct BuiltinScript {
	std::string_view name;
	std::span<const unsigned char> source;
	std::span<const unsigned char> chunk = source;
};
constexpr BuiltinScript scripts[] = {
	{.name = "aegisub/argcheck.lua", .source = automation_argcheck},
	{.name = "aegisub/ffi.lua", .source = automation_ffi},
	{.name = "aegisub/clipboard.lua", .source = automation_clipboard},
	{.name = "clipboard.lua", .source = automation_alias_clipboard},
	{.name = "aegisub/unicode.lua", .source = automation_unicode},
	{.name = "unicode.lua", .source = automation_alias_unicode},
	{.name = "aegisub/lfs.lua", .source = automation_lfs},
	{.name = "lfs.lua", .source = automation_alias_lfs},
	{.name = "aegisub/re.lua", .source = automation_re},
	{.name = "re.lua", .source = automation_alias_re},
	{.name = "aegisub/util.lua", .source = automation_util},
	{.name = "utils.lua", .source = automation_utils},
	{.name = "utils-auto4.lua", .source = automation_utils_auto4},
	{.name = "karaskel.lua", .source = automation_karaskel},
	{.name = "karaskel-auto4.lua", .source = automation_karaskel_auto4},
	{.name = "moonscript.lua", .source = automation_moonscript, .chunk = automation_moonscript_chunk},
};

constexpr char source_observer_key[] = "aegisub.script_source_observer";
constexpr char source_observer_metatable[] = "aegisub.script_source_observer.metatable";

int destroy_source_observer(lua_State *L) {
	static_cast<ScriptSourceObserver *>(lua_touserdata(L, 1))->~ScriptSourceObserver();
	return 0;
}

void notify_source_observer(lua_State *L, fs::path const& filename, std::string_view source) {
	lua_getfield(L, LUA_REGISTRYINDEX, source_observer_key);
	auto *observer = lua_isuserdata(L, -1) ? static_cast<ScriptSourceObserver *>(lua_touserdata(L, -1)) : nullptr;
	lua_pop(L, 1);
	if (observer)
		(*observer)(filename, source);
}
}

void SetScriptSourceObserver(lua_State *L, ScriptSourceObserver observer) {
	if (observer) {
		auto *storage = static_cast<ScriptSourceObserver *>(lua_newuserdata(L, sizeof(ScriptSourceObserver)));
		new (storage) ScriptSourceObserver(std::move(observer));
		if (luaL_newmetatable(L, source_observer_metatable)) {
			lua_pushcfunction(L, destroy_source_observer);
			lua_setfield(L, -2, "__gc");
		}
		lua_setmetatable(L, -2);
	}
	else
		lua_pushnil(L);
	lua_setfield(L, LUA_REGISTRYINDEX, source_observer_key);
}

bool LoadBuiltin(lua_State *L, fs::path const& candidate) {
	lua_getfield(L, LUA_REGISTRYINDEX, builtin_root_key);
	auto root = fs::PathFromString(get_string(L, -1));
	lua_pop(L, 1);
	if (root.empty() || candidate.empty()) return false;

	auto path = root.is_absolute() && candidate.is_relative() ? std::filesystem::absolute(candidate) : candidate;
	auto name = fs::PathToGenericString(path.lexically_relative(root));
	for (auto const& script : scripts) {
		if (script.name != name) continue;
		auto uri = "aegisub-builtin://" + name;
		if (luaL_loadbuffer(L, reinterpret_cast<char const *>(script.chunk.data()), script.chunk.size(), uri.c_str()))
			throw error_tag();
		std::string_view source(reinterpret_cast<char const *>(script.source.data()), script.source.size());
		notify_source_observer(L, fs::PathFromString(uri), source);
		return true;
	}
	return false;
}

	static bool ensure_moonscript_loader(lua_State *L) {
		lua_getfield(L, LUA_REGISTRYINDEX, "moonscript");
		if (lua_isfunction(L, -1))
			return true;

		lua_pop(L, 1);
		luaL_loadstring(L, "return require('moonscript').loadstring");
		if (lua_pcall(L, 0, 1, 0))
			return false; // leave error message
		lua_pushvalue(L, -1);
		lua_setfield(L, LUA_REGISTRYINDEX, "moonscript");
		return true;
	}

namespace {
	// A dump retains its chunk name. Key it by both path and exact input, and
	// keep Lua objects (including the mutable line table) local to each state.
	struct MoonChunk {
		std::string filename;
		std::string source;
		std::string bytecode;
		std::vector<std::pair<int, int>> lines;

		[[nodiscard]] size_t size() const {
			return filename.capacity() + source.capacity() + bytecode.capacity() + (lines.capacity() * sizeof(lines.front()));
		}
	};

	class MoonCache {
		std::mutex mutex;
		std::list<std::shared_ptr<const MoonChunk>> entries;
		size_t bytes = 0;

	public:
		static constexpr size_t max_bytes = 8 * 1024 * 1024;

		std::shared_ptr<const MoonChunk> Find(std::string const& filename, std::string_view source) {
			std::scoped_lock lock(mutex);
			auto it = std::ranges::find_if(entries, [&](auto const& entry) {
				return entry->filename == filename && entry->source == source;
			});
			if (it == entries.end()) {
				return {};
			}
			entries.splice(entries.begin(), entries, it);
			return entries.front();
		}

		void Store(std::shared_ptr<const MoonChunk> entry) {
			if (entry->size() > max_bytes) {
				return;
			}
			std::scoped_lock lock(mutex);
			auto old = std::ranges::find(entries, entry->filename, &MoonChunk::filename);
			if (old != entries.end()) {
				bytes -= (*old)->size();
				entries.erase(old);
			}
			entries.push_front(std::move(entry));
			bytes += entries.front()->size();
			while (bytes > max_bytes || entries.size() > 32) {
				bytes -= entries.back()->size();
				entries.pop_back();
			}
		}
	};

	void PushMoonLineTables(lua_State *L) {
		lua_getfield(L, LUA_REGISTRYINDEX, "_LOADED");
		lua_getfield(L, -1, "moonscript.line_tables");
		lua_remove(L, -2);
	}

	bool LoadMoonChunk(lua_State *L, MoonChunk const& chunk) {
		if (luaL_loadbufferx(L, chunk.bytecode.data(), chunk.bytecode.size(), chunk.filename.c_str(), "b") != 0) {
			return false;
		}
		PushMoonLineTables(L);
		lua_newtable(L);
		for (auto const& [line, offset] : chunk.lines) {
			lua_pushinteger(L, offset);
			lua_rawseti(L, -2, line);
		}
		lua_setfield(L, -2, chunk.filename.c_str());
		lua_pop(L, 1);
		return true;
	}

	void StoreMoonChunk(lua_State *L, MoonCache& cache, std::string const& filename, std::string_view source) {
		auto entry = std::make_shared<MoonChunk>();
		auto const top = lua_gettop(L);
		auto write = [](lua_State *, void const *data, size_t len, void *output) {
			auto& bytes = *static_cast<std::string *>(output);
			if (len > MoonCache::max_bytes - bytes.size()) {
				return 1;
			}
			bytes.append(static_cast<char const *>(data), len);
			return 0;
		};
		if (lua_dump(L, write, &entry->bytecode) != 0) {
			// A size-limited writer may stop before the end of a valid chunk.
			lua_settop(L, top);
			return;
		}
		entry->filename = filename;
		entry->source = source;
		PushMoonLineTables(L);
		lua_getfield(L, -1, filename.c_str());
		lua_pushnil(L);
		while (lua_next(L, -2) != 0) {
			entry->lines.emplace_back(static_cast<int>(lua_tointeger(L, -2)), static_cast<int>(lua_tointeger(L, -1)));
			if (entry->size() > MoonCache::max_bytes) {
				lua_settop(L, top);
				return;
			}
			lua_pop(L, 1);
		}
		lua_pop(L, 2);
		cache.Store(std::move(entry));
	}

	bool load_file(lua_State *L, agi::fs::path const& raw_filename, bool main_script) {
		auto filename = raw_filename;
		try {
			filename = agi::fs::Canonicalize(raw_filename);
		}
		catch (agi::fs::FileSystemUnknownError const& e) {
			LOG_E("auto4/lua") << "Error canonicalizing path: " << e.GetMessage();
		}

		agi::read_file_mapping file(filename);
		auto buff = file.read();
		size_t size = static_cast<size_t>(file.size());

		// Discard the BOM if present
		if (size >= 3 && buff[0] == -17 && buff[1] == -69 && buff[2] == -65) {
			buff += 3;
			size -= 3;
		}

		auto const filename_utf8 = agi::fs::PathToString(filename);
		if (!agi::fs::HasExtension(filename, "moon")) {
			if (luaL_loadbuffer(L, buff, size, filename_utf8.c_str()) != 0)
				return false;
			notify_source_observer(L, filename, {buff, size});
			return true;
		}

		if (!ensure_moonscript_loader(L))
			return false;

		// Save the text we'll be loading for the line number rewriting in the
		// error handling
		lua_pushlstring(L, buff, size);
		// Use the exact input retained in the registry even if the mapped file changes.
		std::string_view const source(lua_tostring(L, -1), size);
		lua_pushvalue(L, -1);
		lua_setfield(L, LUA_REGISTRYINDEX, ("raw moonscript: " + filename_utf8).c_str());

		// Resolve require first on every new state so disk overrides still win.
		// Includes can run after user code has changed the compiler or its dependencies.
		static MoonCache cache;
		lua_getfield(L, LUA_REGISTRYINDEX, builtin_moon_key);
		bool const cacheable = main_script && size <= MoonCache::max_bytes && lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (cacheable) {
			if (auto entry = cache.Find(filename_utf8, source)) {
				lua_pop(L, 2); // loadstring and source
				if (!LoadMoonChunk(L, *entry)) {
					return false;
				}
				notify_source_observer(L, filename, source);
				return true;
			}
		}

		push_value(L, filename);
		if (lua_pcall(L, 2, 2, 0))
			return false; // Leaves error message on stack

		// loadstring returns nil, error on error or a function on success
		if (lua_isnil(L, -2)) {
			lua_remove(L, -2);
			return false;
		}

		lua_pop(L, 1); // Remove the extra nil for the stackchecker
		if (cacheable) {
			StoreMoonChunk(L, cache, filename_utf8, source);
		}
		notify_source_observer(L, filename, cacheable ? source : std::string_view(buff, size));
		return true;
	}

}

	bool LoadMainFile(lua_State *L, fs::path const& filename) {
		return load_file(L, filename, true);
	}

	bool LoadFile(lua_State *L, fs::path const& filename) {
		return load_file(L, filename, false);
	}

	static int module_loader(lua_State *L) {
		int pretop = lua_gettop(L);
		bool builtin = false;
		std::string module(check_string(L, -1));
		agi::util::strings::replace_all_inplace(module, ".", LUA_DIRSEP);

		// Get the lua package include path (which the user may have modified)
		lua_getglobal(L, "package");
		lua_getfield(L, -1, "path");
		std::string package_paths(check_string(L, -1));
		lua_pop(L, 2);

		for (auto tok : agi::Split(package_paths, ';')) {
			std::string filename = agi::util::strings::replace_all_copy(agi::str(tok), "?", module);

			// If there's a .moon file at that path, load it instead of the
			// .lua file
			agi::fs::path path = agi::fs::PathFromString(filename);
			if (agi::fs::HasExtension(path, "lua")) {
				agi::fs::path moonpath = path;
				moonpath.replace_extension("moon");
				if (agi::fs::FileExists(moonpath))
					path = moonpath;
			}

			if (!agi::fs::FileExists(path)) {
				if (LoadBuiltin(L, path)) {
					builtin = true;
					break;
				}
				continue;
			}

			try {
				auto const path_utf8 = agi::fs::PathToString(path);
				if (!LoadFile(L, path))
					return error(L, "Error loading Lua module \"%s\":\n%s", path_utf8.c_str(), check_string(L, -1).c_str());
				break;
			}
			catch (agi::fs::FileNotFound const&) {
				// Not an error so swallow and continue on
			}
			catch (agi::fs::NotAFile const&) {
				// Not an error so swallow and continue on
			}
			catch (agi::Exception const& e) {
				auto const path_utf8 = agi::fs::PathToString(path);
				return error(L, "Error loading Lua module \"%s\":\n%s", path_utf8.c_str(), e.GetMessage().c_str());
			}
		}

		// A disk compiler may delegate to the built-in loader. Only the first
		// resolution belongs to the entry point's require('moonscript').
		if (module == "moonscript" && lua_gettop(L) > pretop) {
			lua_getfield(L, LUA_REGISTRYINDEX, builtin_moon_key);
			if (lua_isnil(L, -1)) {
				lua_pushboolean(L, builtin);
				lua_setfield(L, LUA_REGISTRYINDEX, builtin_moon_key);
			}
			lua_pop(L, 1);
		}
		return lua_gettop(L) - pretop;
	}

#ifdef _WIN32
	static void prepend_runtime_cpath(lua_State *L) {
		agi::Path path;

		lua_getglobal(L, "package");
		lua_getfield(L, -1, "cpath");
		std::string cpath = check_string(L, -1);
		lua_pop(L, 1);

		std::string runtime_cpath;
		for (auto const* token : { "?user/runtimes", "?data/runtimes" }) {
			auto runtime_dir = agi::fs::PathToString(path.Decode(token));
			if (runtime_dir.empty())
				continue;
			runtime_cpath += runtime_dir;
			runtime_cpath += "/?.dll;";
		}

		push_value(L, runtime_cpath + cpath);
		lua_setfield(L, -2, "cpath");
		lua_pop(L, 1);
	}

	static bool install_ffi_load_wrapper(lua_State *L) {
		static char const* wrapper = R"lua(
local ffi = require('ffi')
if not rawget(ffi, '__aegisub_original_load') then
  local function has_explicit_path(name)
    return name:find('[\\/]') ~= nil or name:match('^%a:')
  end

  local function is_file(path)
    local lfs = rawget(ffi, '__aegisub_lfs')
    if lfs == nil then
      local ok, loaded = pcall(require, 'lfs')
      lfs = ok and loaded or false
      rawset(ffi, '__aegisub_lfs', lfs)
    end
    return lfs and lfs.attributes(path, 'mode') == 'file'
  end

  local function resolve_library(name)
    if type(name) ~= 'string' or name == '' or has_explicit_path(name) then
      return name
    end

    local candidates = { name }
    if name:lower():sub(-4) == '.dll' then
      candidates = { name:sub(1, -5), name }
    end

    local cpath = package.cpath
    if type(cpath) ~= 'string' then
      return name
    end

    for _, candidate in ipairs(candidates) do
      for template in cpath:gmatch('[^;]+') do
        if template:find('?', 1, true) then
          local path = template:gsub('%?', candidate, 1)
          if is_file(path) then
            return path
          end
        end
      end
    end

    return name
  end

  rawset(ffi, '__aegisub_original_load', ffi.load)
  ffi.load = function(name, global)
    return rawget(ffi, '__aegisub_original_load')(resolve_library(name), global)
  end
end
)lua";

		return luaL_dostring(L, wrapper) == 0;
	}
#endif

	bool Install(lua_State *L, std::vector<fs::path> const& include_path, fs::path const& builtin_root) {
		push_value(L, builtin_root);
		lua_setfield(L, LUA_REGISTRYINDEX, builtin_root_key);

		// set the module load path to include_path
		lua_getglobal(L, "package");
		push_value(L, "path");

		push_value(L, "");
		for (auto const& path : include_path) {
			auto utf8 = agi::fs::PathToString(path);
			lua_pushfstring(L, "%s/?.lua;%s/?/init.lua;", utf8.c_str(), utf8.c_str());
			lua_concat(L, 2);
		}

#ifndef _WIN32
		// No point in checking any of the default locations on Windows since
		// there won't be anything there
		push_value(L, "path");
		lua_gettable(L, -4);
		lua_concat(L, 2);
#endif

		lua_settable(L, -3);

#ifdef _WIN32
		prepend_runtime_cpath(L);
#endif

		// Replace the default lua module loader with our unicode compatible one
		lua_getfield(L, -1, "loaders");
		push_value(L, exception_wrapper<module_loader>);
		lua_rawseti(L, -2, 2);
		lua_pop(L, 2); // loaders, package

#ifdef _WIN32
		if (!install_ffi_load_wrapper(L))
			return false;
#endif

		return true;
	}
} }
