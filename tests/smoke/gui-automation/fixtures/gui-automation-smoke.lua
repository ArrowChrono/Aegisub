script_name = "GUI automation smoke"
script_description = "Mutates a subtitle line through the GUI scenario host."
script_author = "Aegisub"
script_version = "1.0"

assert(aegisub.plugin == nil)
package.preload.smoke_package = function() return {Export = 42} end
assert(require("smoke_package").Export == 42)
assert(not pcall(require, "smoke_package.Export"))
package.preload["smoke_package.Export"] = function() return 17 end
assert(require("smoke_package.Export") == 17)

local function mutate(subtitles, selected_lines, active_line)
  assert(#selected_lines > 0)
  assert(active_line > 0)

  local visual_guides = aegisub.get_visual_guides()
  assert(type(visual_guides) == "table")
  assert(visual_guides.schema_version == 1)
  assert(visual_guides.available == false)
  assert(visual_guides.generation == 0)
  assert(visual_guides.frame == -1)
  assert(#visual_guides.guides == 0)

  local line = subtitles[selected_lines[1]]
  line.text = "GUI automation smoke mutation"
  subtitles[selected_lines[1]] = line
  aegisub.set_status_text("gui-automation-smoke=complete")
  aegisub.set_undo_point("GUI automation smoke")
end

aegisub.register_macro(
  "GUI automation smoke",
  "Mutates a subtitle line for the real-process GUI smoke test.",
  mutate)
