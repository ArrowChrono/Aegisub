# GacUI EBU STL export options

## UI and settings contract

The XML `ez:Layout` form preserves the choices and settings mappings from
`src/dialog_export_ebu3264.cpp` and `src/ebu_export_settings.h`.

| Left column | Right column |
| --- | --- |
| TV standard: six radio choices | Text encoding: six radio choices |
| Time codes: HH:MM:SS:FF and inclusive out-times | Maximum line length and four wrapping choices |
| Display standard: three radio choices | Translate alignments |

Only OK and Cancel are actions. The existing Bandai sponsorship label is retained.
Observable properties own radio exclusivity, validation and OK availability.
Left-column groups use `ez:Top` so leftover table height does not expand the last
Display radio row. NumericSpinner buttons are attached to the line-length editor.

Time code validation is four two-digit ASCII groups separated by colons. Each
permits 00..99, matching the wx format validator; no new FPS-dependent limits or
rounding policy are introduced. Invalid input remains editable with OK disabled.

Maximum line length uses NumericSpinner: range 10..99, default and empty default
42, step 1, zero decimal places. Initial saved values are clamped for display as
in Windows wx SpinCtrl. Editing follows the approved shared-control policy:
invalid nonempty values are rejected rather than silently clamped, and confirming
an empty field commits 42. This is not complete wx SpinCtrl input equivalence.
Invalid persisted radio indices require a valid selection before confirmation.

## Export integration and lifecycle

The dialog owns an initial settings copy and returns an optional result; it does
not save options. Cancel, Escape and caption Close return no settings. The Gac
export helper supplies a local EBU writer subclass only when the actual format
is EBU and an interaction callback is supplied. No global format registration or
shared conversion algorithm is changed.

The stop-aware worker/UI bridge loads settings, creates the modal and saves
confirmed settings on the GUI thread. Like wx, confirmation saves before
conversion: subsequent conversion/write failure does not roll back confirmed
options. Cancellation reaches the existing writer's pre-output UserCancel path.

The export owner remains disabled while the modal child is open. Destruction
invalidates both activation scopes, requests worker stop, destroys the child and
joins the worker. The pending optional reply uses a stop-aware wait, so teardown
does not require a callback from a destroyed dialog. Deferred completion checks
weak lifetime before accessing the host, and does not access the child after
invoking the moved completion callback.

This stop guarantee covers waiting for UI confirmation. It does not claim that
already-confirmed shared conversion or file I/O is forcibly interruptible.

## Representative native verification

The HTTP scenario uses the real File/Export and SDK Save dialogs on an owned
inactive desktop. It covers all radio choices, invalid and 99:99:99:99 timecodes,
integer/range validation, mouse step buttons and the keyboard Up route, endpoint
button disabling, empty-to-42 confirmation, Cancel without persistence, fresh
settings restoration, successful Unicode STL output and a real overlength error.

Output checks target meaningful fields, not file hashes or whole-file equality:
25 fps DFC, UTF-8 CCT, maximum line length, programme/first-cue timecodes, first
and final cue timings, Unicode text and comment exclusion. Actual STL output and
a small critical-field report are retained. The chosen offset 00:00:10:03 verifies
that the nonzero frame component reaches both the header and cue timings.

The failure scene confirms AbortOverLength with maximum length 10, then checks
that the real conversion error retains the confirmed settings without output or
owner history changes. Ordinary owner Close is correctly blocked by the modal.
A separate fixture-only F9 lifecycle action then disposes the live workspace;
normal bounded process exit verifies worker teardown and no unconfirmed Save or
output. This action is not a production menu or an emulated Cancel.

Fresh initial, changed, accepted and error captures are reviewed by the integrator.
The accepted 2026-10-08 run completed fifteen assertion groups with normal exit.
Its actual STL, critical-field report, native observations and screenshots are in
`build-gacui/artifacts/gacui-automation-export-http-894fa24e00d446358981dc75c2620e7e`.
The central targets are `AegisubGac` and `test-gacui-export-http`, using
RelWithDebInfo x64; the registered direct test is `gacui_export_http_smoke`.
The scenario has finite process/request deadlines and records normal exit; a
missing CTest target is an error, not a passing test. Reconfigure with
`AEGISUB_GACUI_AUTOMATION_TRIAL=ON` before building conditional automation targets.

Remaining native limits include bad persisted-enum recovery, IME and mouse-wheel
routes, confirmation/teardown races, other DPI, minimum-size and accessibility
coverage. They are not implied by normal layout, mouse/keyboard or output checks.

## Shared timecode repair

The old shared writer repeated the seconds field as the frame argument in both
cue-bias conversion and GSI TCP serialization. It was repaired separately in exp
commit `cd5359aeb`, then ported to Gac as `02b6dd617`. Independent backend field
checks cover multi-cue/extension blocks at 25 fps and a 29.97 drop-frame rollover,
with inclusive/exclusive ends. The existing EXACT conversion and other shared
framerate semantics remain unchanged.
