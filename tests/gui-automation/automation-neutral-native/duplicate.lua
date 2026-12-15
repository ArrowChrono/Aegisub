script_name = "Duplicate export names"

aegisub.register_filter("Native Finalize", "Second script with the same name", 2200,
    function(subs, config)
        for i = 1, #subs do
            local line = subs[i]
            if line.class == "dialogue" and not line.comment then
                line.text = config.prefix .. line.text
                subs[i] = line
            end
        end
    end,
    function() return {{class = "edit", name = "prefix", text = "default:"}} end)

aegisub.register_filter("One|Two", "Literal pipe in a display name", 2300,
    function() error("Legacy selection should have split this name") end)
