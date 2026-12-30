package.cpath = ''
local clipboard = require("aegisub.clipboard")
local host_module = require("neutral_host")
assert(_G.clipboard == nil and require('clipboard') == clipboard and _G.clipboard == clipboard)
_G.clipboard = nil
assert(include('clipboard.lua') == clipboard and _G.clipboard == clipboard)
assert(not pcall(include, 'missing/clipboard.lua'))
assert(not pcall(clipboard.set) and not pcall(clipboard.set, false) and not pcall(clipboard.set, 'a', 'b'))
local seed = clipboard.get('ignored')
assert(clipboard.set('reject clipboard write') == false and clipboard.get() == seed)
local ok, err = pcall(clipboard.set, 'throw clipboard error')
assert(not ok and err:find('clipboard service failure', 1, true) and clipboard.get() == seed)
assert(clipboard.set('') and clipboard.get() == nil)
assert(clipboard.set('a\0b') and clipboard.get() == 'a')
assert(clipboard.set(seed))
local legacy = aegisub.__init_clipboard()
assert(require('aegisub.ffi').string(legacy.get()) == seed)
for _, name in ipairs{'unicode', 'lfs', 're'} do
    local module = require('aegisub.' .. name)
    assert(require(name) == module and _G[name] == module)
    _G[name] = nil
    assert(include(name .. '.lua') == module and _G[name] == module)
end
assert(unicode.len('字😀') == 2 and re.find('字', '.')[1].last == 3 and lfs.currentdir())
assert(select('#', include('utils.lua')) == 0)
local helpers = require 'aegisub.util'
assert(util == helpers and table.copy == helpers.copy and copy_line == helpers.copy and table.copy_deep == helpers.deep_copy)
for _, name in ipairs{'ass_color', 'ass_alpha', 'ass_style_color', 'extract_color', 'alpha_from_style',
                      'color_from_style', 'HSV_to_RGB', 'HSL_to_RGB', 'clamp', 'interpolate', 'interpolate_color', 'interpolate_alpha'} do
    assert(_G[name] == helpers[name])
end
assert(string.headtail == helpers.headtail and string.trim == helpers.trim and string.words == helpers.words)
assert(select('#', include('karaskel.lua')) == 0)
assert(debug.getinfo(karaskel.collect_head, 'S').source == 'aegisub-builtin://karaskel-auto4.lua')
local original = karaskel
karaskel.preproc_line = nil
include('karaskel.lua')
assert(karaskel == original and type(karaskel.preproc_line) == 'function')
assert(not package.loaded.moonscript)

script_name = aegisub.gettext("scope")
script_version = "1"

aegisub.register_macro("Services/Read own scope", "Per-window runtime services", function(subs, selected)
    local previous = clipboard.get()
    local translated = aegisub.gettext("run")
    assert(clipboard.set(host_module.identity .. ":" .. translated))
    local line = subs[selected[1]]
    line.text = table.concat({script_name, host_module.identity, previous, translated, clipboard.get()}, "|")
    subs[selected[1]] = line
    return selected, selected[1]
end)
