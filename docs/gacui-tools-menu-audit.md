# Tools compatibility menu ownership

The [migration master ledger](gacui-migration-ledger.md#scope-and-status) is the
canonical current inventory and
[priority/dependency index](gacui-migration-ledger.md#next-work-and-dependencies).
This topic records menu ownership and its retained acceptance evidence, not
full tool coverage. The source audit is `a69b80fc5`, after semantic merge
`a953b8c9e` with exp through `ee5e16ce8`; no fresh runtime/tests were run for
this documentation audit.

The redundant workspace Tools menu has been removed from the compiled XML. Its
actions are mounted directly in the regular File, Edit and Subtitle menus, rather
than relying on command registration as evidence of reachability. The main
29-command toolbar remains separate from these menu controls.

| Former Tools action | Owning Gac workspace entry |
| --- | --- |
| Save As | File > Save Subtitles as... |
| Undo/Redo | Edit > Undo/Redo |
| Insert before/after, delete | Subtitle > Insert (before)/Insert (after)/Delete Lines |
| Duplicate selected lines | Subtitle > Duplicate Lines |
| Move selected lines up/down | Subtitle > Move line up/down |
| Sort all lines, six keys | Subtitle > Sort all lines |
| Sort selected blocks, six keys | Subtitle > Sort selected lines |
| Copy/cut/paste lines | Edit > Copy/Cut/Paste Lines |
| Paste lines over | Edit > Paste Lines Over |
| Check fonts | Subtitle > Check fonts for missing glyphs |

Sources: `src/ui/gacui/resources/workspace.xml`,
`src/ui/gacui/workspace_layout.cpp` (`GetEditorMounts`, `GetMenuView`), and
`src/ui/gacui/editor_window.cpp` (lazy compatibility construction and bindings).
Both sort menus cover Start, End, Style, Actor, Effect, and Layer. The editor and
workspace command facade share each mounted button: the facade does not attach
a second Clicked handler or overwrite the editor-owned enabled state.

These remain six-key menus: the four added Text, Stripped Text, raw-length and
rendered-character-count keys have no Gac routes. See the
[editing/grid/selection inventory](gacui-migration-ledger.md#editing-grid-and-selection)
for this gap and older Join/Swap/Select All/split/recombine/selection gaps.

Default XML-menu coverage is distinct from registration and toolbar coverage:
Select Lines (`tool/line/select`) is registered without a default menu entry;
Timing Post-Processor (`tool/time/postprocess`) works from the toolbar but has
no default Timing-menu leaf. Grouped replacement reporting needs a Gac report
frontend; its shared replacement implementation already exists. Font Usage
Inventory exists in shared code, normal CLI and wx, but has no Gac UI and is
not the existing font collector/audit. See
[recent exp increments](gacui-migration-ledger.md#recent-exp-increments).

## Standalone compatibility

Standalone editors without mounted row/sort actions still construct the Tools
owner lazily and retain their existing controls. A fully mounted workspace does
not create a hidden duplicate Tools owner. State refresh and destruction tolerate
the absent owner; removal of the workspace menu does not remove standalone editor
capabilities.

## Historical native evidence

The following run records its own source/configuration scope. It is retained
evidence, not a new runtime result for this current-inventory documentation audit.

The workspace regular-menu scenario uses real Subtitle and Edit popup input to
duplicate a row, Undo/Redo it, move a selected row and restore the original state.
It checks exactly-once content publication, row ordering, active/selected authority,
edit-box synchronization and stable video restoration, and writes
`regular-menu-row-actions.tsv` and `regular-menu-row-actions.bmp`. Clipboard,
Paste Over, document operations, media workflow and audio-window smoke fixtures
address the actual surviving menu owners and popup hierarchies. The workspace
minimum-size scenario checks that no synthetic Tools owner remains.

The final native suite passes all 11 related targets, including standalone editor
coverage, in `build-gacui/timing-tools-final-visual-native-ctest.log`. Primary
review of the current original row-actions image confirms normal menu ownership,
synchronized row/edit-box state and the absence of a redundant Tools control.
