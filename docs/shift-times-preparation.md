# Shift Times preparation boundary

## Status

E3 calculation reuse is in preparation, not implemented or accepted. Its
exp-first prerequisite addresses checked frame/time conversion and wx atomic
failure in two independent commits. Those fixes have been imported into Gac;
the checked Gac adapter is verified separately before extracting calculation.
No result here constitutes runtime verification of the proposed shared interface.

The accepted failure policy is: an unrepresentable result reports an error,
leaves the original dialog and input available for correction, and changes no
subtitle or shift history. Representable negative times still clamp to zero.
Valid-input rounding, selection semantics and save ordering remain unchanged.

## Current arithmetic and ownership

Both hosts convert each affected `agi::Time` to its existing centisecond-rounded
integer before shifting. They construct the resulting time without a second
rounding pass. Untouched endpoints keep their original raw milliseconds.

Examples derived from this contract, not claimed executed results:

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

wx adds signed integers and writes each row immediately. Its current helper
dates to `0c4eb020a4`, but its parent already has unchecked addition; this hash
must not be presented as the original introduction of the overflow.

Gac widens the outer additions, but checks time only after `TimeAtFrame` has
already returned an int. This cannot detect internal multiplication overflow,
neighbor adjustment, midpoint overflow or narrowing. A frame index that fits
int does not establish that its conversion was safe. At ordinary 25 fps,
frame 10,000,000 should map to 400,000,000 ms, although multiplication with the
stored default denominator can overflow int64 before producing that result.

The prerequisite must use explicit checked conversion inside Framerate, preserving
the original formulas, signed truncation, timecode table and v1 `last` phase.
It must not replace mapping with average FPS or normalized fractions. Existing
legacy consumers are outside this isolated opt-in contract. Check final public
results rather than narrowing intermediate neighbors: at 1000 fps, the previous
exact neighbor of START at INT_MIN is below INT_MIN while the resulting midpoint
is still representable. No Exact-duration or grid-projection repair belongs here.

## Proposed shared result

After prerequisite acceptance, the helper should consume ordered raw timing
snapshots, selected flags, numeric directed amount, mode/fields and the actual
Framerate. It returns prepared row timings and original-selection blocks.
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

Missing calculation acceptance is not supplied by these UI state checks:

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

These checks accept the prerequisite fixes and checked Gac integration only.
The pure preparation interface above is still proposed; its test-first
implementation, host adaptations and acceptance remain the next E3 step.
