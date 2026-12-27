-- Small, independent Auto4 consumers. No installed templates or fonts are loaded by this script.
local options = {canvas='playres', detail='runs', bounds={'logical','ink'}}

-- A legacy subtitles userdata raises for missing methods. A newer one can still reject detail.
local function supports_runs(host)
    return pcall(function() host.ass_measure_batch({}, options) end)
end
assert(not supports_runs(setmetatable({}, {__index=function() error('missing method') end})))
assert(not supports_runs({ass_measure_batch=function() error('unknown option') end}))
assert(supports_runs(subs), 'layout_unavailable')
local ass = require 'aegisub.ass'

-- Keep the exact source with its measurement. Do not reuse positions after editing text.
local function ranges(layout, text)
    local ok, units = pcall(function() return ass.parse(text):text_units() end)
    if not ok then return nil, 'unresolved_graphemes' end
    return {layout=layout, units=units}
end

-- Include a box only if the entire run belongs to the requested graphemes.
local function locate(source, first, last)
    local expected = 0
    for _, unit in ipairs(source.units) do
        local a, b = unit.span.start, unit.span.start + unit.span.length
        if a < last and b > first then
            if a < first or b > last then return nil, 'partial_grapheme' end
            if unit.kind ~= 'hard_break' then expected = expected + unit.span.length end
        end
    end
    local boxes, covered = {}, 0
    for _, run in ipairs(source.layout.runs) do
        local hit, outside = false, false
        for _, span in ipairs(run.source_spans) do
            local a, b = span.start, span.start + span.length
            if a < last and b > first then
                if a < first or b > last then return nil, 'partial_span' end
                hit, covered = true, covered + span.length
            else
                outside = true
            end
        end
        if hit then
            if outside then return nil, 'partial_run' end
            if run.content ~= 'text' or run.logical.state ~= 'ok' then return nil, 'no_text_box' end
            local i, b = run.line_index, run.logical
            local old = boxes[i] or b
            boxes[i] = {left=math.min(old.left,b.left), right=math.max(old.right,b.right),
                        top=math.min(old.top,b.top), bottom=math.max(old.bottom,b.bottom)}
        end
    end
    if covered == 0 or covered ~= expected then return nil, 'incomplete_mapping' end
    return boxes
end

-- Furi. Strip the reading first, place it above the base on a disposable isolated row.
local function furigana(index)
    local candidate = subs[index]
    local prefix, base, reading = candidate.text:match('^(%b{})([^|]+)|(.+)$')
    candidate.text = prefix .. base
    subs.append(candidate)
    local result = subs.ass_measure(#subs, 500, {provider='vsfilter', scene='isolated',
                                              canvas='playres', detail='runs'})
    assert(subs[#subs].text == candidate.text)
    subs.delete(#subs)
    assert(result.coverage == nil and result.provider == 'kasane' and result.scene == 'isolated')
    if result.layout.state ~= 'ok' then return nil, result.layout.reason end
    local source = assert(ranges(result.layout, candidate.text))
    local boxes = assert(locate(source, #prefix, #candidate.text))
    assert(#boxes == 1)
    return {text=reading, x=(boxes[1].left+boxes[1].right)/2, y=boxes[1].top}, result.layout
end
local original, count = subs[4].text, #subs
local label, saved = furigana(4)
assert(#subs == count and subs[4].text == original)
if not label then
    assert(saved == 'kasane_runtime' or saved == 'kasane_not_built' or saved == 'layout_abi', saved)
    return saved
end
assert(label.text == 'かんじ' and label.x > 15 and label.y == 25)
local marked = subs.ass_measure(4, 500, options)
assert(marked.logical.right > saved.lines[1].logical.right)
local _, reason = locate(assert(ranges(marked.layout, original)), #[[{\an7\pos(15,25)}]], #[[{\an7\pos(15,25)}漢字]])
assert(reason == 'partial_run')

-- Templater. Retain karaoke timings and locate whole syllables in the staged track.
local function syllables(index)
    local row = subs[index]
    local layout = subs.ass_measure(index, 500, options).layout
    local source = assert(ranges(layout, row.text))
    local next_unit, placed = 1, {}
    for i, syl in ipairs(aegisub.parse_karaoke_data(row)) do
        local first = source.units[next_unit].span.start
        local bytes, last = 0, first
        while bytes < #syl.text_stripped do
            local unit = source.units[next_unit]
            assert(syl.text_stripped:sub(bytes+1, bytes+#unit.raw) == unit.raw)
            bytes, last = bytes + #unit.raw, unit.span.start + unit.span.length
            next_unit = next_unit + 1
        end
        local box = assert(locate(source, first, last))[1]
        placed[i] = {left=box.left, right=box.right, start=row.start_time+syl.start_time}
    end
    assert(next_unit == #source.units+1)
    return placed
end
local row = subs[4]
row.text = [[{\k20}ka{\k30}ra{\k50}ka]]
subs[4] = row
local placed = syllables(4)
assert(#placed == 3 and placed[2].start == 200 and placed[3].start == 500)
assert(placed[1].right <= placed[2].left and placed[2].right <= placed[3].left)

-- Independent inspection. Highlight authored style ranges on each displayed line.
row.text = [[{\q1\fs44}ONE TWO {\i1}THREE FOUR FIVE SIX SEVEN]]
subs[4] = row
local pair = subs.ass_measure_batch({{4,500},{4,500}}, options)
local sample = pair[1]
assert(sample.scene == 'track' and sample.lines > 1 and sample.coverage == nil)
assert(sample.lines == #sample.layout.lines and sample.lines == #sample.line_bounds)
local marks, trimmed = {}, 0
for i, line in ipairs(sample.layout.lines) do
    assert(i == line.index and line.logical.left == sample.line_bounds[i].logical.left)
    for _, span in ipairs(line.source_spans) do
        if span.trimmed then trimmed = trimmed + 1 end
    end
end
for i, run in ipairs(sample.layout.runs) do
    assert(run.index == i and run.content == 'text' and run.mapping == 'run')
    assert(run.logical.pre_transform and not run.ink.pre_transform)
    local line = sample.layout.lines[run.line_index]
    assert(run.advance > 0 and run.baseline == line.baseline and run.ascent > 0 and run.descent >= 0)
    local first, last = run.source_spans[1], run.source_spans[#run.source_spans]
    local text = row.text:sub(first.start+1, last.start+last.length)
    marks[run.line_index] = (marks[run.line_index] or '') .. text
end
assert(trimmed == sample.lines - 1 and table.concat(marks,' ') == 'ONE TWO THREE FOUR FIVE SIX SEVEN')
local _, why = locate(assert(ranges(sample.layout, row.text)), 0, #row.text)
assert(why == 'incomplete_mapping')
sample.layout.runs[1].source_spans[1].start = -1
assert(pair[2].layout.runs[1].source_spans[1].start == #[[{\q1\fs44}]])

row.text = [[A{\b1}B\NC\hD]]
subs[4] = row
local lines = subs.ass_measure(4, 500, options).layout
local boxes = assert(locate(assert(ranges(lines, row.text)), 0, #row.text))
assert(#boxes == 2 and #lines.runs >= 3)
assert(boxes[1].left == lines.lines[1].logical.left and boxes[1].right == lines.lines[1].logical.right)
assert(boxes[2].top > boxes[1].top and lines.lines[2].source_spans[2].escape)

row.text = [[A中لاé👩🏽‍💻]]
subs[4] = row
local mixed = assert(ranges(subs.ass_measure(4, 500, options).layout, row.text))
assert(locate(mixed, 0, #row.text))
local _, partial = locate(mixed, #('A中لا'), #('A中لاe'))
assert(partial == 'partial_grapheme')
row.text = [[e{\i1}́]]
subs[4] = row
local _, split = ranges(subs.ass_measure(4, 500, options).layout, row.text)
assert(split == 'unresolved_graphemes')
return saved
