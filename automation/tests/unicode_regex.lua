local unicode = require 'aegisub.unicode'
local re = require 'aegisub.re'

local text = '字幕ß😀'
assert(unicode.len(text) == 4)
assert(unicode.to_upper_case(text) == '字幕SS😀')
local matches = re.find(text, 'ß|😀')
assert(#matches == 2)
assert(matches[1].first == 7 and matches[1].last == 8)
assert(matches[2].first == 9 and matches[2].last == 12)
assert(not pcall(re.compile, '('))
print('Lua Unicode and regex smoke passed')
