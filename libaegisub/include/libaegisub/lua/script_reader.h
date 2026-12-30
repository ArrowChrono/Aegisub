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

#include <libaegisub/fs_fwd.h>

#include <vector>
#include <functional>
#include <string_view>

struct lua_State;

namespace agi { namespace lua {
using ScriptSourceObserver = std::function<void(fs::path const&, std::string_view)>;
void SetScriptSourceObserver(lua_State *L, ScriptSourceObserver observer);
/// Load the entry point in a fresh state, before any user code has run.
/// Only this path can reuse a cached translation from the built-in compiler.
bool LoadMainFile(lua_State *L, agi::fs::path const& filename);
/// Load a Lua or Moonscript file at the given path
bool LoadFile(lua_State *L, agi::fs::path const& filename);
/// Compile a missing disk candidate at the configured standard library location.
/// Returns false for a miss. A compilation error is terminal.
bool LoadBuiltin(lua_State *L, fs::path const& candidate);
/// Include builtin_root in include_path at the desired search position, even
/// when it does not exist. An empty root leaves disk-only loading enabled.
bool Install(lua_State *L, std::vector<fs::path> const& include_path, fs::path const& builtin_root = {});
} }
