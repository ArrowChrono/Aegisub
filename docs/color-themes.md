# Color themes

In **Preferences → Interface**, choose System, Light or Dark. Use the two theme selectors to choose a palette for each appearance. System switches between them automatically.

With wxWidgets 3.2, the appearance selector is disabled. Aegisub follows the native controls and preserves any preference saved by a newer build. On Windows, these controls may stay light even when Windows requests dark apps. The effective theme and any platform limitation appear below the selectors. System high contrast takes precedence while active and leaves your files alone.

## Start with the built-in colors

The application ships with [Light.json](../themes/Light.json) and [Dark.json](../themes/Dark.json) in `themes/` beside the executable. They list all 42 grid and subtitle colors. For a separate theme, copy either file under a new name into **Preferences → Colors → Open themes folder**. In portable mode these folders are the same. When unpacking an update, keep any existing theme files you have edited.

The two shipped files set `UseLegacyDefaults` to true so unchanged colors keep following your existing preferences. Changing a color in the file overrides that preference. The first time you save edits to that theme in Preferences, Aegisub writes only the overrides and removes the flag. Without the flag every listed color is explicit, including values equal to the built-in defaults. Custom theme names always use their own colors.

## Add a theme

Choose **Preferences → Colors → Open themes folder**. This opens `?user/themes/` next to your profile's `config.json`. Save this UTF-8 text as `Nord.json`, close Preferences and reopen it. Select Nord as the dark theme and click Apply.

```json
{
  "Dark": true,
  "Colour": {
    "Subtitle": { "Background": "#182028" },
    "Icons": { "Foreground": "#D8DEE9" }
  }
}
```

The file name without `.json` is the name in Preferences. Keep each file directly in the folder. Give it a unique name even on systems that distinguish letter case. Custom files need a boolean `Dark`. The reserved names `Light.json` and `Dark.json` imply the matching value. There is no inheritance, registration or background file watcher.

## Color rules

| Selection | Starting colors | Last override |
| --- | --- | --- |
| Light | Light defaults and existing `Colour` preferences | `Light.json` |
| Dark | Dark defaults and existing `Colour/Dark` preferences | `Dark.json` |
| Custom | Built-in colors for its appearance | Its own file |

Use nested objects under `Colour`. The [default settings](../src/libresrc/default_config.json) show the `Subtitle` and `Subtitle Grid` names. Omit the extra `Dark` level in theme files. Symbolic icons accept `Foreground`, `Disabled`, `Selected` and `Accent` under `Icons`. Fonts, sizes, bold, underline, audio schemes and Visual Tools line colors are shared preferences. Only system high contrast adds a contrasting outline to Visual Tools strokes. A theme does not change subtitle content, color samples, video frames or exports.

Colors accept `#RGB`, `#RRGGBB`, `rgb(12, 34, 56)`, `&HBBGGRR&` and `&HAABBGGRR` with an optional trailing ampersand for the eight-digit form. ASS alpha 00 is opaque and FF is transparent. An empty string in `Subtitle/Syntax/Background` explicitly uses the editor background, even when a lower layer sets a color.

## Edit and recover

On **Colors**, the top selector chooses the destination. **Copy from** uses the source selector alongside it, including unapplied edits. **Reset this scheme** removes the destination's overrides. A Light theme without a file writes the original preferences and resets to built-in Light. Editing Dark creates `Dark.json` on the first Apply. Global Restore Defaults resets application options and selections while preserving external files. Cancel drops changes made since the last Apply.

Apply checks edited files for changes and prepares them before replacing each one atomically. If another program changed a file, keep a copy of your edits and reopen Preferences before retrying. If a replacement fails, Aegisub tries to restore earlier files and reports any it cannot restore. Unrecognized settings survive saves. Check the application log for invalid fields, unreadable files and name conflicts. A missing or broken selection falls back to the default for its appearance. Repair the file or remove it and reopen Preferences.

## Maintaining icons

Keep application SVGs in [src/bitmaps](../src/bitmaps/manifest.respack) and list each in the manifest. Use a 64 by 64 coordinate space, convert lettering to paths and test gradients with wx. Use `currentColor` for symbolic ink and reserve `#175487` for the accent role. The icon provider substitutes the palette color before parsing. Keep intrinsic artwork colors intact. Use `CMD_ICON_FIXED` for commands whose graphics retain their orientation in right-to-left layouts. Check normal, selected, disabled and mirrored versions at small and large sizes against light, dark and high-contrast backgrounds.

CMake tracks the manifest and its inputs. The resource pack embeds each SVG with its byte length. Controls prefer the historic 16, 24, 32, 48 and 64 px sizes, choosing the smaller size on ties. Explicit requests still render at the requested size. On the GUI thread, wx creates a bundle on demand and caches its last raster size. The Windows shell uses native ICO and CUR resources. The Linux desktop installs the scalable application SVG. The splash screen remains a PNG.
