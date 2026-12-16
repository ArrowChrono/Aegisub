script_name = "Subtitle grid jump"
script_description = "Check selection, history and persistent fold markers after native jumps."
script_author = "Aegisub"
script_version = "1.0"

local function first_dialogue(subs)
  for i = 1, #subs do
    if subs[i].class == "dialogue" then return i end
  end
  error("Missing initial dialogue")
end

aegisub.register_macro("Prepare", "Select the ends of a three-line fold", function(subs)
  local first = first_dialogue(subs)
  for row, actor in ipairs({"A", "B", "B", "A", "C", "B", "D"}) do
    local line = subs[first]
    line.actor, line.text = actor, tostring(row)
    line.comment = row == 5
    line.start_time, line.end_time = row * 1000, row * 1000 + 500
    if row == 1 then subs[first] = line else subs.append(line) end
  end
  aegisub.set_undo_point("Prepare grid jump")
  return {first + 3, first + 5}, first + 3
end)

aegisub.register_macro("Select pair", "Select both excluded actors", function(subs)
  local first = first_dialogue(subs)
  return {first, first + 1}, first
end)

local function check(name, row, count)
  aegisub.register_macro(name, name, function() end, function(subs, selected, active)
    local first = first_dialogue(subs)
    local start = subs[first + 3].extra["_aegi_folddata"]
    local finish = subs[first + 5].extra["_aegi_folddata"]
    return start and start:match("^0;1;%d+$") and finish == "1;1;" .. start:sub(5)
      and not subs[first + 4].extra["_aegi_folddata"]
      and #selected == count and selected[1] == active and active == first + row - 1
      and (count == 1 or selected[2] == first + 1)
      and aegisub.project_properties().active_row == row - 1
  end)
end
check("Pair", 1, 2)
check("First", 1, 1)
check("Fold start", 4, 1)
check("Inside fold", 5, 1)
