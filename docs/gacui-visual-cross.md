# Cross / Standard visual tool

## Scope and ownership

This batch follows the text foundation at Gac `394b099703` and exp `883dd459fd`.
It adds the existing Standard toolbar button and `video/tool/cross` command to
Gac, using the default Video-context A shortcut. `None` remains a programmatic
off state, and startup still uses `None`. The coordinate font size preference
is editable; global visual-tool Autohide remains deferred.

`visual_tool_cross_shared` owns coordinate formatting, batched cross drawing,
label placement and the complete translation plan. Both wx and Gac use it.
wx retains its native live edits, original text renderer and history boundary.
Gac retains immutable snapshots, document revision checks, Final presentation
and actual-drawn admission. No Skia visual backend is maintained by this batch.

Cross spans the full logical canvas, including letterbox space, in one inverted
white line batch. Inversion ends before drawing the bold, white, outlined
Verdana coordinate label. The coordinate font uses integer sizes 6–72, default
12. Label placement uses its measured extent and the canvas quadrant; it is not
clamped to the video rectangle.

Coordinate conversion uses the actual logical allocation and rendered video
rectangle. A displayed video wider than the script uses three decimal places
with trailing zeros removed; all other widths truncate toward zero. This rule
also applies to ASS writes. Shift mirrors only the label about the video
rectangle; the crosshair and double-click target remain at the real pointer.

Hover works without an active or visible subtitle and never captures, selects
or edits. Leave hides both rays and label. Playback allows coordinate feedback
but rejects edits. The host retains the last valid hover across document resets
so parked-pointer Undo/Redo does not erase feedback. The hidden native cursor
is owned by the video pane and is released on Leave, pan, tool change, owner
transfer and destruction; color picking temporarily owns its own cursor.

Double-click needs a visible active row and a nonempty selection, but no prior
press. The active row may be unselected. Its base position or move start anchors
the translation of every selected row, including hidden/comment rows. Position,
both move endpoints and existing origin move together; clips and positive move
timings remain intact. The full batch is validated before any source mutation.
Replacement tags retain the existing remove-and-append `SetOverride` ordering;
only exact canonical text equality is a no-op.

## Validation record

Artifacts are under `artifacts/visual-cross-port/`; exp CPU evidence is under
`build-dir/visual-cross-port/` in the exp checkout. Failed attempts remain
available alongside corrected runs. `final-source.patch` and
`final-receipt.json` bind the tested source delta, key executable identities,
configuration and successful functional runs. The receipt records the original
wx Draw/Frame comparison and failed driver teardown separately from the later
successful fixed-driver closure.

Completed CPU validation on 2026-11-09:

| Configuration | Result |
|---|---|
| Gac RelWithDebInfo, full C++ suite | 2,940 executed; 2,928 passed; 12 skipped; 0 failed |
| exp RelWithDebInfo, full C++ suite | 2,942 executed; 2,940 passed; 2 skipped; 0 failed |
| exp focused Cross CTest | 12 Cross tests plus one setup passed |
| Coordinate font persistence | Three fresh processes passed |
| Coordinate font native Preferences | Ten cases passed, with normal exit and exact configuration checks |
| Native visual tools, OpenGL | 25/25 passed |
| Native visual tools, forced compatibility pipeline | 25/25 passed |
| Native visual tools, actual libplacebo | 25/25 passed |
| Workspace small commands, docked/detached | 5/5 passed |
| Changed C++ static analysis | No new modernize/performance warnings; readability warnings retained |

The final playback-denied edit extension also passed on OpenGL and libplacebo,
25/25 each. Forced compatibility passed the preceding 25-case scenario against
the same product source; the later additional denial assertion was not rerun in
that configuration. Eight native visual-tools starts were used in total,
including all retained failures.

Functional acceptance is complete. The four-case wx rendering comparison meets
the unchanged thresholds. A subsequent bounded two-start continuation also
completed both drivers with successful DPI restoration and exit zero, as
recorded below. The earlier failures remain failures. The independent final review found no further concrete correctness
issue after the two host-state fixes; its scope and execution limits are in
`artifacts/visual-cross-port/review.md`.

| Requirement | Evidence |
|---|---|
| Canvas rays, actual label pixels, Shift, font size, Leave, empty selection, playback state, pan/zoom and simulated DPI | `VisualToolsNativeCrossHoverUsesFullCanvasLabelsAndNativePixels` |
| Hidden selected rows, move starts/times, origins, untouched clips, exact Undo/Redo and parked-pointer feedback | `VisualToolsNativeCrossDoubleClickTranslatesHiddenRowsAndExactHistory` |
| Reject late edits before the current Final is drawn | `VisualToolsNativeCrossRejectsLateDoubleClickBeforeFinalDraw` |
| Standard button, Video A, body focus isolation, guards and docked/detached cursor ownership | `SmallCommandsCrossStandardAndDefaultKeyUseOwnedVideoFocus` |
| Integer limits and invalid input | `CoordinateFontRejectInvalidPartitions`, `CoordinateFontInclusiveBoundsAndStepClamp` |
| Apply/Cancel/OK/Restore and persistent reopening | `CoordinateFontApplyExactlyOneKey`, `CoordinateFontCancelPreservesBytesAndOwner`, `CoordinateFontOKPersistsAndCloses`, `CoordinateFontRestoreNoPreservesDraftAndBytes`, `CoordinateFontRestoreYesPersistsDefault`, `CoordinateFontReopenRestoredDefaultAndOwner` |

Each renderer also records two passes over twelve hover coordinates. Source
uploads, subtitle uploads and accepted ASS frames remain unchanged. The warm
native dispatch-through-observed-draw P95 was 1.3173 ms for OpenGL, 1.5540 ms
for forced compatibility and 2.9929 ms for libplacebo in these bounded runs.
These are twelve-sample observations including test dispatch and polling, not
a regression ratio, GPU-completion latency or physical input-to-scanout result.
Full raw timings and cold samples remain in `native-summary.json` and the
per-run TSV files.

## Failures and corrections

- Initial test compilation exposed mixed integer/float `Vector2D` arguments and
  diagnostic string conversions. Corrections preserved values and assertions.
- Three shared test expectations incorrectly retained replacement tags in their
  original positions. The existing wx/shared `SetOverride` contract removes and
  appends them. Expected complete strings and the true no-op fixture were
  corrected against that established behavior.
- The first native label oracle divided rounded physical extents by nominal DPI.
  Its `862×469` logical allocation had `1078×586` physical pixels; using the
  actual allocation ratio fixes that independent mapping without tolerance.
- The next native run passed the hover scenario but inherited a narrow viewport
  from the preceding simulated-DPI case. Integer Cross writes were correct.
  The fractional double-click scenario now establishes and verifies its own
  wide viewport before recording a baseline.
- Static review found missing playback hover and parked-pointer history
  feedback. Native assertions were written before fixing the Gac host state.
- The workspace fixture still used enum ordinal as toolbar index. Cross is
  appended to preserve enum values but occupies Standard's first button.
  The fixture now uses the explicit checked mode mapping and retains its
  independent visual-order assertions.
- The playback-denied extension initially nested the SDK's composite DbClick
  command under an explicit button-down. Gac requires a released button because
  DbClick already emits its own press/release sequence. Separate Down/Up followed
  by the complete DbClick preserves each assertion and passes. No product change
  was needed for this fixture error.

The earlier text batch's accepted wx timing difference is not an exception for
this batch. Cross uses the actual live Draw path, so a symmetric
`video_display.tool_live.draw` scope was added to both the frozen old baseline
and candidate, covering preparation, drawing and Finish. The performance report
owns the bounded sampling protocol and all successful or failed measurements.
The initial attempt stopped after three unsuccessful starts. Following the
user's continuation, four additional starts were fixed in advance, for a
cumulative maximum of seven; all seven and their exact driver sources remain
available. Starts one through five failed before measurement or during the
bounded debugger handoff. Sending a distinct native mouse coordinate did not
resolve the invalid hover, so duplicate-motion suppression alone is not a
proven root cause. Native uncaptured hover delivery remains unverified.

The final pair uses the existing observed synthetic wx motion boundary to
set hover. Both variants use the same driver and the real wx window's paint,
live Draw and full-frame paths. Native click and content zoom, full-canvas
cross pixels, label pixels, unchanged ASS/history, no capture, and unchanged
source/frame uploads remain asserted. This is a rendering-cost comparison,
not physical or native-hover input latency.

Each case has 16 warmups followed by 192 measured redraws. Every request has
exactly one live Draw and one Frame event. P95 values in milliseconds:

| Case | Baseline Draw | Candidate Draw | Draw cap | Baseline Frame | Candidate Frame | Frame cap |
|---|---:|---:|---:|---:|---:|---:|
| Top left, window zoom 100% | 0.0668 | 0.0705 | 0.0768 | 16.3919 | 16.4116 | 18.03109 |
| Top right, window zoom 50% | 0.0789 | 0.0750 | 0.0889 | 16.3996 | 16.4573 | 18.03956 |
| Bottom left, content zoom | 0.0743 | 0.0799 | 0.0843 | 16.4184 | 16.4449 | 18.06024 |
| Bottom right, letterbox | 0.0746 | 0.0749 | 0.0846 | 16.4003 | 16.4359 | 18.04033 |

All four Draw and four Frame comparisons meet the original
`max(baseline × 1.10, baseline + 0.01/0.05 ms)` limits. No prior exception is
carried over. These are observations on this machine and configuration,
not a guarantee across GPUs, platforms or future workloads.

Both product hosts exit normally with code zero after all six scenario checks.
Both driver processes exit one afterward: lazy initialization of WPF's
PresentationCore changes the driver's process DPI default while a thread DPI
lease is active, so restoring the inherited prior context no longer compares
equal. A separate two-process probe, creating no HWND or Aegisub process,
reproduces late-initialization mismatch and confirms that initializing WPF
before acquiring the lease restores equality. Measured intervals precede
disposal and retain the active per-monitor-v2 thread context. The failure is
retained as a driver-lifecycle defect; the recorded runs are not relabeled green.
Its corrected driver was not rerun within that original seven-start budget.

The subsequent Cross/Shear completion request authorized a separately bounded
two-start closure on 2026-11-09. Starts eight and nine used the retained
instrumented reference and Cross candidate with the corrected early
PresentationCore initialization. Both hosts and drivers exited zero, restored
the prior DPI context, and passed all six case groups. All eight paired images
were RGB-identical. The same 16 warmups, 192 samples and original thresholds
produced these independent results:

| Case | Baseline Draw | Candidate Draw | Draw cap | Baseline Frame | Candidate Frame | Frame cap |
|---|---:|---:|---:|---:|---:|---:|
| Top left, window zoom 100% | 0.0899 | 0.0826 | 0.0999 | 16.3753 | 16.4445 | 18.01283 |
| Top right, window zoom 50% | 0.0932 | 0.0932 | 0.1032 | 16.4076 | 16.3676 | 18.04836 |
| Bottom left, content zoom | 0.0934 | 0.1000 | 0.1034 | 16.3967 | 16.3694 | 18.03637 |
| Bottom right, letterbox | 0.0899 | 0.0938 | 0.0999 | 16.4479 | 16.4310 | 18.09269 |

Draw and Frame each pass 4/4. The full closure report is
`artifacts/visual-cross-port/perf-closure-report.md`, with raw evidence and
`perf/comparison-closure.json`. This closes the driver initialization defect;
it does not resolve the separate native-hover injection limitation.
The combined Shear consumer suite subsequently retained all Cross cases and
passed 29/29 on OpenGL, forced compatibility and actual libplacebo.

Physical keyboard/mouse input, real movement between monitors, other GPUs,
Linux and macOS remain outside this Windows native automation run. Synthetic
owned-window input and simulated DPI are identified as such.
Playback coverage sets the real host playback status; it does not establish
concurrent decoder throughput. The history scenario invokes the document
history boundary; the separate workspace case verifies A-key routing.
Static test-quality review identifies one remaining low-priority partition:
negative viewport extents are rejected by production's positive-size check but
have no dedicated unit input. Zero and nonfinite extents are covered. No new
unit test was added after implementation, following the repository's test-first
restriction.
