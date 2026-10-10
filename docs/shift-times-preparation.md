# Shift Times preparation boundary

## Status

E3 calculation reuse is implemented and accepted in exp and Gac. Its separate
prerequisites repair checked frame/time conversion and wx atomic failure.
`PrepareShiftTimes` now provides the detached calculation used by both hosts;
`docs/shift-times-plan.md` defines the implemented API and ownership contract.

The accepted failure policy is: an unrepresentable result reports an error,
leaves the original dialog and input available for correction, and changes no
subtitle or shift history. Representable negative times still clamp to zero.
Valid-input rounding, selection semantics and save ordering remain unchanged.

## Current arithmetic and ownership

Both hosts convert each affected `agi::Time` to its existing centisecond-rounded
integer before shifting. They construct the resulting time without a second
rounding pass. Untouched endpoints keep their original raw milliseconds.

These arithmetic examples were independently derived; actual runtime coverage
is recorded in the acceptance sections below:

| Raw start/end | Operation | Expected raw start/end |
| --- | --- | --- |
| 105 / 205 | +7 ms, both | 117 / 217 |
| 105 / 205 | +7 ms, start only | 117 / 205 |
| 105 / 205 | -200 ms, both | 0 / 10 |
| 105 / 205 | 0 frames, 25 fps | 100 / 220 |
| 105 / 205 | +1 frame, 25 fps | 140 / 260 |
| 105 / 205 | 0 frames, VFR 0/40/100/160/240 | 130 / 200 |
| 105 / 205 | +1 frame, same VFR | 200 / 270 |

Time-zero closes without subtitle commit or history insertion. Frame-zero still
converts through the distinct START/END boundaries and follows the commit and
history path. One-endpoint shifts may produce inverted ranges; this extraction
must not normalize them. Comments participate like other events.

Mode 0 affects all events, mode 1 only selected events, and mode 2 every event
from the first selected event onward. Selected blocks describe the original
selection as one-based inclusive ranges, not all affected rows. File/UI event
order must be retained; no chronological sorting belongs here.

Hosts parse input and apply direction once. The history amount is the original
signed amount before direction; backward INT_MIN remains rejected. Widget text,
localized labels and history codecs do not enter the calculation. wx still
saves preferences in the dialog destructor, including after Cancel. Successful
publication retains Commit, history save, then close. History I/O failure after
publication remains a distinct warning, not a timing rollback.

## Why the prerequisite is separate

Before the prerequisite fix, wx added signed integers and wrote each row immediately. Its old helper
dates to `0c4eb020a4`, but its parent already has unchecked addition; this hash
must not be presented as the original introduction of the overflow.

The old Gac adapter widened outer additions, but checked time only after `TimeAtFrame` had
already returned an int. This cannot detect internal multiplication overflow,
neighbor adjustment, midpoint overflow or narrowing. A frame index that fits
int does not establish that its conversion was safe. At ordinary 25 fps,
frame 10,000,000 should map to 400,000,000 ms, although multiplication with the
stored default denominator can overflow int64 before producing that result.

The prerequisite uses explicit checked conversion inside Framerate, preserving
the original formulas, signed truncation, timecode table and v1 `last` phase.
It must not replace mapping with average FPS or normalized fractions. Existing
legacy consumers are outside this isolated opt-in contract. Check final public
results rather than narrowing intermediate neighbors: at 1000 fps, the previous
exact neighbor of START at INT_MIN is below INT_MIN while the resulting midpoint
is still representable. No Exact-duration or grid-projection repair belongs here.

## Shared result

`PrepareShiftTimes` consumes ordered `ShiftTimesLine` snapshots, selected flags,
numeric directed amount and mode/fields in `ShiftTimesParameters`, and the actual
Framerate. Its `ShiftTimesPlan` returns row timing edits and original-selection blocks.
It owns no dialogue pointers, options, history files, undo state or windows.
All calculations must finish before the host publishes any endpoint.

Zero-time early close, user-facing exceptions, preferences, history amount and
document publication remain host responsibilities. Frame-zero must never be
converted into an amount-based no-op. Keep existing host commit policies rather
than adding revision/history behavior to the pure helper.

## Existing acceptance and necessary additions

The existing Gac Shift HTTP scene exercises discontiguous selected shifts,
selection-onward end-only clipping, start-only inverted ranges, comments and
complete metadata, undo/redo/bookmarks, time-zero versus frame-zero, 25 fps
boundaries, signed input validation, terminal numeric history, Clear/load/save
failures and unavailable timecode/selection controls.

The initial review identified these requirements beyond UI state checks:

- A late-row arithmetic failure after earlier representable candidates must
  leave the complete document, revision, undo/redo and history unchanged.
  Correction should publish exactly once from the same dialog.
- A representative All-mode shift must check every event, including comments.
- VFR START/END calculations need independent literal results, not merely CFR
  behavior or a runtime oracle that calls the helper under test.
- Sub-centisecond raw endpoints and untouched fields need explicit coverage.

Live selection/timecode UI updates are not evidence of a stale-document guard.
Do not claim that coverage without a corresponding observable scenario.

Use fresh bounded E2E artifacts and actual window captures. Any necessary new
calculation unit tests must precede their implementation. Import only the
specific exp fix commits, not unrelated concurrent work from exp.

## Prerequisite evidence

exp commits `92c733622` and `20e409969` provide additive
`CheckedFrameAtTime` / `CheckedTimeAtFrame` methods and detached wx publication.
The methods accept int64 input and check final int results; their internal
int256 arithmetic permits wide neighbors before midpoint calculation. Shift
Times separately requires the shifted frame to fit int. Legacy methods remain
unchanged. Boost.Multiprecision is a header-only manifest dependency, not a new
runtime library.

exp accepted 2,778 C++ tests with two conditional skips and zero failures.
The fresh native scene in `tests/gui-automation/shift-overflow-native.md`
checks time/frame rejection, late-row atomicity, same-dialog correction, scopes,
comments, selected blocks, zero-time/frame distinctions and raw untouched fields
with full ASS/history oracles and normal exit. An initial file-picker driver
identification failure remains a failed artifact, not acceptance.

The expanded Gac HTTP scene first accepted nonuniform VFR literal results and
late-row All-mode time failure, preserved document/history/undo state, then
corrected the retained input through actual native focus and owned clipboard
paste. The actual SDK error image is fixture callback observation routing;
it does not prove production application error presentation. Two initial
fixture failures (duplicate dialog titles and missing input focus) were corrected
without widening window matching, changing parser behavior or relaxing timeouts.

A subsequent ten-million-frame scene against the legacy Gac adapter fails with
both affected rows clamped to zero instead of the representable literal results
400004980/400007980 and 400012980/400015980. This establishes why widening only
the outer addition is insufficient. Its rejected baseline is retained in
`build-gacui/shift-checked-frame-baseline-http.log`. Checked integration changes
only the two conversion calls, not filtering, time-zero policy, frame-int limits,
preferences or publication ordering.

The fresh checked Gac run passed `gacui_shift_times_windows_http_automation`
in RelWithDebInfo with all original and expanded assertions and normal exit.
Its result is in
`build-gacui/artifacts/gacui-automation-shift-times-http-70b0cb0ea2a74b0cbe968e70b3dbd6f7/result.json`.
Primary review inspected both actual Shift Times dialog images and the SDK
overflow-error image from that run. Full C++ acceptance has 2,822 passes,
23 conditional skips and zero failures in
`build-dir/shift-checked-frame-cpp-results.xml`, using configured runtime fixtures
and a 180-second limit. The changed adapter/fixture passed full-rule static
analysis without new modernize/performance findings. Automation trials were
restored OFF and production AegisubGac rebuilt.

Those checks accepted the prerequisite fixes and checked Gac integration before
the pure preparation extraction accepted below.

## Pure preparation acceptance

The helper landed in exp as `d49927ec4`, then was cherry-picked into Gac.
Both hosts pass complete ordered timing/selection snapshots and publish only
the returned edits. They retain input parsing/direction, original history
amount, preferences, error presentation and their existing commit policies.
Neither adapter adds an `edits.empty()` no-op guard. Gac retains affected
identities, bookmark/history mutation and `RecordChange`; wx retains Commit,
history save and close.

Six necessary calculation tests were written before implementation. They
exercise raw partial endpoints and clipping, all scopes with disjoint original
blocks, time-zero/frame-zero, literal VFR and large representable CFR results,
late failure with unpublished candidates and invalid parameters/reference.
Raw endpoint checks fill a real gap: ASS serialization can hide milliseconds.
Independent source/arithmetic review found no material discrepancy. Empty
input/selection helper behavior is source-reviewed, not a new executed test.

- exp RelWithDebInfo: Aegisub and gtest-run built; full C++ has 2,784 passes,
  two conditional skips and zero failures within a 180-second limit in
  `build-dir/shift-preparation-e3-cpp-results.xml`.
- Fresh native wx acceptance is in
  `build-dir/artifacts/shift-preparation-e3-native/result.json`. It covers complete
  ASS/history, comments/scopes/blocks, time/frame rejection and same-dialog
  retries, zero distinctions, raw untouched endpoints and normal exit. Primary
  review inspected current error, retained-input, raw Exact-editor and final
  saved-result images.
- Gac RelWithDebInfo: full C++ has 2,828 passes, 23 conditional skips and zero
  failures within a 180-second limit in
  `build-dir/shift-preparation-e3-cpp-results.xml`.
- `gacui_shift_times_windows_http_automation` passed in 27.48 seconds; the fresh
  result is in
  `build-gacui/artifacts/gacui-automation-shift-times-http-ff33c10c5f82454083d9e8f8869085c3/result.json`.
  Every existing assertion remains, including VFR, ten-million-frame results,
  late-row failure, retained-dialog correction, metadata, Undo/Redo, numeric
  terminal history and history I/O failures. Primary review inspected the actual
  standard/terminal dialog images and SDK fixture error image. The latter remains
  an observation seam, not production application error-UI coverage.

The first Gac extraction run failed in the existing F9 selection-clear fixture:
`331e28637c` left SearchReplaceSettings scalar fields uninitialized, exposing
`Bad field for search`. The query is now initialized as text/all with false
Boolean flags. This is a separate fixture bug fix, not a shared search change or
weakened selection oracle. The failed artifact and
`build-gacui/shift-preparation-e3-http.log` are retained.

Full-rule clang-tidy succeeded through separate compilation databases for the
new helper/tests, wx adapter, Gac adapter and corrected fixture, with no new
modernize/performance diagnostics. Automation trials were restored OFF and
production AegisubGac rebuilt. No new worktree/build cache or hash manifest was
created. E4 override preparation remains a separate boundary review.
