# GacUI main toolbar preferences

General exposes `App/Show Toolbar` and `App/Toolbar Icon Size` as working
preferences for the native workspace. The toolbar consumer updates the existing
29 command buttons rather than rebuilding their command registrations or
changing the subtitle document.

## Size and visibility

The size field retains the wx `OptionPage::OptionAdd` integer contract:
`0..2147483647`, step 1, default 16. It is not an enumeration of resource widths.
The resource pack supplies 16, 24, 32, 48 and 64 pixel images; the existing native
bitmap helper chooses the first sufficiently large image for the current system
DPI and stretches it into the requested logical box. The consumer preserves the
requested logical size, four-DIP image insets, and eight-DIP total button padding. Existing image
compositions are direct children of button bounds so theme-container padding is
not applied a second time.
Icon-only button bounds do not inherit the theme's text-button minimum height.
Button hit bounds, Flow items, separators, wrapped rows and the containing table
row are measured together. At size zero the buttons remain 8-by-8 DIP targets,
while their zero-area image compositions are invisible and issue no bitmap draw.
After all option mutations the workspace table is synchronously remeasured, so
restoring a positive size does not render an image using stale zero-area bounds.
The bitmap decoder keeps the device width in `vl::vint`, including when scaling
large supported integers; it still selects only the fixed resource frames and
does not allocate an image proportional to the requested logical size.

Hiding the toolbar makes its actual mount invisible and changes workspace row 1
to absolute zero. Showing it restores minimum-size measurement, including after
window resizing. Menu commands and shortcut bindings are not removed. If the
owner's logical focus belongs to a toolbar button being hidden, focus moves to
the body editor without replacing its text or selection. Other editor, grid and
media focus is left unchanged.

The subtitle-load Cancel button is no longer a child of the optional toolbar.
It occupies a 100-DIP status-table column only during loading; the column is zero
otherwise. This keeps the existing cancellation action available while the main
toolbar is hidden and does not reserve an empty toolbar or status column.

## Preference transactions

`preview001` is a checkbox and `preview003` is the shared integer spinner.
`ReadPreferencesOptions`, changed-only writes, and the existing Restore Defaults
scope include the two existing keys. Apply updates the live consumer; an
unapplied edit remains local to the dialog. Cancel does not save pending values.
The existing immediate Restore Defaults transaction resets both fields to
shown/16 and remains independent of a later Cancel.

The headless options process E2E no longer treats the newly writable toolbar keys
as read-only sentinels. Its non-default sentinels are now:

- `Subtitle/Edit Box/Character Markers/Show/Line Endings = true`
- `Audio/Display/Draw/Keyframes in Karaoke Mode = false`

Both remain outside the current Preferences write/reset projection and the other
four parallel preference tasks. The test retains independent expected trees,
complete-tree comparisons, reset checks, fresh-process phases, and its original
30-second child timeout. The toolbar keys have separate native Apply, Cancel,
OK, reset and restart assertions; they are not simply omitted from verification.
Future promotion of either sentinel requires another explicit replacement.

## Native workflow

`gacui_toolbar_preferences_http_scenario.ps1` drives the existing native workspace
through the Windows AutomationService HTTP interface. It observes all 29 actual
images, selected frames and independently decoded resource pixels; it also
checks image/button/Flow/separator geometry, table-row allocation, framework hit
testing, native dispatch counters, and the actual focused composition.

The representative document contains Unicode ASS text, overrides, a comment,
overlapping events, non-default metadata, pending timing and invalid numeric metadata,
UTF-16 body selection, multiple selected grid rows, and active audio playback.
The scene covers sizes 0, 16, 20, 24, 32, 48 and 64, invalid input and a cancelled
`INT_MAX` draft, narrow/wide resize, hidden native hit regions, menus and
shortcuts, transactions, and fresh processes. Captures use the existing final
native-composition readback rather than a separately drawn toolbar model.

## Reproduction

Run commands from the repository root with a separate Windows RelWithDebInfo
build, profile, artifact directory and port. Preserve the preset's
`UNICODE`, `_UNICODE`, `_WIN32_WINNT=0x0A00` and `WINVER=0x0A00` definitions.
The validation configuration enables both hosts so `test-aegisub` is available,
and enables the GacUI Automation trial and Skia audio capabilities. Dependency
caches are read-only; generated outputs belong to this worktree.

Run the following commands inside an actual host `pwsh -MTA` process, outside
the sandbox-private mutex namespace. Atomically acquire **both** host-visible
`Local\AegisubGacPreferencesBuild` and
`Local\AegisubGacPreferencesNativeE2E` mutexes with `WaitHandle.WaitAll`, retain
both through the child process, and release both in `finally`. Do not acquire one
and hold it while waiting for the other. Use a finite arbitration deadline;
arbitration must not extend the runner's own worker, supervisor or HTTP deadlines.

```powershell
cmake --build build-toolbar --config RelWithDebInfo --target `
  AegisubGac gacui-preferences-http-smoke gacui-preferences-options-e2e gtest-run `
  -- /m:2 /p:CL_MPCount=2 /nr:false

pwsh -NoLogo -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-toolbar/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-toolbar/artifacts/native -Toolbar -Port 8971
```

The new scene has a 190-second worker and 200-second supervisor bound. Existing
scene bounds and the options process child bound are unchanged. The full C++
`test-aegisub` target is run with both build and native-test arbitration, with its
XML result written under this build's `tests-runtime` directory. Changed CPPs
also use a separate targeted compile database and the repository's full
clang-tidy rules.

## Integration scope

The current integration base is
`45d57a9df8c61663fa2a408f888695c2b5eb6390`. The original independent work was
prepared against `979793cccf23d01be2491f5fbe9bd92ec39849ec`, then retained and
reapplied after an exact fast-forward to this base. The recovery and earlier
failed results remain in the worktree; they are not current acceptance results.

Consumer changes are in `editor_window.cpp/.h`, `workspace_layout.cpp` and the
workspace XML. Shared Preferences changes add the two fields, projection,
reset/write operations, control subscriptions, automation aliases, validation
and bindings. The runner adds the independent `-Toolbar` route and approved
editable/reset scope. Fixture additions are test-only observations and mode
wiring; no production input dispatcher, media command or global readiness
contract is changed. The smoke target privately includes generated bitmap
resource declarations. No SDK source, update-check, ASS syntax/completion/IME,
or Visual Tools feature is changed.

## Readiness and event-time evidence boundaries

Toolbar startup/restart waits include the actual workspace automation
initialization flag and the existing command-ready condition. Initialization is
an attempt-returned flag, not a success or perpetual-idle signal. It is not used
to require command-ready while a modal Preferences window intentionally disables
its owner.

Blank-audio preparation uses one cancellation-token budget of 5,000 ms for the
existing wait, current native Controls validation and exactly one POST. The
target is checked against the unique actual owner window, client size and button
bounds. The Toolbar-only observation requires one each of native Down, Up,
BeforeClicked and Clicked, an enabled/command-ready Down and a fresh actual
`Audio().Snapshot()` source generation that reaches loaded/not-opening. A
`Queued` response alone is not dispatch evidence. The generic fixture factory's
`source_creations` counter does not cover Toolbar mode and zero there is **not**
proof that the media command did not execute.

The original narrow/wide resize waits retain their five-second bounds. For
overflowing content the scroll page must match the logical viewport height. The
wide all-content-fits branch additionally requires the requested 1360 by 960
logical client size and complete ordered document IDs/realized row indexes.
Geometry can be published one state before the final row is realized; this
readiness fence does not remove row fields from the strict capture snapshot.

Clicking the formerly visible Options-button point after hiding the toolbar
intentionally reaches the exposed native waveform. Active playback with cursor
follow can translate the viewport between a pre-request snapshot and native
Down, so an earlier viewport is not an instantaneous TimeAt oracle. A
Toolbar-only, read-only waveform Down observer copies its scalar inputs,
context ranges, keyframes, optional video position and source identity **before**
querying geometry. It is explicitly an **after-handler** observation, not a
general-purpose pre-Down snapshot.

Its use is restricted to this audited body-click configuration: Auto Commit and
Auto Focus off; Auto Scroll, Lock Scroll on Cursor and Snap on; snap distance
eight pixels. The pre-request waveform must not be dragging and must have no
earlier waveform Down. Exactly one left Down without modifiers must be handled,
enter dragging, and match the independently calculated DPI-routed local point
below the 22-pixel ruler. Geometry, client size, viewport span, duration and
provider identity must remain unchanged. The audited body Preview path has no
assigned range-preview callback, Auto Commit is off, its synchronous visual
callbacks do not reposition the viewport, and dragging suppresses cursor follow.
Same-thread execution alone is not the justification.

Expected timing is independently interpolated/clamped from that event's inputs,
then rounded using the ASS display contract. Before comparing the actual range,
a stronger no-near-candidate guard includes **both original pre-input range
endpoints**, all observed context endpoints, keyframes and optional video position
within the rounded eight-pixel time radius. The frozen source audit establishes
that `WorkspaceWindow::RefreshAudioMarkers` supplies both external snap points
and snapshot keyframes from the same keyframe loop; the fixture injects no
additional snap points. The after-handler output range is never used to build
expected timing or snap candidates. Only the original three start/duration
leaves advance the owner oracle; all other document, history, draft, caret,
selection and playback assertions remain strict. Playback/follow/Snap are not
disabled, and no sleep, retry, new wait or extended timeout is introduced.

## Current validation results

These results belong to this worktree's original Windows x64 RelWithDebInfo
configuration: C++20, CMake 4.3.1-msvc1, MSVC 19.51.36260, drawing Skia off and
GacUI Skia audio on. They must not be merged with another worktree/cache's test
counts. Native system DPI is 120 (125%). The code freeze, three critical binary
fingerprints, exact result paths and actual-host MTA/atomic-dual-mutex release
records are under `build-toolbar/artifacts/readiness-20261016/`.

- The affected four-target build (`AegisubGac`, `gacui-preferences-http-smoke`,
  `gacui-preferences-options-e2e`, `gtest-run`) exited 0 without timeout. Its log
  is `build-toolbar/readiness-build.log` and the adjacent result JSON.
- **Direct Toolbar native acceptance passed**: 26 unique formal cases out of 26,
  `consumer_focus_supplement_passed=true`, `normal_exit=true`, worker exit 0 and
  no supervisor timeout. Fourteen final-composition BMPs and their state JSONs
  are retained in
  `build-toolbar/artifacts/native/gacui-preferences-http-2dba3cfb83b5407aa8c37afdcf01d15a/`.
  The original 190/200/5-second worker/supervisor/HTTP bounds are unchanged.
  All three process-specific Blank records show one POST, four input/click
  callbacks, source generation 0 to 1 and loaded/not-opening within 268–285 ms.
  The observed old-point Down is local (810, 107), with one Down and an event
  viewport of 400 to 20400 ms; independent raw expected start is 13206 ms.
  Its stronger snap guard has eight candidates, a 126-ms radius and no near
  candidate. The actual range and strict owner preservation then pass.
- Generic native Preferences passed 13 assertions with normal exit and the
  original 110/120/5-second bounds, in
  `build-toolbar/artifacts/native/gacui-preferences-http-39ba210641444e57a9461977c7d836f0/`.
- The real `AegisubGac.exe` entry workflow passed 31 assertions, two GUI process
  launches/exits, default-profile runtime coverage and 12 captures, in
  `build-toolbar/artifacts/e2/gacui-entry-persistence-9b0269290a06457d9e28c1c118c59e1b-profile Ω space/`.
  Its `failures` array intentionally records 13 negative startup boundaries:
  each must exit exactly 2 with no visible window and no fallback runtime.
  These are expected error-path checks, not 13 acceptance failures.
- Complete headless options acceptance passed all seven parents and 21 fresh
  child phases under the unchanged 105/30-second outer/child bounds. The summary
  is `build-toolbar/artifacts/options-process-0bea063e5321473d90fda15406bacd25/summary.json`.
  These headless results do not replace native consumer acceptance.
- `test-aegisub` exited 0: 2,728 tests, 2,682 passed, 46 skipped, and zero
  failures/errors/disabled. Skips are not passes. The actual XML is
  `build-toolbar/tests-runtime/toolbar-full-results.xml` (timestamp
  `2026-10-16T18:16:47.466`).
- All seven actual changed CPP translation units completed whole-TU, full-rule
  clang-tidy with exit 0 and no timeout using the separate Ninja compile
  database. Exported YAML contains 2,119 primary diagnostic records; 82 overlap
  owned changed lines against the **combined HEAD diff**, including staged WIP.
  Owned changed-line `modernize-*` and `performance-*` counts are both zero.
  This is not warning-free: 81 readability diagnostics and one existing partial
  aggregate initializer diagnostic remain. The seven YAML/logs, provenance,
  results and `owned-diagnostics-summary.json` are under `build-toolbar-tidy/`.
  Changed-line clang-format and both PowerShell parser checks also pass.

Representative original BMPs for zero size, wide 64, collapsed hidden layout
and restored 24 were inspected by the primary reviewer, with additional visual
screening of startup and the native Preferences form. This does not claim
pixel-exact wx parity or visual inspection of every capture. At this validation
handoff, no commit, push or main-branch integration had been performed; the
worktree is retained for review.

## Retained failures and limits

The earlier `c7b7d65f0df044f3b13ad1a1234c0d8e` native attempt recorded the formal
cases but failed before completing the consumer supplement; its false consumer
and normal-exit flags remain a failure, not a partial overall pass. Its exact
Blank command-entry cause is not retroactively established. Current direct
input callbacks and real source generations supply new positive evidence;
unrelated factory counters are not reused as proof of non-execution.

Post-recovery failures are separately retained under
`readiness-20261016/native-attempt-1`, `native-attempt-2` and `native-attempt-3`:
the cancellation token's PowerShell dynamic-scope collision; a wide geometry
state with three realized rows followed by four during capture; and the stale
pre-request waveform viewport during live cursor follow. Each causal repair
was followed by a fresh frozen build/native attempt. No failed run is counted
as current acceptance, and the row/caret/selection/history oracles were not
weakened to obtain the passing run.

Earlier zero-image capture returned Direct2D `0x88990027`; the local zero-area
image policy and synchronous workspace remeasurement now pass zero capture and
the subsequent 0-to-16 transition. No SDK renderer was changed; capture-helper
changes only add stage/HRESULT diagnostics. Other earlier build/setup failures
and their evidence remain retained rather than being reported as passes.

Active subtitle-load cancellation while hidden still lacks a controlled
slow-loader gate in the HTTP fixture. Its relocated control is source-reviewed,
not an E2E pass. Other DPI values, pixel-exact wx parity and an applied enormous
`INT_MAX` allocation are not claimed; `INT_MAX` is a valid cancelled draft only.
No CDB session or dynamic debugger verification was performed.

## Focus and input-phase evidence

The Preferences modal disables its owner and clears logical child focus in the
pinned SDK. The formal hide/Cancel case therefore checks strict cleared-focus
preservation rather than unconditionally expecting body focus. The separate
Toolbar-only Ctrl+Shift+F12 supplement establishes actual toolbar-button focus
by press/drag-off/release, changes only the option through its real subscription,
and proves hide moves that focus to the visible body with complete owner and
playback preservation. It is not described as Preferences transaction coverage.

Intentional body input is separately modeled. Native Type and Space update the
selected ASS events and real history through the existing edit pipeline; default
Enter commits the valid timing draft and navigates to row 2, rather than
inserting a newline. The AutomationService `KeyPress` command sends key-down/up
only; `Type` supplies the separate character phase. The supplement retains the
key-only Space proof and then sends exactly one U+0020 through `Type` within its
existing deadline. Its current `ToolbarConsumerFocusSupplement.json` reports
`status=passed` with Type, Space and Enter evidence. Enter intentionally changes
the active row/media timing context, so post-Enter playback preservation is not
claimed. Earlier partial consumer evidence is not combined into this pass.
