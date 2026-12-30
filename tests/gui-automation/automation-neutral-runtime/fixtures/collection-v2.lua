script_name = "Collection fixture"
script_description = "Scope and publication ownership"
script_version = "2"
local function edit(subs, selected)
    local line = subs[selected[1]]
    line.text = "collection-v2"
    subs[selected[1]] = line
    return selected
end

-- Keep the registering coroutine alive. Its stack holds the macro arguments at invocation.
registration_thread = coroutine.create(function()
    aegisub.register_macro("Collection/Edit", "Version two", edit)
end)
assert(coroutine.resume(registration_thread))
aegisub.register_filter("Collection export", "Collection export fixture", 11, function() end)
