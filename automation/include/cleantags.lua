--[[ 
"Clean Tags" -- An Auto4 LUA script for cleaning up ASS subtitle lines of badly-formed override 
blocks and redundant/duplicate tags
* Designed to work for Aegisub 2.0 and above
* include()'ed this file from any auto4 script to use the cleantags() function below
* Might change from time to time so look out for cleantags_version below

Copyright (c) 2007-2009 Muhammad Lukman Nasaruddin (aka ai-chan, Aegisub's forum member)

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and 
associated documentation files (the "Software"), to deal in the Software without restriction, 
including without limitation the rights to use, copy, modify, merge, publish, distribute, 
sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is 
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial 
portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT 
NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND 
NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES 
OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN 
CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
]]

cleantags_version = "1.302"
cleantags_modified = "17 December 2026"

ktag = "\\[kK][fo]?%d+"

local ass = require("aegisub.ass")
local line_order = {a = 1, an = 1, org = 2, pos = 3, move = 3, fad = 4, fade = 4}
local syllable = {k = true, K = true, kf = true, ko = true, kt = true}
local arity = {org = 2, pos = 2, move = 4, fad = 2, fade = 7}

-- Only compact whole numeric arguments. Spaces inside a drawing, font
-- family, filename or transform can be significant.
local function format_tag(tag)
    local name, raw = tag.name, tag.raw
    if raw ~= "\\" .. name .. tag.raw_value then return raw end
    if name == "a" or name == "an" then
        if tag.raw_value:match("^%d+$") then return raw, line_order[name] end
        return raw
    end
    if not arity[name] and name ~= "clip" and name ~= "iclip" then return raw end
    local args = tag.arguments
    if #args == 0 or not tag.raw_value:match("^%s*%([^()]*%)%s*$") then return raw end
    for i, arg in ipairs(args) do
        local trimmed = arg:match("^%s*(.-)%s*$")
        if not tonumber(trimmed) and not ((name == "clip" or name == "iclip") and i == #args) then
            return raw
        end
        args[i] = trimmed
    end
    local group
    if #args == arity[name] or (name == "move" and #args == 6) then group = line_order[name] end
    return "\\" .. name .. "(" .. table.concat(args, ",") .. ")", group
end

function cleantags(text)
    local doc = ass.parse(text)
    local blocks = doc:blocks()
    local first, protected = {}, {}
    for _, tag in ipairs(doc:tags(nil, {transform = "include"})) do
        local order = line_order[tag.name]
        if tag.name == "movevc" or tag.name == "mover" or tag.name == "moves3" or tag.name == "moves4" then
            protected[3] = true
        end
        if tag.in_transform then
            -- Hoisting a later placement across this command can reverse the winner.
            if order and not first[order] then protected[order] = true end
        else
            local block = blocks[tag.block_index]
            local raw, group = format_tag(tag)
            -- A comment prefix could become part of a preceding tag's argument.
            if not block.tags then block.keep = tag.span.start ~= block.span.start + 1 end
            if order and (not group or block.keep) then
                protected[order] = true
            end
            if group and not first[group] then first[group] = raw end
            block.tags = block.tags or {}
            if syllable[tag.name] then block.has_k = true end
            block.tags[#block.tags + 1] = {raw = raw, group = group, name = tag.name}
        end
    end
    local output, pending, karaoke = {}, {}, {}
    local initial_override = false
    local function flush()
        if #pending + #karaoke > 0 then
            if #output == 0 then initial_override = true end
            output[#output + 1] = "{" .. table.concat(karaoke) .. table.concat(pending) .. "}"
            pending, karaoke = {}, {}
        end
    end
    for _, block in ipairs(blocks) do
        if aegisub.progress.is_cancelled() then return end
        if block.kind == "override" and block.tags and not block.keep then
            if #karaoke > 0 and block.has_k then flush() end
            for _, tag in ipairs(block.tags) do
                if syllable[tag.name] then
                    karaoke[#karaoke + 1] = tag.raw
                elseif not tag.group or protected[tag.group] then
                    pending[#pending + 1] = tag.raw
                end
            end
        elseif block.raw ~= "{}" and not (block.kind == "comment" and block.raw:match("^{%s*}$")) then
            flush()
            output[#output + 1] = block.raw
        end
    end
    flush()
    local head = {}
    for i = 1, 4 do
        if first[i] and not protected[i] then head[#head + 1] = first[i] end
    end
    if #head > 0 then
        local tags = table.concat(head)
        if initial_override then
            output[1] = "{" .. tags .. output[1]:sub(2)
        else
            table.insert(output, 1, "{" .. tags .. "}")
        end
    end
    return table.concat(output)
end