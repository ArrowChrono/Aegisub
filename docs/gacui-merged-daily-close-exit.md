# Merged daily and Close/Exit acceptance

> Evidence availability: some historical artifact paths in this document are no longer present at their original locations. See the [validation artifact index](gacui-validation-artifact-index.md) for the checked paths and archive locations.

## Outcome

**A2 executed the complete merged workflow successfully on 2026-10-24, but a
later static review found a popup-native identity evidence gap.** The tested
source is `06ad738eb` plus this test wiring and the bounded fixture correction
described below. The product behavior was not changed. The raw successful run
does not fully close ACCEPT-05: `Daily-Candidate` and `MergedDaily-FileMenu` used
the main-window HWND when claiming actual popup-native containment. The tested configuration was Windows
x64 RelWithDebInfo, with entry automation and Skia audio enabled; it does not
certify later B/C integration.

The worker reported all nine exact markers in the requirement matrix, in order,
`failures=[]` and `normal_exit=true`. Worker time was **33.272 seconds**, CTest
**35.09 seconds**, and the outer invocation **35.1788 seconds**, within the
unchanged 300/310/325-second boundaries. A1 remains failed. The A allowance is
now **2/2 consumed**, with no remaining authorized A invocation.

| Normal lifecycle | Process ID | Exit |
| --- | --- | --- |
| `daily-edit`, actual File Close | 69480 | 0 |
| `daily-restart`, actual File Exit | 110272 | 0 |

Closeout confirmed zero remaining owned processes and zero listeners on port
8932. The same profile and real saved document were used across both lifetimes;
restart restored maximized state. Main-agent visual review inspected the actual
pending-Preferences and maximized-restart captures.

Independent readback compared **all 134946 PCM payload bytes** with source
samples `[882,68355)`: all 67473 mono 16-bit samples at 44100 Hz matched. The WAV
file is 134990 bytes including its 44-byte header. Complete saved and restarted
ASS text matched; the final ASS retained the continued body edit and added the
intended `Restart 演者 🌏` actor. These checks supplement, rather than replace,
the live request/source/drawn and transaction assertions.

Successful workflow raw artifacts (not a complete popup-native proof):

```text
build-gacui-preferences-validation/artifacts/entry-merged-daily-close-exit/
  gacui-entry-persistence-8a4ce5dbda1a462197f91cbd028a56ef-profile Ω space/
    result.json
    supervisor.json
    daily-proof.json
    daily-saved.ass
    daily-restarted.ass
    daily-final.ass
```

The evidence root
`build-gacui-preferences-validation/artifacts/four-lines-20261024/` retains
`a-gui-02.xml`, `a-gui-02-result.json`, `a-gui-02-closeout.json` and
`a-independent-readback.json`. Source and executable identity are recoverable
from `a-source.patch`, `a-source-02.patch`, the frozen scenario snapshots and
`a-binary-binding.json` / `a-binary-binding-02.json`; the second binding records
the script-only correction without claiming a new product binary.

The actual `AegisubGac` build exited 0 in **241.2447 seconds**. The `main.cpp`
clang-tidy run consuming the changed observer exited 0 in **20.5998 seconds**:
zero new-observer warnings, but 121 existing header modernize/performance
warnings. This is not a warning-clean claim. Build and static receipts remain
`a-build-01-result.json`, `a-tidy-01-result.json` and `a-tidy-attribution.json` in
the same evidence root. No further build or GUI invocation was needed for this
result-document update.

## Scope and entry

This is test wiring for ACCEPT-05, not a new product feature. The initial product
baseline is `06ad738eb`, containing the accepted daily and Close/Exit merge
`f30af471a`. The runtime result above binds this scenario to that source. The existing
`-DailyWorkflow` remains its original seven-stage workflow.

The independent entry is `-MergedDailyCloseExitWorkflow` on
`tests/smoke/run-gacui-entry-persistence-http-smoke.ps1`, registered as
`gacui_entry_merged_daily_close_exit_http_smoke`. It runs the real `AegisubGac`
target with automation enabled, using the existing owned private-desktop session,
HTTP transport, workflow observation and native prompt helper. It does not invoke
the six-scenario Close/Exit fixture or create another dialog driver.

The total worker deadline is **300 seconds**, supervisor **310 seconds**, and
CTest **325 seconds**. Existing HTTP (3 seconds), observation (5 seconds), UI
settling (20 seconds) and audio export (60 seconds) boundaries remain bounded by
the same worker lifetime. No stage resets the worker clock and no wrapper loops
or retries the workflow. This task allows at most two A entry calls; a failed
first call must stop and retain its artifacts before any evidence-based repair.

From the repository root, preserving the selected build directory configuration:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo --target AegisubGac --parallel 1
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo -R '^gacui_entry_merged_daily_close_exit_http_smoke$' --no-tests=error --output-on-failure
```

## One profile, one document, two lifetimes

| Requirement | Evidence |
| --- | --- |
| Noncontiguous Actor/Effect candidate selection and one metadata application | `EntryDailyMetadataChoicesStageAndCommitOneSelectedTransaction` |
| Free Unicode metadata, exact coalesced global Undo/Redo and unchanged unselected events | `EntryDailyFreeMetadataUnicodeUndoRedoPreservesUnselectedRows` |
| Video-focus round trip and actual frame 24/25/26 drawing with keyframe foreground | `EntryDailySeekFocusRoundTripAndDisplayedKeyframeHintPreserveEditor` |
| Full independently generated PCM interval from applied selection, not pending timing | `EntryDailySeparatedSelectionExportsOwnedExactAppliedPcmRange` |
| Real pending Preferences, Close/Exit disabled through both live command owners, then Cancel without config or document/history changes | `EntryMergedDailyPendingPreferencesDisablesCloseExitAndCancels` |
| Separate applied dirty body and pending timing, actual File Close, exact owned native Cancel, unchanged history/disk, then continued Unicode editing | `EntryMergedDailyDirtyCloseCancelPreservesHistoryAndContinuesEditing` |
| Save applies the pending timing exactly once, preserves Undo and complete ASS/media checkpoint | `EntryDailySavePreservesMetadataMediaAndCompleteSubtitleContent` |
| Actual File Close exits normally; same saved profile/document restart restores maximized state, complete ASS, current media and drawn frame | `EntryDailyNormalCloseRestartsSameProfileMaximizedAndSavedDocument`, `merged-daily-edit-close-exit.json` |
| Continued metadata edit and Save followed by actual File Exit | `EntryDailyRestartContinuesMetadataEditingAndNormalSaveClose`, `merged-daily-restart-exit-exit.json` |

The clip-stage timing draft is intentionally discarded by row rebinding after
Preferences Cancel. The close-cancellation stage then creates a different body
edit and a new end-time draft on row 1. Cancel preserves that exact transaction;
continued body editing retains its pending timing. Save, rather than Cancel,
applies the timing and establishes the clean disk checkpoint. Restart correctly
has no Undo history and uses ordinary single-ASS loading, not aggregate input
generation/path state.

The seed explicitly enables `App/Save UI State`. Five custom RGB values are
checked after Preferences Cancel and both normal exits. The pending grid-font
change is cancelled and must not persist. No arbitrary-alpha persistence claim
is made. Restart reuses the actual profile and saved file; it never reseeds.

## Evidence and limits

The scenario retains the original daily complete saved/restarted/final ASS,
source/export WAV, PCM proof, exact ordered marker report and two spawn receipts.
Additional evidence includes pending Preferences capture, fresh File popup
captures and target geometry, live Close/Exit guards, native prompt proof and
normal process/window-retirement receipts. A terminal HTTP transport failure is
accepted only for the declared clean exit, with the owned process actually
exiting zero; that boundary is retained separately, not reported as `Queued`.

The test-only entry observer adds command and Preferences state. It does not
execute commands, flush options or change product behavior. Source/binary binding,
actual configuration, entry counts and runtime results must be recorded for each
execution. General automation rules remain solely in
[the automation boundaries](../.github/Memories/gacui-automation-boundaries.md).

This composition does not suspend replacement completion and therefore does not
claim late-loader adoption race coverage. It does not repeat the Close/Exit
failure matrix, Save As diagnostics, Theme Restore specialization, physical
input/IME, arbitrary DPI, or non-Windows acceptance. Later B/C integration needs
its own final representative combination; an A pass cannot certify a later tree.

## A1 failure and bounded fixture correction

The first authorized A call failed before the first marker, in the existing
daily Effect candidate selection. Worker time was 5.548 seconds; the outer call
was approximately 7.94 seconds. This consumes **A 1/2**. The original run remains
failed and is retained under
`build-gacui-preferences-validation/artifacts/entry-merged-daily-close-exit/gacui-entry-persistence-0bcfbd803d9145d2aa6ab248023025d2-profile Ω space`.

`request-00029-Controls.json` contains the expected Effect label at
`(9,6)-(56,26)` in a `598×68` popup, but its list-layout ancestor has zero extent
`(4,4)-(4,4)`. The strict clipping check correctly rejected input. The fixture
had treated a unique caption as readiness before checking the actual ancestors
and native allocation; that incomplete predicate was introduced by
`13ef5a5b68168d6fd210ee45756c5afe59082432`.

The same run records Actor popup identity unchanged between request 18 (height
68, no labels) and request 19 (height 103, three labels, complete ancestors).
This proves that popup opening and item/layout publication are separate observed
boundaries. GacUI's composition rendering and hit-testing both clip through the
zero-extent ancestor; it cannot be filtered out as a harmless wrapper. No later
Effect observation exists, so whether that popup would subsequently settle is
still unknown. The changed grid-font seed is not evidence of causation, and no
product merge regression has been established.

The correction keeps the original five-second `Entry-Wait` and waits for the
unique target and complete ancestor containment together. It also attempted to
check popup-native containment and bind the first popup HWND, but the later
review below invalidated that native part of the claim.
There is no coordinate adjustment, clipping tolerance, timeout extension or
new input attempt. The combined scenario also checks its original total worker
deadline after final profile checks and proof output, before reporting success.

Offline replay rejected request 18 and request 29, accepted the actual request
19 geometry and rejected changed popup identities. Fourteen readiness/deadline
consumer cases passed before A2. Such replay used simulated native handle/client
geometry and checks the fixture consumer only, not live native layout or product
recovery. The earlier seventeen report/guard consumer cases also remain offline
evidence, not additional GUI runs.

The first readiness replay setup failed because it enabled `StrictMode Latest`
although the real runner does not; an existing helper's optional `elementText`
read therefore threw. That failed setup and its script are retained beside the
successful corrected-mode replay in
`build-gacui-preferences-validation/artifacts/merged-daily-offline-20261024/`.
No product change or weakened geometry assertion was used to resolve it.

After independent review, the one remaining A2 invocation passed as recorded
above. It does not retroactively pass A1, determine how A1's aborted Effect popup
would have settled, or establish a general product/layout race fix. A1's raw
failure and the offline setup failure remain unchanged.

## Later native-identity review

During C's pre-GUI review, the shared runner's `ValidateEntryWindow` was traced
to its actual implementation: it validates the opaque identifier's numeric
shape, then returns the main HWND, not the HWND associated with that identifier.
The incorrect native-client use originated in `13ef5a5b68`'s `Daily-Choose`;
`50956c3f4` moved it into `Daily-Candidate` and added an invalid HWND-stability
claim. The new `MergedDaily-FileMenu` in `50956c3f4` made the same incorrect native
mapping assumption. Thus A2's popup opaque-ID stability, fresh Controls, actual ancestor containment, delivered
input and downstream workflow results remain recorded, but its HWND stability,
native client and DPI checks were against the main window. Synthetic replay had
stubbed a correct mapping and did not exercise this helper contract.

Readback of A2's original Controls and IO receipts confirms that Actor and Effect
inputs targeted the correct opaque popup IDs and produced the expected drafts
without prematurely changing the document. The original observer maps those IDs
to HWNDs different from the main window, but its samples see the popups closed
and do not contain their client bounds or DPI. Those artifacts therefore cannot
retroactively prove live popup-native containment or owner identity at input time.

The scope includes metadata candidates and the actual File-menu popup, not the
separately mapped unsaved-prompt or Preferences HWNDs. The main-only calls and
HTTP routing do not turn this helper into a popup mapping API.

This is a fixture evidence defect, not a newly reproduced product defect. A's
two calls remain consumed; no third A run is authorized or performed. The final
composition must use the existing observation's real opaque-ID-to-HWND mapping
and validate the actual owned popup before input. Any later successful final
run is separate evidence and must not rewrite A2 as having performed that check.

The later B/C-integrated [Final composition](gacui-final-integration.md) failed
both original calls in its new initial toolbar fixture before completing any
stage. A separately authorized single follow-up then passed all thirteen stages
and two normal lifetimes, including actual current popup-native mapping. That
new result closes the bounded merged-tree ACCEPT-05 obligation for its tested
version and configuration. It does not replace the missing historical
Actor/Effect/File popup proof or rewrite either original Final failure.
