script_name = "Macro outcomes"

aegisub.register_macro("fail", "Raise a runtime error", function()
  error("intentional macro failure")
end)

aegisub.register_macro("cancel", "Cancel execution", function()
  aegisub.cancel()
end)

aegisub.register_macro("noop", "Finish without changes", function() end)
