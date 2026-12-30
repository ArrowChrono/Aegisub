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

local impl = require 'aegisub.__lfs_impl'
local check = require 'aegisub.argcheck'
local ffi = require 'ffi'
local buffers = require 'aegisub.ffi'
local native = require 'aegisub.__lfs_native'

-- Legacy consumers see the same table change in place. The destructor has
-- no error-out parameter, so GC must retain the original, unwrapped function.
local free = impl.dir_free
for name, fn in pairs(impl) do
  impl[name] = buffers.err_arg_to_multiple_return(fn)
end

local methods = {}
methods.__index = methods
local dir_iter = setmetatable({
  __name = 'dir_iter', __base = methods,
  __init = function(self, iter) self.iter = ffi.gc(iter, free) end,
}, {
  __index = methods,
  __call = function(class, ...)
    local obj = setmetatable({}, methods)
    class.__init(obj, ...)
    return obj
  end,
})
methods.__class = dir_iter

function methods:close()
  return impl.dir_close(self.iter)
end

function methods:next()
  local name, err = impl.dir_next(self.iter)
  if err then error(err, 2) end
  return buffers.string(name)
end

local function dir(path)
  local handle, err = impl.dir_new(path)
  if err then error(err, 2) end
  local iter = dir_iter(handle)
  return iter.next, iter
end

return {
  attributes = check 'string ?string' (native.attributes),
  chdir = check 'string' (native.chdir),
  currentdir = check '' (native.currentdir),
  dir = check 'string' (dir),
  mkdir = check 'string' (native.mkdir),
  rmdir = check 'string' (native.rmdir),
  touch = check 'string' (native.touch),
}
