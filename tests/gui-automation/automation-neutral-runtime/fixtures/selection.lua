script_name = "Macro selection"

aegisub.register_macro("Selection/Replace", "Replace the active line", function(subs, selected, active)
    local line = subs[active]
    line.text = "replacement"
    subs[active] = line
    aegisub.set_undo_point("Replace active line")
end)

aegisub.register_macro("Selection/Shift", "Replace and shift the active line", function(subs, selected, active)
    local line = subs[active]
    line.text = "shifted replacement"
    subs[active] = line
    subs.delete(selected[1])
    return {}
end)

aegisub.register_macro("Selection/Delete", "Delete the active line", function(subs, selected, active)
    subs.delete(active)
    return {}
end)

aegisub.register_macro("Selection/InvalidRow", "Replace active line and return non-dialogue row", function(subs, selected, active)
    local line = subs[active]
    line.text = "invalid row replacement"
    subs[active] = line
    return {1}
end)

aegisub.register_macro("Selection/DeleteOther", "Delete the line after the active line", function(subs, selected, active)
    subs.delete(active + 1)
    aegisub.set_undo_point("Delete non-active line")
end)

aegisub.register_macro("Selection/ExplicitActive", "Replace active line and return explicit selection", function(subs, selected, active)
    local line = subs[active]
    line.text = "explicit active replacement"
    subs[active] = line
    return {selected[1], active}, active
end)
