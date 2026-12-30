-- Run in fresh aegisub-lua processes, with and without the distribution tree.
package.path = 'include/?.lua;include/?/init.lua;'
package.cpath = ''
local function returns(n, ...)
  assert(select('#', ...) == n, 'expected ' .. n .. ' results, got ' .. select('#', ...))
  return ...
end
local function fails(message, fn, ...)
  local ok, err = pcall(fn, ...)
  assert(not ok and type(err) == 'string' and err:find(message, 1, true), tostring(err))
end
local function module(name)
  local value = require('aegisub.' .. name)
  assert(_G[name] == nil and require(name) == value and _G[name] == value)
  return value
end

local u = module 'unicode'
assert(u.charwidth('', 9) == 1 and u.charwidth('字', -3) == 3 and u.charwidth('字', 2) == 2)
assert(u.charwidth('a', nil) == 1 and u.len('') == 0)
assert(u.len('字😀é') == 4 and u.codepoint('😀') == 0x1f600)
assert(not pcall(u.codepoint, '') and not pcall(u.codepoint, '\240\159'))
assert(u.to_upper_case('ß\0x') == 'SS' and u.to_lower_case('Ä') == 'ä' and u.to_fold_case('ẞ') == 'ss')
local chars = u.chars('字\0\240\159')
collectgarbage()
for i, expected in ipairs{'字', '\0', '\240\159'} do
  local c, index = returns(2, chars())
  assert(c == expected and i == index)
end
returns(0, chars())
assert(u.grapheme_len('é👩🏽‍💻\0') == 3)
fails('Argument #1', u.len, 2)

local check = require 'aegisub.argcheck'
local checked = check('Example ?number|string ...')(function(...) return ... end)
local obj = {__class = {__name = 'Example'}}
local a, b, c = returns(3, checked(obj, nil, false))
assert(a == obj and b == nil and c == false and checked(obj, 1) == obj and checked(obj, 'x') == obj)
fails('Argument #2', checked, obj, false)
local probe = assert(loadstring('local ok, err = pcall(...); return ok, err', '@argument-test.lua'))
local ok, location = probe(checked, obj, false)
assert(not ok and location:find('argument-test.lua:1: Argument #2', 1, true), location)
fails('Expected at least 1', checked)
local ffi = require 'ffi'
local buffers = require 'aegisub.ffi'
assert(buffers.string(ffi.cast('char *', nil)) == nil)
assert(buffers.string(ffi.cast('const char *', 'borrowed')) == 'borrowed')
local convert = buffers.err_arg_to_multiple_return
assert(returns(1, convert(function(err) assert(err[0] == nil) return 42 end)()) == 42)
assert(returns(1, convert(function(v, err) assert(err[0] == nil) return v end)(false)) == false)

local impl = require 'aegisub.__lfs_impl'
assert(type(impl.get_mode) == 'cdata')
local fs = module 'lfs'
assert(require('aegisub.__lfs_impl') == impl and type(impl.get_mode) == 'function')
local cwd, err = returns(2, fs.currentdir())
assert(cwd and not err)
local dir = os.tmpname()
os.remove(dir)
assert(returns(1, fs.mkdir(dir)))
local file = dir .. '/字.txt'
assert(returns(1, fs.touch(file)))
local attr = returns(1, fs.attributes(file, 'other'))
assert(attr.mode == 'file' and attr.size == 0 and type(attr.modification) == 'number')
assert(returns(2, fs.attributes(file, 'size')) == 0)
local next_file, state = returns(2, fs.dir(dir))
assert(type(state) == 'table' and state.__class.__name == 'dir_iter' and type(state.iter) == 'cdata')
assert(next_file(state) == '字.txt' and returns(1, state:next()) == nil)
-- The published wrapper also wraps dir_close as an error-out function.
fails('wrong number of arguments', state.close, state)
local _, early = fs.dir(dir)
fails('wrong number of arguments', early.close, early)
assert(early:next() == '字.txt')
early, state = nil, nil
fs.dir(dir)
collectgarbage()
fails('cannot open', fs.dir, file)
assert(fs.chdir(dir) and fs.chdir(cwd))
assert(fs.rmdir(file) and fs.rmdir(dir))
local missing, reason = returns(2, fs.attributes(file, 'mode'))
assert(missing == nil and reason == nil)
local changed, why = returns(2, fs.chdir(dir))
assert(changed == nil and type(why) == 'string')
fails('cannot open', fs.dir, dir)

local re = module 're'
assert(type(re.ICASE) == 'cdata' and ffi.string(re.ICASE.name) == 'ICASE' and type(re.ICASE.value) == 'number')
local pattern = re.compile('(a)(b)', re.ICASE, re.MOD_S)
assert(type(pattern) == 'table' and pattern.__class.__name == 'RegEx' and type(pattern._regex) == 'cdata')
assert(pattern:find('字Ab')[1].first == 4 and pattern:match('abAB', 3)[3].last == 4)
assert(re.match('abc', '^')[1].last == 0 and returns(1, re.find('a', 'b')) == nil)
local find = pattern:gfind('Ab')
local match = pattern:gmatch('Ab')
pattern = nil
collectgarbage()
assert(returns(3, find()) == 'Ab' and match().str == 'Ab' and match().str == 'A' and match().str == 'b')
returns(0, find())
returns(0, match())
assert(re.gmatch('a', 'a')().str == 'a' and re.gfind('a', 'a')() == 'a')
assert(table.concat(re.split('a,,', ','), '|') == 'a||')
assert(re.compile(','):split('a,b,c', false, 1)[2] == 'b,c')
assert(re.gsplit(',a', ',', true)() == 'a' and re.compile(','):gsplit('a,b')() == 'a')
assert(re.sub('aA', 'a', 'z', 1, re.ICASE) == 'zA')
assert(re.match('A', 'a') == nil and re.match('A', 'a', re.ICASE)[1].str == 'A')
assert(re.match('A', 'a') == nil and re.sub('A', 'a', 'b', re.ICASE) == 'b')
local pending = re.gfind('aA', 'a', re.ICASE)
assert(pending() == 'a')
for i = 1, 128 do assert(re.match('x' .. i, 'x' .. i)) end
collectgarbage()
assert(pending() == 'A')
assert(re.compile('a')._regex ~= re.compile('a')._regex)
local calls = {}
assert(re.compile('(a)(b)'):sub('ab', function(s, first, last)
  assert(first == last and re.find(s, '.')[1].str == s)
  calls[#calls + 1] = first
  return s:upper()
end) == 'AB' and table.concat(calls) == '12')
fails('callback', re.sub, 'a', '.', function() error('callback') end)
fails('Flags must follow', re.sub, 'a', '.', re.ICASE, 'z')
fails('UTF-8', re.match, '\255', 'x')
assert(not pcall(re.compile, '('))

local util = require 'aegisub.util'
assert(util.trim(' hi ') == 'hi' and util.words('a b')() == 'a')
local recursive = {}
recursive.self = recursive
assert(util.deep_copy(recursive).self == recursive)
assert(util.HSL_to_RGB(0, 1, .5) == 255 and util.HSV_to_RGB(0, 1, 1) == 255)
assert(require('utils-auto4') == true and table.copy == util.copy and string.trim == util.trim)
assert(not pcall(require, 'aegisub.clipboard')) -- no Core services in this host
if arg[1] == 'isolated' then
  assert(not package.loaded.moonscript)
  local moon = require 'moonscript'
  assert(debug.getinfo(moon.loadstring, 'S').source == 'aegisub-builtin://moonscript.lua')
  local chunk = assert(moon.loadstring('double = (x) -> x * 2\ndouble 21', 'example.moon'))
  assert(chunk() == 42 and require('moonscript.line_tables')['example.moon'])
  local invalid, message = moon.loadstring('x = )', 'invalid.moon')
  assert(invalid == nil and message:find('Failed to parse', 1, true))
end
print('Automation standard library passed', debug.getinfo(check, 'S').source, debug.getinfo(util.trim, 'S').source)
