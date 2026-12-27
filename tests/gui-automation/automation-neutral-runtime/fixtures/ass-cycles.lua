script_name = "Scalar cycles"
local ass = require("aegisub.ass")
include("karaskel.lua")

local function shift_motion(subs, selected, active, cancel, invalid)
    local pending = {}
    for z, index in ipairs(selected) do
        local line = subs[index]
        local doc = ass.parse(line.text)
        local move = assert(doc:find('move'))
        local edit, params = doc:edit(), move.parameters
        for _, slot in ipairs{1, 3} do
            edit:set_argument(move, slot, params[slot].value + 5)
        end
        if invalid and z == #selected then
            if invalid == 'child' then
                edit:set_argument(assert(doc:find('t')), 2, 200)
            else
                edit:set_argument(move, 6, 0)
            end
        end
        line.text = edit:apply()
        pending[index] = line
    end
    for _, index in ipairs(selected) do
        subs[index] = pending[index]
        if cancel then aegisub.cancel() end
    end
    return selected, active
end

aegisub.register_macro('Motion/Shift', 'Translate both X coordinates', shift_motion)
aegisub.register_macro('Motion/Cancel', 'Cancel after staging the first row', function(s, sel, active)
    return shift_motion(s, sel, active, true)
end)
aegisub.register_macro('Motion/Invalid', 'Invalid final motion interval', function(s, sel, active)
    return shift_motion(s, sel, active, false, true)
end)

aegisub.register_macro('Motion/Child', 'Invalid final transform child', function(s, sel, active)
    return shift_motion(s, sel, active, false, 'child')
end)

local function cycle(name, sequence)
    return function(subs, selected)
        local result = {}
        for _, index in ipairs(selected) do
            local line = subs[index]
            local doc = ass.parse(line.text)
            local edit = doc:edit()
            local tag = doc:find(name, {block = "initial"})
            if tag then
                assert(tag.status == "valid", "invalid " .. name)
                -- A valid off-sequence value restarts the cycle.
                local next_value = sequence[1]
                for i, value in ipairs(sequence) do
                    if value == tag.value then
                        next_value = sequence[i % #sequence + 1]
                        break
                    end
                end
                edit:set_value(tag, next_value)
            else
                edit:prepend_tag(name, sequence[1])
            end
            line.text = edit:apply()
            result[index] = line
        end
        for _, index in ipairs(selected) do subs[index] = result[index] end
        return selected
    end
end

local function border(subs, selected)
    local doc = ass.parse([[{\bord2\xbord5}ABC]])
    local edit = doc:edit()
    edit:set_value(doc:find("xbord"), 3)
    assert(edit:apply() == [[{\bord2\xbord3}ABC]])
    return cycle("bord", {1, 2, 4})(subs, selected)
end

local blur = cycle("blur", {0.6, 1, 1.2})
aegisub.register_macro("Cycles/Semantic", "Preview local blur and sample a fade", function(subs, selected)
    local unicode = ass.parse([[甲😀{\blur2}B]])
    local start = unicode:find("blur").span.start
    assert(start == 8 and unicode:utf16_offset(start) == 4 and unicode:byte_offset(4) == start)
    local function bounds_errors()
        local queried, query_error = pcall(subs.ass_query, 0, "libass", 1500, 14, "fad")
        local planned, preview_error = pcall(subs.ass_preview, 0, 1, 1, "blur", "3", "libass")
        assert(not queried and not planned)
        return query_error, preview_error
    end
    local query, preview = bounds_errors()
    assert(query:find("out-of-range", 1, true) and preview == query)
    local resumed, a, b = coroutine.resume(coroutine.create(bounds_errors))
    assert(resumed and a == query and b == preview, tostring(a) .. " / " .. tostring(b))
    local index = selected[1]
    local row = subs[index]
    local fade = subs.ass_query(index, "libass", row.start_time + 500, 14, "fad")
    assert(fade.value == 127 and fade.inputs[1].start == 1)
    local second = selected[2]
    row = subs[second]
    local original = row.text
    row.text = [[{\ pos(100,80)\pos(301,81)\fscx80(,150,2)\blur1(3)}A]]
    subs[second] = row
    local series = subs.ass_query_batch("libass", {
        {second, row.start_time, #row.text - 1, "pos"},
        {index, subs[index].start_time + 500, 14, "fad"},
        {second, row.start_time, #row.text - 1, "fscx"}
    })
    assert(#series == 3 and series[1].x == 100 and series[2].value == 127 and series[3].value == 150)
    local padded = ass.parse(row.text)
    assert(padded:diagnostics()[1].code == "command_padding")
    assert(padded:find("pos").raw == [[\ pos(100,80)]])
    local edit = padded:edit()
    assert(not pcall(edit.set_value, edit, padded:find("blur"), 2))
    for _, target in ipairs({"libass", "VSFilter", "VSFilterMod"}) do
        local byte = #row.text - 1
        assert(subs.ass_query(second, target, row.start_time, byte, "pos").x == 100)
        assert(subs.ass_query(second, target, row.start_time, byte, "fscx").value == 150)
        assert(subs.ass_query(second, target, row.start_time, byte, "blur").value == 3)
    end
    for _, text in ipairs({
        [[{\t(1000,1500,\move(100,100,120,120,0,1000)\org(70,80))}A]],
        [[{\t(1000,1500,\move(100,100,120,120,0,1000))\t(1000,1500,\org(70,80))}A]]
    }) do
        row.text = text
        subs[second] = row
        for _, target in ipairs({"libass", "VSFilter", "VSFilterMod"}) do
            local points = subs.ass_query_batch(target, {
                {second, row.start_time + 500, #row.text - 1, "pos"},
                {second, row.start_time + 500, #row.text - 1, "org"}
            })
            assert(points[1].x == 110 and points[1].y == 110)
            assert(points[2].x == 70 and points[2].y == 80)
        end
    end
    row.text = [[{\pos(160,120)\clip(100.8,90.8,160.8,120.8)}A]]
    subs[second] = row
    local byte = #row.text - 1
    local anchor = subs.ass_query(second, "libass", row.start_time, byte, "pos")
    local rect = subs.ass_query(second, "VSFilter", row.start_time, byte, "clip")
    assert(anchor.x == 160 and anchor.y == 120 and rect.rectangle_grid[1] == 101)
    row.text = [[{\pos(160.5,120,-10)\z5}A]]
    subs[second] = row
    local xyz = subs.ass_query(second, "VSFilterMod", row.start_time, #row.text - 1, "pos")
    assert(xyz.x == nil and xyz.y == nil and xyz.reason == "mod_position_projection")
    assert(xyz.authored_xyz[1] == 160.5 and xyz.authored_xyz[2] == 120 and xyz.authored_xyz[3] == -10)
    assert(subs.ass_query(second, "VSFilterMod", row.start_time, #row.text - 1, "z").value == 5)
    row.text = [[{\mover(80,80,80,80,0,0,40,40,0,1000)}A]]
    subs[second] = row
    local mid = row.start_time + 500
    local sample = subs.ass_query(second, "VSFilterMod", mid, #row.text - 1, "pos", 1280, 360)
    assert(sample.x == 110 and sample.y == 80)
    local surface = subs.ass_query_batch("VSFilterMod", {{second, mid, #row.text - 1, "pos"}}, 1280, 360)
    assert(surface[1].x == 110 and surface[1].y == 80)
    assert(subs.ass_query(second, "VSFilterMod", mid, #row.text - 1, "pos").x == 120)
    row.text = [[{\k20}A{\kt80\K40}BBBB]]
    subs[second] = row
    local syllables = aegisub.parse_karaoke_data(subs[second])
    assert(syllables[0].duration == 0 and #syllables == 2)
    local last = syllables[2]
    assert(last.tag == [[\kf]] and last.text_stripped == "BBBB")
    assert(last.start_time == 800 and last.duration == 400 and last.end_time == 1200)
    for _, target in ipairs({"libass", "VSFilter", "VSFilterMod"}) do
        local half = subs.ass_query(second, target, row.start_time + 1000, #row.text - 1, "kf")
        assert(half.value == 0.5 and half.reason == "K")
        assert(half.start_cs * 10 == last.start_time and half.end_cs * 10 == last.end_time)
    end

    local karaoke = subs[second]
    karaoke.text = [[{\k20\-first\-last}A{\k20}{note}B\-literal{\k20\t(0,200,\-nested)}C{\k20\-新}D|d{\k20}E]]
    karaskel.preproc_line_text({}, {}, karaoke)
    assert(karaoke.kara.n == 5 and karaoke.furi.n == 1)
    assert(karaoke.kara[1].inline_fx == "last")
    assert(karaoke.kara[2].inline_fx == "last", "literal text changed the inline effect")
    assert(karaoke.kara[3].inline_fx == "last", "nested transform changed the inline effect")
    assert(karaoke.kara[4].inline_fx == "新" and karaoke.furi[1].inline_fx == "新")
    assert(karaoke.kara[5].inline_fx == "新")
    assert(subs[second].text == row.text)

    row.text = [[{\fnArial(@MS Gothic)}A{\fn0}B]]
    subs[second] = row
    local first_byte = assert(row.text:find("}A", 1, true))
    for _, target in ipairs({"libass", "VSFilter", "VSFilterMod"}) do
        local families = subs.ass_query_batch(target, {
            {second, mid, first_byte, "fn"},
            {second, mid, #row.text - 1, "fn"}
        })
        assert(families[1].family == "@MS Gothic" and families[2].family == "Arial")
        assert(subs.ass_query(second, target, mid, first_byte, "fn").family == families[1].family)
    end
    assert(subs[second].text == row.text)

    row.text = [[{\t(1000,1500,\fn@MS Gothic)}A{\fnArial}B]]
    subs[second] = row
    for _, target in ipairs({"libass", "VSFilter", "VSFilterMod"}) do
        local at_a = assert(row.text:find("}A", 1, true))
        assert(subs.ass_query(second, target, row.start_time, at_a, "fn").family == "@MS Gothic")
        assert(subs.ass_query(second, target, row.start_time, #row.text - 1, "fn").family == "Arial")
    end

    local original_style = row.style
    row.style = "Default"
    row.text = [[A\{\rEmphasis}ABC]]
    subs[second] = row
    for _, target in ipairs({"libass", "VSFilter", "VSFilterMod"}) do
        local byte = #row.text - 1
        local expected = target == "libass" and 2 or 5
        local pair = subs.ass_query_batch(target, {{second, mid, byte, "xbord"}, {second, mid, byte, "ybord"}})
        assert(pair[1].value == expected and pair[2].value == expected)
        assert(subs.ass_query(second, target, mid, byte, "xbord").value == expected)
    end
    row.text = [[{\rEmphasis\bord9\bord}ABC]]
    subs[second] = row
    local emphasis
    for i = 1, #subs do
        if subs[i].class == "style" and subs[i].name == "Emphasis" then emphasis = i end
    end
    for _, target in ipairs({"libass", "VSFilter"}) do
        local refs = subs.ass_references(assert(emphasis), target)
        local found = false
        for _, index in ipairs(refs) do found = found or index == second end
        assert(found)
        local reset = subs.ass_impact(second, target, mid, 1)
        local border = false
        for _, range in ipairs(reset.ranges) do
            if range.field == "xbord" then
                assert(range.coverage == "static" and range.start == #row.text - 3 and range.length == 3)
                border = true
            end
        end
        assert(border == (target == "libass"))
    end
    local offset = #row.text - 2
    assert(not pcall(subs.ass_preview, second, offset, 1, "bord", "", "libass"))
    assert(not pcall(subs.ass_preview, second, offset, 1, "blur", "3", "libass"))
    assert(not pcall(subs.ass_preview, second, offset, 1, "bord", "8", "libass", "VSFilterMod"))
    local denied = subs.ass_check(second, offset, 1, "bord", "8", "libass", "VSFilterMod")
    assert(not denied.allowed and denied.reason == "unsupported_target" and not denied.candidate)
    assert(denied.target == "VSFilterMod" and denied.field == nil)
    local decision = subs.ass_check(second, offset, 1, "bord", "8", "libass", "VSFilter")
    assert(decision.allowed and decision.evidence == "model" and decision.source == subs[second].text)
    local change = decision.change
    assert(change.start == offset and change.length == 1 and change.replacement == [[{\bord8}B{\bord}]])
    row.text = subs.ass_preview(second, offset, 1, "bord", "8", "libass", "VSFilter")
    assert(row.text == decision.candidate)
    assert(row.text == [[{\rEmphasis\bord9\bord}A{\bord8}B{\bord}C]])
    subs[second] = row
    assert(subs.ass_query(second, "libass", mid, #row.text - 1, "xbord").value == 5)
    assert(subs.ass_query(second, "VSFilter", mid, #row.text - 1, "ybord").value == 2)
    local restored = {{second, mid, #row.text - 1, "xbord"}}
    assert(subs.ass_query_batch("libass", restored)[1].value == 5)
    assert(subs.ass_query_batch("VSFilter", restored)[1].value == 2)
    row.style = original_style
    row.text = original
    subs[second] = row
    row.text = subs.ass_preview(second, 1, 1, "blur", "3", "libass", "VSFilter")
    subs[second] = row
    assert(subs.ass_query(second, "VSFilter", row.start_time, 9, "blur").value == 3)
end)
aegisub.register_macro("Cycles/Restore", "Edit one character after a named reset", function(subs, selected)
    local index = selected[1]
    local row = subs[index]
    local offset = assert(row.text:find("B", 1, true)) - 1
    local decision = subs.ass_check(index, offset, 1, "bord", "8", "libass", "VSFilter")
    assert(decision.allowed and decision.source == row.text, decision.reason)
    row.text = decision.candidate
    subs[index] = row
    for model, expected in pairs({libass = 5, VSFilter = 2}) do
        assert(subs.ass_query(index, model, 500, #row.text - 1, "xbord").value == expected)
    end
end)
aegisub.register_macro("Cycles/Blur", "Cycle the first static blur", blur)
aegisub.register_macro("Cycles/Border", "Cycle the first static border", border)
aegisub.register_macro("Cycles/Alpha", "Cycle all-channel alpha", cycle("alpha", {0, 128, 255}))
aegisub.register_macro("Cycles/Cancel", "Cancel staged changes", function(subs, selected)
    blur(subs, selected)
    aegisub.cancel()
end)
aegisub.register_macro("Cycles/Reject", "Reject an invalid value", function(subs, selected)
    blur(subs, selected)
    ass.parse(subs[selected[1]].text):edit():prepend_tag("alpha", 256)
end)
