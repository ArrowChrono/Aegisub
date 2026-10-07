# GacUI Shift Times port

## Contract

The command is `time/shift`, with the existing main-toolbar icon and Timing
menu entry. Its window is generated from `resources/shift_times.xml`, using
`ez:Layout`. The host binds the generated controls to one `ShiftTimesSettings`
draft, following the existing Resample dialog ownership pattern.

The behavior reference is `src/dialog_shift_times.cpp`, including
`OnTimecodesLoaded`, `OnSelectedSetChanged`, `Process`, `Shift`, and the history
load/save methods. `src/command/time.cpp` supplies the command contract.

- Time and frame amounts, forward/backward direction, all/selected/onward rows,
  and both/start/end fields are independent settings.
- Frame input uses a Gac-only signed integer parser and the existing
  `shift_times_input.h` direction helper. The frontend parser mirrors wx numeric
  sign, leading ASCII whitespace, full-consumption and int-range rules without
  adding a wx string-runtime link dependency. Signed inputs are preserved;
  backwards reverses the supplied sign.
  Invalid or out-of-int-range frame amounts do not close or mutate the dialog.
- Time inputs use canonical ASS `h:mm:ss.cs` notation. Decimal separator keys
  navigate the masked value rather than inserting punctuation.
  The generated time control reuses the extracted Gac timing input policy;
  digit overwrite, caret limits, separators, Backspace/Delete, selection
  replacement and canonical clipboard validation are shared with the editor.
  Signs and normalized/noncanonical components are rejected before mutation.
- Time shifts pass existing Start/End through the same implicit centisecond
  conversion used by wx, and assignment retains `agi::Time`'s negative clamp.
  Frame shifts call `FrameAtTime` followed by `TimeAtFrame` with **START** for
  starts and **END** for ends. There is no extra ASS-storage projection.
- Start-only/end-only shifting may leave an inverted time range. The new
  document transaction intentionally does not use `ApplyTiming`, whose
  ordered-range validation does not match this wx operation.
- Selection-onward starts at the first selected row. History ranges describe
  contiguous selected blocks, not all affected rows. They are one-based,
  inclusive, matching the wx JSON schema.
- Time-zero closes without a document commit or shift-list history entry.
  Frame-zero still converts frame boundaries, commits, and records a shift-list
  entry. The two histories are distinct: `SubtitleHistory` supports Undo/Redo;
  `shift_history.json` supplies the dialog's reusable settings list.
- An accepted nonzero time shift or any valid frame shift is one document
  transaction. `EnsureHistory`, `UpdateHistoryBookmark`, and `RecordChange`
  reuse full `AssDialogueBase` snapshots, preserving IDs, exact stored times,
  selected identities and text bookmark. No shared timing/history arithmetic
  implementation was changed.
- Closing by OK, Cancel, Escape, or the window close button persists all six
  `Tool/Shift Times/*` options. Invalid frame text leaves the saved frame amount
  alone. History is newest-first, capped at 50, and uses the wx keys
  `filename`, `amount`, `is by time`, `is backward`, `fields`, `mode`,
  `selection`. Time history amounts are generated from parsed `agi::Time`,
  never raw strings. Filenames are basenames. Double-click recalls settings;
  frame history cannot enable frame mode without timecodes. Clear deletes the
  history file and clears the in-memory list.

## Live selection and timecodes boundary

The document previously exposed active-line and content notifications, but
changing only the selected set need not emit either. Shift Times must update
while it is open even when the active row is unchanged.

`selected_set_changed` is emitted only by `SubtitleDocument::ApplySelection`
when a handled selection plan actually changes `selected_rows`. It is emitted
after selection assignment, history bookmark update and revision advancement,
before the existing active-line notification. Both mouse and keyboard plans
share this one location. No-op or anchor-only plans do not emit it.

Its sole new subscriber lives in `EditorWindow::document_connections`, using
the existing signal Connection RAII lifetime. It checks that a Shift Times
dialog is open and calls only `ShiftTimesDialog::UpdateContext`. That method
changes the dialog's row-mode enablement and local draft, not the document,
grid, body editor or staged timing. It does not call `LoadEditor`,
`RefreshRows`, `DiscardTiming`, or any document edit. Thus selection tools can
retain their grid-only refresh behavior without this subscriber reloading a
draft. Editor destruction disconnects through the existing connection owner.

New/load/adopt/history restoration already publish content changes. The
existing content subscriber now also updates the open Shift Times dialog's
context. `RefreshVideoState` supplies current timecodes; losing them forces
time mode, and loading them enables frame mode without switching to it.
`RefreshState` also reconciles context through normal host refreshes. All
these calls affect only dialog enablement/draft.

## Representative HTTP E2E

Build target: `gacui-shift-times-windows-automation-smoke`.
CTest name: `gacui_shift_times_windows_http_automation`.

From the repository root, after building that target:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-windows-automation-smoke.ps1 `
  -Executable build-dir/RelWithDebInfo/gacui-shift-times-windows-automation-smoke.exe `
  -ArtifactsRoot build-dir/artifacts -Scenario shift-times -Transport http
```

The existing supervisor supplies a private inactive desktop, fake owned
clipboard and real HTTP `Controls`/`IO` service. Input is delivered to actual
native controls; their observed native host IDs and bounds are independently
matched against the Controls tree. The production toolbar command opens the
production dialog. F8 changes the fixture's supplied timecodes, F9 changes its
selected set, and F10 captures the actual dialog; these are explicit fixture
environment/capture hooks, not replacement shift implementations. F6/F7 seed
invalid/valid values into the owned fake clipboard; actual Ctrl+V uses the
production shared input policy. No global clipboard is touched.

The five-row ASS fixture includes a comment, Unicode, override tags, drawing,
karaoke, differing layer/actor/effect/margins, disjoint selected rows 2 and 4,
and untouched rows. The PowerShell oracle defines complete independent ASS
rows and raw millisecond arrays. At 25 fps, shifting a 5000/8000 ms selected
line by two frames expects **5060/8060**, not 5080/8080; a frame-zero start-only
shift expects **4980/8000**. These constants check the wx START/END boundary
contract rather than calling the production converter to compute expectations.

The scenario covers Cancel/reopen settings, disjoint time shifts, Undo/Redo
IDs and text bookmark, inverted start-only ranges, backwards end-only onward
clamping, time-zero/frame-zero differences, signed frame amounts and rejected
integer overflow, live timecode loss and selection removal/restoration, Clear,
and pristine normal owner shutdown. Added input checks cover digit-by-digit
overwrite, terminal append rejection, Backspace/Delete, separator navigation,
selection replacement, valid/invalid native paste, nondestructive Cut, Enter,
real first-history-item `LeftDbClick`, Escape and native window close option
persistence. History geometry comes from the actual visible list item style
and is matched to the native Controls composition tree before double-click. It writes request/response transcripts,
owned state snapshots, a real BMP, `result.json`, `supervisor.json`, and
`fixture-result.txt` beneath the requested artifacts directory. The supervisor
has an 85-second process-tree deadline, a 75-second scenario deadline,
5-second requests/state waits, and CTest has a 95-second finite total timeout.

## Source-only verification status

This lane generated the XML with the existing GacGen into its own temporary
build directory, checked the six fresh generated source files and absence of
`Errors.txt`, formatted new C++ sources using the repository style, parsed both
PowerShell files, and checked the patch for whitespace errors.

**No C++ target was built, no HTTP E2E was executed, and no visual/native UI
acceptance was performed in this lane.** Resource generation verifies XML/code
generation only, not runtime behavior. Central integration must build affected
targets, run the full C++ suite for the notification boundary, run clang-tidy
on changed C++ sources, execute the named HTTP E2E and inspect its artifacts.
History recall is included in the authored native scenario but is still unrun
in this lane. VFR conversion and 50-entry rollover are not covered by this
scenario and remain explicit central acceptance items. No dependencies, vendor contents, central build directory, or shared
time arithmetic were changed.

## Shared input extraction and declarative scope

New policy-file ownership is `src/ui/gacui/timing_text_input.h/.cpp`. The lane
extracted the existing `ParseEditorTime` (now `ParseTimingText`), overwrite
parser, character handling, Backspace/Delete and clipboard handling from
`EditorWindow`. The editor still decides focus and suppressed command chars;
the shared adapter retains the existing Ass/Exact/Frame and configured Insert
Mode branches. No core time conversion, storage projection, or arithmetic was
changed. Shift Times calls the same adapter with ASS display mode. Canonical
history recall uses the same parser as entry and clipboard validation.

The source change crosses the editor UI boundary, so central acceptance must
also exercise existing editor timing input in ASS and exact modes, Frame-mode
paste behavior, and both configured Insert Mode settings. Resource generation
and PowerShell parsing cannot establish those behaviors.

The XML now owns `timeInput.Enabled-bind="byTime.Selected"` and
`frameInput.Enabled-bind="byFrames.Selected"`; the duplicate C++ enabled
assignment was removed. Radio exclusivity and external selection/timecode
policy remain in the existing host-owned scalar draft: a reflection-backed
view model would duplicate this small document/media boundary without
eliminating its listeners or persistence lifecycle. This is XML declarative
enablement plus host policy, not a claim of a complete reflected MVVM port.
## Integrated acceptance

The normal RelWithDebInfo application and affected producers build. Actual
construction corrected the initial ez outer-track and shared-track layout;
resource generation alone had not validated those runtime rules. The time field
now processes clipboard/delete and Enter/Escape through the existing key-down-only
shortcut adapter before SDK default text handling. The manager is released while
the host remains alive, and Shift open/pending joins the owner command guard.

The representative HTTP scene passes with normal process exit and an actual
reviewed form bitmap. It covers digit/terminal overwrite, Backspace/Delete,
separator and selected-text input, owned legal/illegal clipboard, history first
item native double-click recall, Enter/Escape/native close, persisted settings,
all/selected/onward time operations, inverted start-only ranges, negative clamp,
time-zero/frame-zero, signed overflow rejection, 25fps START/END conversion,
Undo/Redo, complete ASS event/identity/bookmark oracles and history clearing.
Virtualized history item geometry is published only after the actual item is
attached with positive bounds; the original five-second interaction deadline
and native tree/bounds assertions remain unchanged.

Selection-empty listener coverage uses the real Select Lines document operation
from the fixture's explicit F9 hook. Ctrl-clicking the final selected row cannot
produce empty selection under the existing grid policy; that policy was not
changed to satisfy the scenario. F8 similarly supplies timecode context through
the existing host callback. These are listener-boundary fixtures, not proof of
real decoder/timecode file loading in the Shift scene.

Captured evidence: build-gacui/artifacts/gacui-automation-shift-times-http-a7079f5569574610b579c0927447d566.
The registered Shift HTTP, Editor, Timing, Hotkey and Select Lines gates pass.
The fresh real-media workflow also passes, including its existing ASS/Exact,
Frame paste and both Insert Mode input paths after the shared UI extraction.
An additional native row-clipboard probe fails before its target launches: the
host rejects creation of its isolated named Window Station with error 5. Its
failed result is retained; no fallback to the user's interactive clipboard is
used. This environmental prerequisite is not reported as a passed test.

The freshly rebuilt full C++ gate reports 2825 cases, 2789 passes, 36 existing
skips and zero failures/errors. Six changed CPPs ran separate-database static
analysis; new own modernize/performance findings were corrected. The core time
arithmetic, Exact duration and grid projection remain unchanged.

VFR, 50-entry history rollover, Help, open-dialog owner destruction and pending
close/reopen races remain outside this representative acceptance. Failed
construction/input/fixture artifacts retain separate source and producer
identities; none is substituted for the accepted final run.
