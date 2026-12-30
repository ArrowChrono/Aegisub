-- Copyright (c) 2014, Thomas Goyne <plorkyeran@aegisub.org>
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
--
-- Aegisub Project http://www.aegisub.org/

local ffi = require 'ffi'
local free = require('aegisub.__ffi_impl').free
local char_ptr = ffi.typeof('char *')

-- Only mutable char pointers transfer ownership from the allocating host.
local function to_string(value)
  if value == nil then return nil end
  local result = ffi.string(value)
  if ffi.typeof(value) == char_ptr then free(value) end
  return result
end

local function err_arg_to_multiple_return(fn)
  return function(arg)
    local err = ffi.new('char *[1]')
    local result
    if arg ~= nil then result = fn(arg, err) else result = fn(err) end
    if err[0] ~= nil then return nil, to_string(err[0]) end
    return result
  end
end

return {string = to_string, free = free, err_arg_to_multiple_return = err_arg_to_multiple_return}
