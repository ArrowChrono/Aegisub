-- Copyright (c) 2007, Niels Martin Hansen, Rodrigo Braz Monteiro
-- All rights reserved.
--
-- Redistribution and use in source and binary forms, with or without
-- modification, are permitted provided that the following conditions are met:
--
--   * Redistributions of source code must retain the above copyright notice,
--     this list of conditions and the following disclaimer.
--   * Redistributions in binary form must reproduce the above copyright notice,
--     this list of conditions and the following disclaimer in the documentation
--     and/or other materials provided with the distribution.
--   * Neither the name of the Aegisub Group nor the names of its contributors
--     may be used to endorse or promote products derived from this software
--     without specific prior written permission.
--
-- THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
-- AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
-- IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
-- ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
-- LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
-- CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
-- SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
-- INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
-- CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
-- ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
-- POSSIBILITY OF SUCH DAMAGE.

local check = require 'aegisub.argcheck'
local native = require 'aegisub.__unicode_native'
local unicode = {
  charwidth = check 'string ?number' (native.charwidth),
  graphemes = check 'string' (native.graphemes),
  grapheme_len = check 'string' (native.grapheme_len),
  to_upper_case = check 'string' (native.to_upper_case),
  to_lower_case = check 'string' (native.to_lower_case),
  to_fold_case = check 'string' (native.to_fold_case),
}

-- Byte-based iteration historically consults the public charwidth on each step.
unicode.chars = check 'string' (function(text)
  local pos, index = 1, 0
  return function()
    if pos > #text then return end
    local first = pos
    index = index + 1
    pos = pos + unicode.charwidth(text, pos)
    return text:sub(first, pos - 1), index
  end
end)

unicode.len = check 'string' (function(text)
  local count = 0
  for _ in unicode.chars(text) do count = count + 1 end
  return count
end)

-- Keep Lua's distinct errors on empty and truncated input, and the permissive
-- decoding of continuation bytes used by legacy scripts.
unicode.codepoint = check 'string' (function(text)
  local first = text:byte(1)
  if first < 128 then return first end
  local width = native.charwidth(text)
  local value = first - (width == 2 and 192 or width == 3 and 224 or 240)
  for i = 2, width do value = value * 64 + text:byte(i) - 128 end
  return value
end)

return unicode
