local unicode = require 'aegisub.unicode'
local re = require 'aegisub.re'

local sequence = 'é👩🏽‍💻🇨🇳' .. string.char(0,255)
local iter = unicode.graphemes(sequence)
assert(unicode.grapheme_len(sequence)==5 and unicode.grapheme_len('')==0)
sequence = nil
collectgarbage()
for i, expected in ipairs{'é','👩🏽‍💻','🇨🇳',string.char(0),string.char(255)} do
  local raw, index = iter()
  assert(raw==expected and index==i)
end
assert(iter()==nil)
local text = '字幕ß😀'
assert(unicode.len(text) == 4)
assert(unicode.to_upper_case(text) == '字幕SS😀')
local matches = re.find(text, 'ß|😀')
assert(#matches == 2)
assert(matches[1].first == 7 and matches[1].last == 8)
assert(matches[2].first == 9 and matches[2].last == 12)
assert(not pcall(re.compile, '('))
print('Lua Unicode and regex smoke passed')
