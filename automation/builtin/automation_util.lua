-- Copyright (c) 2005-2010, Niels Martin Hansen, Rodrigo Braz Monteiro
-- Copyright (c) 2013, Thomas Goyne <plorkyeran@aegisub.org>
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

local error, pairs, select, tonumber, type = error, pairs, select, tonumber, type
local format = string.format
local check = require 'aegisub.argcheck'
local util = {}

util.copy = check 'table' (function(tbl)
  local out = {}
  for k, v in pairs(tbl) do out[k] = v end
  return out
end)

util.deep_copy = check 'table' (function(tbl)
  local seen = {}
  local function copy(value)
    -- Repeated references historically point back to the original object.
    if type(value) ~= 'table' or seen[value] then return value end
    seen[value] = true
    local out = {}
    for k, v in pairs(value) do out[k] = copy(v) end
    return out
  end
  return copy(tbl)
end)

local function ass_color(r, g, b) return format('&H%02X%02X%02X&', b, g, r) end
local function ass_alpha(a) return format('&H%02X&', a) end
util.ass_color, util.ass_alpha = ass_color, ass_alpha
function util.ass_style_color(r, g, b, a) return format('&H%02X%02X%02X%02X', a, b, g, r) end

local extract_color = check 'string' (function(s)
  local a, b, g, r = s:match('&H(%x%x)(%x%x)(%x%x)(%x%x)')
  if a then return tonumber(r, 16), tonumber(g, 16), tonumber(b, 16), tonumber(a, 16) end
  b, g, r = s:match('&H(%x%x)(%x%x)(%x%x)&')
  if b then return tonumber(r, 16), tonumber(g, 16), tonumber(b, 16), 0 end
  a = s:match('&H(%x%x)&')
  if a then return 0, 0, 0, tonumber(a, 16) end
  r, g, b, a = s:match('#(%x%x)(%x?%x?)(%x?%x?)(%x?%x?)')
  if r then return tonumber(r, 16), tonumber(g, 16) or 0, tonumber(b, 16) or 0, tonumber(a, 16) or 0 end
end)
util.extract_color = extract_color
util.alpha_from_style = check 'string' (function(s) return ass_alpha(select(4, extract_color(s))) end)
util.color_from_style = check 'string' (function(s)
  local r, g, b = extract_color(s)
  return ass_color(r or 0, g or 0, b or 0)
end)

local function clamp(value, low, high)
  if value < low then return low end
  if value > high then return high end
  return value
end
util.clamp = clamp

function util.HSV_to_RGB(h, s, v)
  if s == 0 then
    local grey = clamp(v * 255, 0, 255)
    return grey, grey, grey
  end
  h = math.abs(h) % 360 / 60
  local sector = math.floor(h)
  local f = h - sector
  local p, q, t = v * (1 - s), v * (1 - f * s), v * (1 - (1 - f) * s)
  v, p, q, t = v * 255, p * 255, q * 255, t * 255
  if sector == 0 then return v, t, p end
  if sector == 1 then return q, v, p end
  if sector == 2 then return p, v, t end
  if sector == 3 then return p, q, v end
  if sector == 4 then return t, p, v end
  if sector == 5 then return v, p, q end
  error('math.floor(H % 360 / 60) should be [0, 6), is ' .. tostring(sector) .. '?')
end

-- HSL conversion contributed by Gundamn.
function util.HSL_to_RGB(h, s, l)
  h, s, l = math.abs(h) % 360 / 360, clamp(s, 0, 1), clamp(l, 0, 1)
  local r, g, b = l, l, l
  if s ~= 0 then
    local q = l < .5 and l * (1 + s) or l + s - l * s
    local p = 2 * l - q
    local function component(t)
      if t < 1/6 then return p + (q - p) * 6 * t end
      if t < 1/2 then return q end
      if t < 2/3 then return p + (q - p) * (2/3 - t) * 6 end
      return p
    end
    r = component(h > 2/3 and h - 2/3 or h + 1/3)
    g = component(h)
    b = component(h < 1/3 and h + 2/3 or h - 1/3)
  end
  return math.floor(r * 255 + .5), math.floor(g * 255 + .5), math.floor(b * 255 + .5)
end

function util.trim(s) return s:gsub('^%s*(.-)%s*$', '%1') end
local function headtail(s)
  local start, _, head, tail = s:find('(.-)%s+(.*)')
  if start then return head, tail end
  return s, ''
end
util.headtail = headtail
function util.words(s)
  return function()
    if s == '' then return end
    local head, tail = headtail(s)
    s = tail
    return head
  end
end

local function interpolate(p, first, last)
  if p <= 0 then return first end
  if p >= 1 then return last end
  return p * (last - first) + first
end
util.interpolate = interpolate
function util.interpolate_color(p, first, last)
  local r, g, b = extract_color(first)
  local rr, gg, bb = extract_color(last)
  return ass_color(interpolate(p, r, rr), interpolate(p, g, gg), interpolate(p, b, bb))
end
function util.interpolate_alpha(p, first, last)
  return ass_alpha(interpolate(p, select(4, extract_color(first)), select(4, extract_color(last))))
end

-- Authoring rounds once. The legacy string interpolators above truncate.
local function check_progress(p)
  if not (type(p) == 'number' and 0 <= p and p <= 1) then error('invalid progress') end
end
local function mix_byte(a, b, p) return math.floor(a + (b - a) * p + .5) end
local function valid_byte(v) return type(v) == 'number' and 0 <= v and v <= 255 and v % 1 == 0 end
function util.mix_alpha(first, last, p)
  check_progress(p)
  if not (valid_byte(first) and valid_byte(last)) then error('invalid alpha') end
  return mix_byte(first, last, p)
end
local function rgb(color)
  if type(color) ~= 'string' or not (color:match('^&H%x%x%x%x%x%x&$') or color:match('^&H%x%x%x%x%x%x%x%x$')) then
    error('expected ASS color')
  end
  return extract_color(color)
end
function util.mix_color(first, last, p)
  check_progress(p)
  local r, g, b = rgb(first)
  local rr, gg, bb = rgb(last)
  return mix_byte(r, rr, p), mix_byte(g, gg, p), mix_byte(b, bb, p)
end

return util
