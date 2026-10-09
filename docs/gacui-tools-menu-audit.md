# Tools compatibility menu reachability

The extra editor Tools menu is separate from the wx main toolbar. All its actions
already have normal Gac workspace menu entries; command registration alone was
not used as evidence of reachability.

| Compatibility action | Surviving Gac workspace entry |
| --- | --- |
| Duplicate selected lines | Subtitle > Duplicate Lines |
| Move selected lines up/down | Subtitle > Move line up/down |
| Sort all lines, six keys | Subtitle > Sort all lines |
| Sort selected blocks, six keys | Subtitle > Sort selected lines |
| Copy/cut/paste lines | Edit > Copy/Cut/Paste Lines |
| Paste lines over | Edit > Paste Lines Over |
| Check fonts | Subtitle > Check fonts for missing glyphs |

Sources: `src/ui/gacui/resources/workspace.xml`,
`src/ui/gacui/workspace_layout.cpp` (`GetEditorMounts`, `GetMenuView`), and
`src/ui/gacui/editor_window.cpp` (compatibility menu construction and bindings).
Both sort menus cover Start, End, Style, Actor, Effect, and Layer.

Removing the workspace compatibility menu must retain standalone editor controls
and route the mounted action/sort buttons to the surviving normal menus. Native
menu actions and standalone editor scenarios must be revalidated after that
layout change. This audit establishes static reachability, not runtime acceptance.
