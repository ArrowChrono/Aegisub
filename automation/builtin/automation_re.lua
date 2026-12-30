-- Copyright (c) 2012, Thomas Goyne <plorkyeran@aegisub.org>
--
-- Permission to use, copy, modify, and distribute this software for any
-- purpose with or without fee is hereby granted, provided that the above
-- copyright notice and this permission notice appear in all copies.
--
-- THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
-- WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
-- MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
-- ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
-- WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
-- ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
-- OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

local error, next, select, type = error, next, select, type
local bit = require 'bit'
local ffi = require 'ffi'
local check = require 'aegisub.argcheck'
local native = require 'aegisub.__re_native'

ffi.cdef[[
  typedef struct agi_re_flag {
    const char *name;
    int value;
  } agi_re_flag;
]]
local flag = ffi.typeof 'agi_re_flag'
local impl = require 'aegisub.__re_impl'

-- Preserve the exposed u32regex pointer while keeping ownership with a
-- checked Lua userdata. Its lifetime follows the last reference to the cdata.
local owners = setmetatable({}, {__mode = 'k'})
local function process_flags(...)
  local flags = 0
  for i = 1, select('#', ...) do
    local v = select(i, ...)
    if not ffi.istype(flag, v) then error('Flags must follow all non-flag arguments', 3) end
    flags = bit.bor(flags, v.value)
  end
  return flags
end

local function unpack_args(...)
  for i = 1, select('#', ...) do
    if ffi.istype(flag, (select(i, ...))) then
      return process_flags(select(i, ...)), unpack({...}, 1, i - 1)
    end
  end
  return 0, ...
end

local methods = {}
methods.__index = methods
local RegEx = setmetatable({
  __name = 'RegEx', __base = methods,
  __init = function(self, regex, level) self._regex, self._level = regex, level end,
}, {
  __index = methods,
  __call = function(class, ...)
    local obj = setmetatable({}, methods)
    class.__init(obj, ...)
    return obj
  end,
})
methods.__class = RegEx

function methods:_check_self()
  if self.__class ~= RegEx then
    error('re method called with invalid self. You probably used . when : is needed.', 3)
  end
end

methods.gsplit = check 'RegEx string ?boolean ?number' (function(self, str, skip_empty, limit)
  if not limit or limit <= 0 then limit = #str end
  local start, prev = 0, 1
  return function()
    while str and #str > 0 do
      local first, last
      if limit > 0 then first, last = native.search(owners[self._regex], str, start) end
      if not first or first > #str then
        local tail = str:sub(prev)
        str = nil
        if skip_empty and #tail == 0 then return nil end
        return tail
      end
      local part = str:sub(prev, first - 1)
      prev = last + 1
      start = start >= last and start + 1 or last
      if not skip_empty or #part > 0 then
        limit = limit - 1
        return part
      end
    end
  end
end)

methods.split = check 'RegEx string ?boolean ?number' (function(self, ...)
  local parts = {}
  for part in self:gsplit(...) do parts[#parts + 1] = part end
  return parts
end)

methods.gfind = check 'RegEx string' (function(self, str)
  local start = 0
  return function()
    local first, last = native.search(owners[self._regex], str, start)
    if not first then return end
    start = last > start and last or start + 1
    return str:sub(first, last), first, last
  end
end)

methods.find = check 'RegEx string' (function(self, str)
  local matches = {}
  for text, first, last in self:gfind(str) do
    matches[#matches + 1] = {str = text, first = first, last = last}
  end
  return next(matches) and matches
end)

methods.gmatch = check 'RegEx string ?number' (function(self, str, start)
  start = (start or 1) - 1
  assert(start <= #str)
  local ranges = native.match(owners[self._regex], str, start)
  local i = 1
  return function()
    if not ranges or not ranges[i] then return end
    local first, last = ranges[i] + start, ranges[i + 1] + start
    i = i + 2
    return {str = str:sub(first, last), first = first, last = last}
  end
end)

methods.match = check 'RegEx string ?number' (function(self, str, start)
  local matches = {}
  for value in self:gmatch(str, start) do matches[#matches + 1] = value end
  return next(matches) and matches
end)

-- A callback sees each capture instead of the whole match if groups exist.
local function replace_match(match, fn, str, last, parts)
  if last < match.last then parts[#parts + 1] = str:sub(last, match.first - 1) end
  local value = fn(match.str, match.first, match.last)
  parts[#parts + 1] = type(value) == 'string' and value or match.str
  return match.first, match.last + 1
end

methods.sub = check 'RegEx string string|function ?number' (function(self, str, repl, limit)
  if not limit or limit == 0 then limit = #str + 1 end
  if type(repl) == 'string' then return native.replace(owners[self._regex], str, repl, limit) end
  local parts, pos = {}, 1
  for _ = 1, limit do
    local matches = self:match(str, pos)
    if not matches then break end
    local first
    for i = #matches == 1 and 1 or 2, #matches do
      first, pos = replace_match(matches[i], repl, str, pos, parts)
    end
    if first == pos then
      parts[#parts + 1] = str:sub(pos, pos)
      pos = pos + 1
    end
    if matches[1].first > #str then break end
  end
  return table.concat(parts) .. str:sub(pos)
end)

local function compile(pattern, level, flags, stored_level)
  if pattern == '' then error('Regular expression must not be empty', level + 1) end
  local ok, owner, ptr = pcall(native.compile, pattern, flags)
  if not ok then error(owner, level + 1) end
  local handle = ffi.cast('u32regex *', ptr)
  owners[handle] = owner
  return RegEx(handle, stored_level or level + 1)
end

-- Only shortcut calls share compiled patterns. Keep explicit re.compile objects
-- independent and let active iterators retain their handles after eviction.
local handles, keys, slot = {}, {}, 1
local function invoke(str, pattern, name, flags, ...)
  local key = #pattern <= 4096 and flags .. ':' .. pattern
  local handle = key and handles[key]
  local regex
  if handle then
    regex = RegEx(handle, 4)
  else
    regex = compile(pattern, 3, flags)
    if key then
      if keys[slot] then handles[keys[slot]] = nil end
      keys[slot], handles[key] = key, regex._regex
      slot = slot % 32 + 1
    end
  end
  return regex[name](regex, str, ...)
end

local re = {
  compile = check 'string ...' (function(pattern, ...)
    return compile(pattern, 2, process_flags(...), 2)
  end),
}
for _, name in ipairs{'split', 'gsplit', 'find', 'gfind', 'match', 'gmatch', 'sub'} do
  re[name] = check 'string string ...' (function(str, pattern, ...)
    return invoke(str, pattern, name, unpack_args(...))
  end)
end
local flags, i = impl.get_flags(), 0
while flags[i].name ~= nil do
  re[ffi.string(flags[i].name)] = flags[i]
  i = i + 1
end
return re
