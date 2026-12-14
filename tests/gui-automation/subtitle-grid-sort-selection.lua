script_name = "Grid sort selection"
script_description = "Check the active dialogue against the project position after sorting."
script_author = "Aegisub"
script_version = "1.0"

local function first_dialogue(subs)
  for i = 1, #subs do
    if subs[i].class == "dialogue" then return i end
  end
  error("Missing initial dialogue")
end

aegisub.register_macro("Prepare", "Create four rows with the first moving to third", function(subs)
  local first = first_dialogue(subs)
  for row, actor in ipairs({"C", "A", "B", "D"}) do
    local line = subs[first]
    line.actor, line.text = actor, actor
    if row == 1 then subs[first] = line else subs.append(line) end
  end
  aegisub.set_undo_point("Prepare grid sort")
  return {first}, first
end)

local function check(name, offset)
  aegisub.register_macro(name, name, function() end, function(subs, selected, active)
    return #selected == 1 and selected[1] == active and active == first_dialogue(subs) + offset
      and subs[active].actor == "C" and aegisub.project_properties().active_row == offset
  end)
end
check("Before sort", 0)
check("After sort", 2)
