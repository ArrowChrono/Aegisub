local util = require 'aegisub.util'
local a, b = '&H0000FF&', '&HFF0000&'
assert(util.interpolate_color(0.5, a, b) == '&H7F007F&')
assert(util.interpolate_alpha(0.5, '&H00&', '&HFF&') == '&H7F&')
assert(util.interpolate_color(-1, a, b) == a and util.interpolate_color(2, a, b) == b)
assert(util.interpolate_alpha(1, '&H00&', '&HFF&') == '&HFF&')
local function gradient(count)
  local colors = {}
  for i = 1, count do
    colors[i] = util.ass_color(util.mix_color(a, b, (i - 1) / (count - 1)))
  end
  return table.concat(colors, ' ')
end
assert(gradient(3) == '&H0000FF& &H800080& &HFF0000&')
assert(gradient(5) == '&H0000FF& &H4000BF& &H800080& &HBF0040& &HFF0000&')
assert(util.mix_alpha(255, 0, 0.5) == 128 and util.mix_alpha(0, 255, 0.5) == 128)
assert(util.mix_alpha(3, 3, 0.2) == 3)
assert(not pcall(util.mix_alpha, 0, nil, 0))
assert(util.ass_color(util.mix_color('&HFF123456', '&H00123456', 0.5)) == '&H123456&')
for _,p in ipairs{-1, 1.1, 0/0, math.huge, '0'} do
  assert(not pcall(util.mix_color, a, b, p))
end
for _,v in ipairs{-1, 1.5, 256, 'FF'} do assert(not pcall(util.mix_alpha, v, 0, 0)) end
assert(not pcall(util.mix_color, '&H11&', b, 0.5))
print('Lua color interpolation passed')
