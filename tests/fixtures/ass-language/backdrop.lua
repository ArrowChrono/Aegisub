local measure = subs.ass_measure
local options = {canvas='playres', backdrop='rectangle'}
assert(not pcall(measure, 4, 500, {backdrop='unknown'}))
assert(not pcall(measure, 4, 500, {padding=1}))
assert(not pcall(measure, 4, 500, {backdrop='glyphs', padding=0/0}))
assert(measure(4, 2000, options).backdrop.state == 'inactive')
local rect = measure(4, 500, options)
if rect.state == 'unavailable' or rect.reason == 'layout_abi' then return rect.reason end
assert(rect.backdrop.state == 'ok', rect.backdrop.reason)
local original = subs[4]
local unsupported = measure(4, 500, {canvas='playres', scene='isolated', provider='libass',
    bounds={'coverage'}, backdrop='glyphs'})
assert(not unsupported.backdrop.path and (unsupported.backdrop.reason == 'isolated_coverage_only'
    or unsupported.backdrop.state == 'unavailable'))
local function render(path, clip, options)
    local source = subs[4]
    local row = subs[4]
    row.text = [[{\an7\pos(0,0)\bord0\shad0\p1]] .. (clip or '') .. '}' .. path
    subs[4] = row
    local result = measure(4, 500, options or {canvas='playres', bounds={'ink','coverage'}})
    subs[4] = source
    return result
end
local function check_box(b, dx, dy, reference)
    reference = reference or rect.ink
    for _,edge in ipairs{'left','top','right','bottom'} do
        local delta = ({left=-dx, right=dx, top=-dy, bottom=dy})[edge]
        assert(math.abs(b[edge]-reference[edge]-delta) < 0.25, edge..' '..b[edge]..' '..reference[edge])
    end
end
check_box(render(rect.backdrop.path).ink, 0, 0)
options.padding = -100
local empty = measure(4, 500, options).backdrop
assert(empty.state == 'empty' and empty.path == nil)
options.padding = 3
check_box(render(measure(4, 500, options).backdrop.path).ink, 3, 3)
options.backdrop, options.padding = 'glyphs', 0
local pair = subs.ass_measure_batch({{4,500},{4,500}}, options)
local glyph = pair[1].backdrop
if glyph.reason == 'paths_abi' then return glyph.reason end
assert(glyph.state == 'ok', glyph.reason)
assert(glyph.path == pair[2].backdrop.path and glyph.path:find('b'))
check_box(render(glyph.path).ink, 0, 0)
local center = [[\clip(158,88,162,92)]]
local control = render(rect.backdrop.path, center).coverage
if control.reason ~= 'coverage_abi' then
    assert(control.state == 'ok', control.reason)
    assert(render(glyph.path, center).coverage.state == 'empty')
end
if unsupported.coverage.state == 'ok' then
    local libass = {provider='libass', scene='isolated', canvas='playres'}
    assert(render(rect.backdrop.path, center, libass).coverage.state == 'ok')
    assert(render(glyph.path, center, libass).coverage.state == 'empty')
end
for _,padding in ipairs{-1,1} do
    options.padding = padding
    check_box(render(measure(4, 500, options).backdrop.path).ink, padding, padding)
end
local row = subs[4]
row.text = [[{\an5\pos(160,90)\frz15}O回\Nffi]]
subs[4] = row
local mixed = measure(4, 500, {backdrop='glyphs', output_width=640, output_height=270,
    storage_width=320, storage_height=180})
assert(mixed.lines == 2 and mixed.backdrop.path, mixed.backdrop.reason)
check_box(render(mixed.backdrop.path).ink, 0, 0, mixed.ink)
local scaled = measure(4, 500, {backdrop='rectangle', padding=6, output_width=640, output_height=270,
    storage_width=320, storage_height=180})
check_box(render(scaled.backdrop.path).ink, 3, 4, scaled.ink)
options.padding = -100
for _,source in ipairs{row, original} do
    subs[4] = source
    local eroded = measure(4, 500, options).backdrop
    assert(eroded.state == 'empty' and not eroded.path, eroded.reason)
end
options.padding = 0
row.text = [[{\an7}\h]]
subs[4] = row
local blank = measure(4, 500, options).backdrop
assert(blank.state == 'empty' and not blank.path, blank.reason)
row.text = '   '
subs[4] = row
local spaces = measure(4, 500, options).backdrop
-- Some Kasane versions trim whitespace-only text, invalidating the event mapping.
assert(not spaces.path and (spaces.state == 'empty' or spaces.reason == 'event_mapping'), spaces.reason)
row.text = [[{\p1}m 0 0 l 10 0 10 10 0 10]]
subs[4] = row
local drawing = measure(4, 500, options).backdrop
assert(drawing.reason == 'non_text_run' and not drawing.path)

-- Identical, automatically placed events must follow their own collision positions.
row.text = 'O'
subs[4], subs[5] = row, row
local placed = subs.ass_measure_batch({{4,500},{5,500}}, options)
assert(placed[1].ink.top ~= placed[2].ink.top)
for _,item in ipairs(placed) do
    check_box(render(item.backdrop.path).ink, 0, 0, item.ink)
end
