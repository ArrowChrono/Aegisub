# Main toolbar command bindings

The retained 29-command main toolbar keeps its XML order, eight separators,
icons and tooltip text. The earlier 27-of-29 registration count predates the
shared Lua host and is not current coverage. Properties, Attachments, Styling
Assistant, Translation Assistant, Preferences, Video Jump, Snap to Scene and
Shift to Current Frame have routes; the Automation button also has its real
Manager/rescan/reload adapter. A registered route and its enabled state are
different from full-workflow or cross-platform acceptance.

## Current route reconciliation

Use the [migration master ledger](gacui-migration-ledger.md#scope-and-status)
for the canonical current capability inventory and
[priority/dependency order](gacui-migration-ledger.md#next-work-and-dependencies).
This topic distinguishes toolbar routes from default-menu reachability and
retains its source-bound acceptance records; it is not an all-migration ledger.

`MainToolbarCommands` in `src/ui/gacui/editor_window.cpp` retains the command
inventory used with the XML mounts.
Editor/media routes use their existing command-state guards. `am/meta` is owned
by `WorkspaceWindow`: ordinary activation opens the Lua Manager, Ctrl rescans
autoload, and Ctrl+Shift rescans and reloads scripts. Initialization, busy/modal
state and owner lifetime still govern availability; an initially disabled button
does not imply an unimplemented route. `tool/assdraw` remains outside the port.
`time/align` is the implemented key-point alignment route, not the distinct
karaoke timing copier `tool/time/kanji`.

The current semantic exp integration adds shared/wx capabilities but does not
automatically add Gac toolbar commands. The subsequent TOOL-09 batch supplies
`tool/font_usage_inventory` through File -> Font Usage List, immediately after
Font Collector. Its modeless saved-ASS inventory uses XML selectable name/status
rows, not a wx table. It remains distinct from the collector and portability/
variant audit, and does not add the normal CLI to `AegisubGac`.
See the [frontend contract](gacui-font-usage-inventory.md) and
[real-entry composition](gacui-tools-workflow.md). This does not infer an all-commands
completion percentage from the toolbar inventory.

See [Lua ownership and acceptance](gacui-automation-port.md),
[key-point alignment](gacui-align-to-video.md), [Commands Bar](gacui-commands-bar.md)
and the [recent-exp inventory](gacui-migration-ledger.md#recent-exp-increments).
The earlier source audit was `a69b80fc5`, following semantic merge `a953b8c9e`
with exp through `ee5e16ce8`. That earlier documentation audit ran no fresh runtime or
tests. Validation records below remain historical and source-bound, not a
full-parity claim for the merge or latest HEAD.

Existing Translation Assistant, Resample, Spell Checker and Shift Times XML menu
placeholders also route through their existing command registrations. Menu,
toolbar and keyboard dispatch reuse capability and modal guards rather than
creating separate document operations.

Subtitle → Select Lines (`tool/line/select`) and Timing → Timing Post-Processor
(`tool/time/postprocess`) are mounted in the default workspace menu. Timing
Post-Processor also keeps its main toolbar route. File and Subtitle Attachments
use the same `subtitle/attachment` command and modal owner. The focused menu
acceptance retains its own build and scenario scope. [Workspace XML](../src/ui/gacui/resources/workspace.xml) · [Menu acceptance](gacui-default-tool-menus.md)

Grouped replacement reports contain the full final fields and multiple ranges.
Find reports keep one row per match. [Find and Replace scope](gacui-migration-ledger.md#tools-dialogs-scripts-and-export)

Preferences close posts only command-state notification after modal completion.
It must not refresh committed metadata over pending actor/effect/layer/margin
text. The complete Preferences E2E preservation oracle exposed that distinction;
the final handler restores Video Jump enablement without rewriting inputs.

## Toolbar visibility command

`app/toggle/toolbar` toggles the existing `App/Show Toolbar` option. The existing
EditorWindow option subscriber owns the real mount and row sizing; there is no
second visibility state. One View menu leaf and the command catalog use wx's
current-action name, **Hide Toolbar** or **Show Toolbar**. The command does not
require loaded audio/video; the shared modal/busy owner still blocks execution.
No default shortcut is added. Configured shortcuts use the normal dispatcher.

`gacui_small_commands_smoke` selects the existing media-command component runner's
`-SmallCommands` mode. Only this mode uses the existing AutomationService HTTP
server and SDK HTTP client for native input; other component modes retain their
existing transport. Every input retains raw responses and fresh Controls identity/
allocation evidence; the three-stage run and successful shutdown share one 90-second
deadline, with a separate bounded failure cleanup. No new desktop/session owner is
introduced. `SmallCommandsToolbarHotkeyAndDynamicMenuPreserveDraftsWithoutMedia`
asserts the configured key, real menu, actual mount, modal and real project-input
resource-busy refusal, repeat handling,
and body/timing/history preservation without media. Runtime evidence below is
bound to the final combined source, not inferred from registration or compilation.

## Small-command follow-on verification

The final combined B tree passed `gacui_small_commands_smoke` in RelWithDebInfo
on an inactive private desktop using AutomationService HTTP, with no global input.
All three named Toolbar, AspectAliases and VisualTools stages passed once in order;
CTest completed in 14.73 seconds and the worker supervisor in 14,326.9 milliseconds.
The unchanged 90-second scenario deadline includes all stages and normal shutdown;
110/120/135-second process, supervisor and CTest bounds remain separate.

Evidence is in
`build-dir/artifacts/gacui-media-commands-384cc66a1ad64b588c5cfd0e75fee3e2`:
three original BMPs, exact case results, 99 strict-UTF-8 complete-JSON Controls
responses, 99 matching `Queued` IO responses, request-intent receipts, and the
successful HTTP callback/service/final-UI-barrier cleanup. Readiness records show
actual initialization and associated-media completion before the sole project
input call; its owner advances from generation 0/not busy to generation 1/busy
without changing the retained document revision or accepted source generation.

This evidence uses overall build 5 and reviewed source diff
`0fe449f58d7e1e36103f0e4782d2406d90e4d0e6`. The final combined tree was built and
run together; intermediate atomic commits were not each run as standalone GUI
versions. Separate default clang-tidy runs include the changed C++ and header
ranges and report no new modernize/performance warnings. The full C++ and merged
cross-feature workflow gates are separate from this component acceptance.

Earlier failed evidence is retained. The first GUI attempt failed fast after the
new fixture supplied a Content-Type contrary to the pinned SDK contract; it now
uses exactly `application/json; charset=utf8` with the original raw IO body.
Two separately authorized debugger attempts failed to capture a stack, so no
stack-based crash diagnosis is claimed. The second GUI attempt stopped at the
new fixture's fresh project-input assertion: it had not awaited the owner's real
startup/associated readiness. The corrected fixture waits through the existing
application queue under the original deadline, without changing product guards
or retrying the input call. Its new observations do not retrospectively identify
which guard rejected that earlier run. The prior codegen timeout also remains an
unresolved build-environment observation, not a proved product regression.

## Earlier registration acceptance

The native workspace scenario exercises toolbar Properties edit/Undo, invalid
timing blocking Attachments and subsequent recovery, modeless Styling, modal
Preferences, Video Jump to frame 10 and native return to frame 0. It preserves
subtitle revision and selection and writes five dialog BMPs. Exact supervisor
inventory includes the new check; no old assertion or scene was removed.

The final `build-gacui/media-batch-accepted-native-ctest.log` records 11/11 passes
including Workspace and Media Commands. Current capture directories are recorded
by that run's native producer logs. Styling/Properties/Attachment/Preferences/Jump
compositions require primary original-image review, not only route checks.

## Video toolbar continuation

Zoom In/Out now use additive 0.125 steps, including custom zoom values, with a
0.125 minimum and the existing representable-geometry limit. They are attached
commands: detached fitting is not changed, and playback is not explicitly stopped.
Line-start/end jumps read committed active-line times through the existing shared
navigation plan; END conversion is not replaced by START seeking. Toolbar,
Video menu and keyboard routes share capability and modal guards.

Native evidence covers actual 456-by-257 viewport geometry at 142.5%, minimum
zoom, CFR start/end frames 25/69, irregular VFR frames 24/68, detached guards,
Ctrl+1 and pending timing preservation. Real grid clicks prepare the active line
and require the edit-box text to match that committed line. Screenshots and
`main-toolbar-video-navigation.tsv` are produced by the workspace scenario.

At this video-navigation checkpoint, Automation metadata and ASSDraw were
the two disabled routes. The later Lua host supersedes the `am/meta` finding;
ASSDraw remains outside the port. Key-point timing alignment is documented in
[its topic](gacui-align-to-video.md).
The redundant workspace Tools menu has been removed. Editor actions and sort
controls are owned by the regular File, Edit and Subtitle menus; the standalone
editor retains its lazy Tools fallback when those controls are not mounted.
Ownership and native menu scenarios are documented in `gacui-tools-menu-audit.md`.

## Visible subtitle selection

Select Visible stops playback, reads the displayed frame and selects committed
lines using START/END frame boundaries. Like wx, the first matching line becomes
active (comments are not excluded); no match clears selection but retains active.
No source, loading, modal ownership and pending timing drafts prevent execution.
The timing-draft guard avoids silently discarding an unapplied range on selection.

Native coverage verifies the actual toolbar, active edit-box synchronization,
first-match selection, empty matching, and disabled-draft preservation. Selection
legitimately advances the grid projection revision; content snapshots, zero
content/commit notifications and unchanged modified/Undo/Redo states prove it
does not edit subtitles. `main-toolbar-visible-selection.tsv` records this split.

## Override tag display

Cycle Tag Hiding uses the existing Show/Replace/Hide preference and shared grid
formatter, including the configured replacement character. Both rendered cells
and provider text project the selected mode; committed ASS and the edit box keep
the original text. Option notifications update the grid without reloading drafts.
The command remains available without a document once options are initialized.

Native coverage cycles all three modes with and without a document, checks exact
cell/provider text, and preserves timing drafts, content, row authority and
history. Three current BMPs and `main-toolbar-tag-display.tsv` capture the modes.
The structural-edit fixture explicitly chooses Show mode so its exact raw-ASS
cell assertions retain their intended meaning.

## Continuation acceptance

The RelWithDebInfo native gates are recorded in
`build-gacui/toolbar-navigation-native-complete-ctest.log`. The full C++ run uses
`build-dir/tests-runtime` and writes `build-dir/toolbar-navigation-cpp-results.xml`.
Changed C++ diagnostics are in `build-tidy/toolbar-navigation-*.log`; production
builds use the normal automation-OFF configuration. No shared algorithms changed.

## Snap to Scene

Snap to Scene reads the displayed frame, accepted video frame count, read-only
keyframes and current timecodes. It applies the enclosing scene range to all
selected lines: the preceding keyframe (or frame zero) starts the scene, and the
frame before the next keyframe (or the final video frame) ends it. START/END
timecode conversion and ASS storage projection preserve CFR and irregular VFR
boundaries. The operation retains active/selected rows and publishes one timing
transaction when committed line times actually change; Undo/Redo reuse shared
document history. Missing keyframes, absent video, source opening, modal ownership
and invalid timing drafts prevent execution. A valid pending timing draft is
committed before the scene transaction rather than silently discarded.

The native workspace scenario selects both distinct lines with real grid input,
checks first/interior/final scenes with CFR and irregular VFR timecodes, verifies
commit notifications and grid/edit-box projection, and exercises Undo/Redo plus
draft and unavailable-source guards. It writes `main-toolbar-scene-timing.tsv`
and `main-toolbar-scene-*.bmp`. The final native run waits for the Redo subtitle packet and asserts both white
and green glyph regions before capture. Primary review of current original
Scene images confirms the preview and grid ranges agree.

## Shift to Current Frame

Shift to Current Frame computes the START-frame delta between the displayed frame
and the committed active line, then shifts every selected line by that same frame
delta. Each line's START and END conversions preserve relative frame offsets
under CFR and irregular VFR timecodes; a shared millisecond delta is not used.
The document prepares the selected results before mutation, retains active and
selected rows, and records one timing transaction when values change. Undo/Redo
restore the shared history. Absent video, source opening, modal ownership, missing
active/selected rows and invalid timing drafts prevent execution; a valid pending
timing draft is committed before shifting. Unlike Scene, this command does not
require keyframes.

The native scenario checks both distinct selected lines, CFR/VFR relative START
and END frame offsets, single commit publication, storage/grid/edit-box projection,
Undo/Redo and timing-draft guards. It writes `main-toolbar-shift-timing.tsv` and
`main-toolbar-shift-*.bmp`. The final run waits for the Redo subtitle packet before capture and verifies
that only the second line renders at frame 30; primary original-image review
confirms the expected preview and grid values.

## Timing and menu continuation acceptance

`build-gacui/timing-tools-final-visual-native-ctest.log` records 11/11 native
passes in RelWithDebInfo. The workspace producer writes Scene/Shift BMPs, TSV
values and regular-menu restoration evidence on an inactive private desktop.
The full C++ gate records 2,806 passes and 23 conditional skips in
`build-dir/timing-tools-cpp-results.xml`. Shared timing algorithms are unchanged.

## Historical disabled-route audit before key-point alignment

At this checkpoint coverage was 26 of 29. `time/align`, `am/meta` and `tool/assdraw`
were unimplemented routes. The later key-point alignment port first changed that
count to 27 of 29; subsequent Lua integration also supersedes that intermediate
count. The current route reconciliation above is authoritative.
`tool/time/kanji` is a different, implemented command and must not be counted as
`time/align`.

The recorded RelWithDebInfo Workspace native gate at that checkpoint passed in
`build-gacui/artifacts/gacui-workspace-0f11454633384d4690023209433190fc`.
Its MainToolbarInventory checks the 29-command order, exactly three disabled
buttons, actual native clicks on those disabled controls, and unchanged document
revision, selection, modified and Undo/Redo states. This is a runtime disablement
check, not a claim that those three features have been ported.
