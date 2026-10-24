# GacUI daily-affordance integration

## Outcome and ownership

The four requested feature lanes are implemented and individually accepted.
Five atomic feature commits are integrated on `agent/gac-daily-integration`,
from `a9c003dff47abdcc27b00ba9ab0eee023eee43d3` through
`695b9e3217f29613afd882604e13cef5cbda47c8`.

**The complete combined workflow is accepted in the tested Windows configuration.**
On 2026-10-24 the user authorized one further complete run of the unchanged
`candidate04` at `13ef5a5b68168d6fd210ee45756c5afe59082432`. That sole run
(`gui-04`) passed all seven ordered stages and both normal process lifetimes.
The original two failures and first supplemental failure remain unchanged;
this result does not retrospectively pass those attempts. No retry or rebuild
was performed, and there is no remaining authorization for another GUI run.

During the recorded acceptance runs, this branch did not modify or merge the
separate Close/Exit work; the runs used independent worktrees/build directories
and serialized GUI/native slots. Later merge `f30af471a` joined this accepted
branch and Close/Exit on `exp-probe-gac`. The merge itself added no runtime
result for their combination; the later bounded A2 and Final results are recorded
below and in ACCEPT-05 in the [current ledger](gacui-migration-ledger.md#acceptance-and-release-obligations).
Original run/failure evidence and worktree ownership remain historical records.

## Atomic feature history

| Capability | Original lane commit | Integrated commit |
| --- | --- | --- |
| Audio clips | `6a43f3311` | `413e89947` |
| Main maximized state | `b8a01b0e0` | `1c6220390` |
| Video seek focus | `8b024e737` | `15ac506b7` |
| Displayed keyframe time hint | `b3bde7dd1` | `87c3a91d5` |
| Actor/Effect choices | `6ba254b28` | `695b9e321` |

XML/layout, media command/inventory and runner hunks were combined without
replacing old whole-file snapshots. Actor implementation files match their
accepted commit; shared XML/layout also retain the audio menu/command mounts.
Independent review checked those identities and the composition observers.

## Focused acceptance

| Requirement | Evidence |
| --- | --- |
| Whole-document Actor/Effect choices, Unicode/free input, noncontiguous selection and history | `EditorActorEffectChoicesTrackWholeDocumentAndHistory` and `EditorActorEffectChoicesPreserveDraftSelectionAndRebind`: both passed in the authorized supplemental run. |
| Applied selected-range WAV export, errors and accepted-source lifecycle | `AudioClipExportUsesExactSharedWavEndpointRoundingAndIdentity`, `AudioClipExportReportsReadAndWriteFailuresWithoutRetiringMedia`, `AudioClipExportKeepsAcceptedSourceAcrossReplacement`, `AudioClipExportCompletesAcceptedWorkBeforeCloseRetiresSource`, `AudioClipExportShutdownDrainsAcceptedWorkWithoutUiCallbacks`, `AudioWorkspaceClipCommandUsesSelectedAppliedBoundsAndCancelsStaleDialogs`: passed within all 14 ordered audio markers. |
| Focus toggle and actual displayed-frame hint | `MediaVideoSeekFocusTogglesPreviousControlAcrossOwnedHostsAndGuards` and `MediaVideoTimeKeyframeHintTracksDisplayedFramesMapsAndInputDraft`: passed within all 37 ordered media markers. Actual screenshots and state TSVs were inspected. |
| Main-window persistence and cancel/minimized distinctions | `EntryMainNormalStartupUsesFixedCenteredGeometry`, `EntryMainNativeCloseRestoresMaximizedOnSameProfileRestart`, `EntryMainCancelledCloseDoesNotCommitStateEvenOnPreferencesFlush`, `EntryMainRestoredCloseClearsMaximizedWithoutPersistingGeometry`, `EntryMainMinimizedCloseRetainsLastMaximizedState`, `EntryMainMinimizedCloseRetainsLastRestoredState`, `EntryMainFiveNativeLifetimesPreserveSourceAndExitNormally`: passed across five normal process lifetimes. |

The topic documents retain exact per-lane configurations, failure histories and
coverage limits: [Actor/Effect](gacui-actor-effect-selectors.md),
[audio](gacui-audio-clip.md), [focus](gacui-video-focus.md),
[time hint](gacui-video-time-keyframe.md), [main state](gacui-main-maximized.md).
The audio shutdown race was fixed from source interleaving analysis; it was not
claimed as a deterministically reproduced old-binary failure.

## Integrated build, console and static evidence

Configuration: Windows x64, RelWithDebInfo, Gac trial/entry automation enabled,
independent `build-dir` and `build-tidy`, serial MSBuild/CL workers.
Only the accepted read-only dependency/runtime inputs were used.

- `final-build-01`: exit 1 after 888.141 seconds. The new observer incorrectly
  called nonexistent `EditorWindow::GetWindow()`. This was a test-only C2039,
  not a product regression. The failure is retained.
- The observer now reads the actual mounted control composition's graphics
  host. `final-build-02`: exit 0, 100.875 seconds, no timeout, all five targets:
  `AegisubGac`, `gacui-editor-smoke`, `gacui-audio-smoke`,
  `gacui-media-commands-smoke`, `gtest-run`.
- One actual `test-aegisub` run: **2838 cases / 281 suites; 2809 passed,
  29 skipped, 0 failed**, exit 0 in 35.906 seconds. CSRI was staged using the
  accepted DLL identity. Counts were independently checked against this run's XML.
- Main TU full clang-tidy: exit 0 in 11.984 seconds. The configured slash-only
  header filter did not prove the new observers' diagnostics, so that gate was
  explicitly left unproven rather than reporting zero warnings.
- A separate same-TU/full-check run with an explicit owned-header display filter
  completed in 9.954 seconds: 0 parse errors, 0 owned modernize/performance
  warnings; six new readability diagnostics remain recorded. No config or
  warning suppression was introduced.
- Actor's earlier full `editor_window.cpp` clang-tidy exceeded its 300-second
  limit. Its supplemental modernize/performance gate passed, but full-config
  analysis remains incomplete. Other focused TU results retain their own scope.

The integrated executable used by all four GUI attempts has SHA-256
`A6D41BFB368E4FAB94C94B66FCF362B3141E77B32A781FC3511797BDD2E931FC`.
The later fixes are scenario/document-only; product, observers and executable
are unchanged. Exact source snapshots bind each attempted script to its result.

All integrated receipts are under `build-dir/artifacts/daily/`, including
`final-build-01`, `final-build-02`, `full-suite-01`, `main-tidy-01`,
`main-tidy-02`, and `gui-candidate-01` through `gui-candidate-04`.
Dependency prewarming and gtest discovery are not counted as console test passes.

## Combined workflow: three failures, no retrospective passes

The scenario uses one profile and one document across two intended normal
process lifetimes. Its worker deadline remains 300 seconds, supervisor 310,
HTTP request 3, and audio export job 60. No phase resets the scenario deadline.
`App/Save UI State=true` is an explicit fixture setting, not a product-default
change or a change to the user's profile.

| Attempt | Actual result and interpretation |
| --- | --- |
| Original 1/2 | Failed at `free-undo`, one marker completed. A global Undo correctly restored the entire existing coalesced metadata transaction, but the new fixture expected the state between two Enter commits. Contract source: `cc82d674ad6c3ebab2aa32124d1ad63d41222920`. The corrected oracle compares independent initial/final content and strict history flags, rather than inserting a synthetic save/navigation boundary. |
| Original 2/2 | Failed after two markers. Live frames 24/25/26, draw identity, colors and F6 round-trip were observed, but the fixture incorrectly expected unsaved ASS project properties to track live frames. Existing save-checkpoint contract: `11cc9bdff07f173f2afb079e206cc2c412749265`. Persisted frame 26 checks were moved to actual Save, serialized ASS and restart. |
| Supplemental 1/1 | Failed after five markers, at `daily-restart-media`. Single-ASS argv startup uses `editor.OpenPath`/OrdinaryOpen, not aggregate `OpenInputs`; aggregate generation/path state correctly remained 0/empty. The predicate incorrectly expected generation 1 and the document in aggregate paths. The startup branch is rooted in `9d5ab8622c` and retained by `ec4fdcb13b`. At that handoff the route correction was offline-only; this failed attempt remains failed after the separately authorized fourth run below. |

The third failed raw result is in
`gui-03/gacui-entry-persistence-d055ad3c3c364020be971068606bc9c8-profile Ω space/`.
It records only `daily-edit` as a normal exit (PID 53724, exit 0).
The restart PID 64152 was cleaned up after failure, not normally completed.
Overall `normal_exit=false`; there is no final `daily-proof.json`.

### Historical third-attempt requirement matrix

| Requirement | Evidence |
| --- | --- |
| Real choices and one selected metadata application | PASS: `EntryDailyMetadataChoicesStageAndCommitOneSelectedTransaction` |
| Unicode free metadata and coalesced global Undo/Redo | PASS: `EntryDailyFreeMetadataUnicodeUndoRedoPreservesUnselectedRows` |
| F6 round-trip and actual keyframe/non-keyframe presentation | PASS: `EntryDailySeekFocusRoundTripAndDisplayedKeyframeHintPreserveEditor` |
| Noncontiguous applied-range export ignoring the timing draft | PASS: `EntryDailySeparatedSelectionExportsOwnedExactAppliedPcmRange`; independently read 67473 mono 16-bit PCM samples at 44100 Hz, all matching source samples `[882,68355)`, 134990 bytes including header. |
| Actual Save preserves complete subtitle content and media | PASS: `EntryDailySavePreservesMetadataMediaAndCompleteSubtitleContent`; saved references and exact `Video Position: 26` verified. |
| Same-profile maximized restart and saved document/media adoption | NOT ACCEPTED: `EntryDailyNormalCloseRestartsSameProfileMaximizedAndSavedDocument`. Raw native state shows maximized restart and 116 fresh observations show clean saved document, current sources, maps and drawn frame 26, but the full marker stopped on the incorrect route predicate. |
| Continue editing after restart, save and normal close | NOT RUN: `EntryDailyRestartContinuesMetadataEditingAndNormalSaveClose` |

The table above preserves the third attempt, not the current accepted result.
Source review and offline mutations did not create a runtime pass or renew its
budget. The separately authorized complete execution is recorded below.

## Fourth attempt: complete acceptance on the frozen candidate

The user authorized one further complete run, preserving the 300-second total
scenario limit and all history. Before launch, the other chat explicitly released
its GUI/native/CDB slot. After both normal exits, this chat confirmed zero owned
application processes and no listener on port 8932, then released the slot.

Run source: `13ef5a5b68168d6fd210ee45756c5afe59082432`, clean at launch.
The script was unchanged, SHA-256
`180B7A2EBE5D955615BA6E04C773FEB699DF09932F4B351E2C42734CE7F4A73B`;
the executable retained the SHA-256 above. No product, observer, runner, scenario,
EXE or Close/Exit changes were made for this run. Build/console/static results
remain the earlier explicitly bound results; they were not rerun or reclassified.

Artifacts under `build-dir/artifacts/daily/`:

- `gui-04/gacui-entry-persistence-3916386d490e4bd597256f77d5c43c80-profile Ω space/`
  contains raw `result.json`, `supervisor.json`, all seven marker snapshots,
  spawn receipts, `daily-proof.json`, saved/restarted/final ASS and source/export WAV.
- `gui-04-closeout.json` binds identities, raw artifacts and preserved failures.
- `gui-04-cleanup.json` confirms both owned PIDs absent and no port listener.
- `gui-supplement-02-budget.json` records this separate 1/1 authorization and PASS.

The worker result is `passed`, `failures=[]`, `normal_exit=true`, with all seven
exact markers in the [scenario matrix](gacui-daily-workflow.md#requirement-matrix)
in order. Worker time was 20.201 seconds; supervisor time 21.591 seconds,
exit 0, no timeout; invocation time 22.099 seconds. The unchanged supervisor
310-second limit includes its existing ten-second cleanup protection, not an
extension of the 300-second scenario deadline.

| Normal lifecycle | Process ID | Exit |
| --- | --- | --- |
| `daily-edit` | 85636 | 0 |
| `daily-restart` | 56708 | 0 |

Independent readback confirmed the same profile and executable across processes,
maximized restart, current-process video/audio/source/map identities and drawn
frame 26. All 67473 exported PCM samples match `[882,68355)`; header/format and
134990-byte file length match. Saved and restarted ASS contain the same four
complete events and `Video Position: 26`. The final ASS additionally contains the
intended `Restart 演者 🌏` actor on the second event, with all other content
preserved. Both restart and continued-edit/save/normal-close markers now passed
in this new execution; they are no longer inferred from partial observations.

The original `gui-01`/`gui-02`/`gui-03` results remain failed, and their budget
records remain 2/2 and 1/1. The old `final-handoff.json` is intentionally preserved
as the historical unaccepted handoff, not overwritten with this new result.

## Remaining limits and next boundary

The defined same-profile restart/continued-edit workflow is now accepted within
this configuration. That does not add feature scope or accept other compositions.
Merge `f30af471a` has reconciled this branch with the independently accepted
[Close/Exit lifecycle](gacui-close-exit-lifecycle.md). Both implementations are
now present; the bounded merged-tree runtime combination passed under ACCEPT-05
in the [current ledger](gacui-migration-ledger.md#acceptance-and-release-obligations).
Do not schedule the delivered daily affordances or Close/Exit commands again.

### Post-merge composition: A2

A2 completed the continuous daily workflow, including the exact PCM export and
same-profile restart. Its popup native HWND/client/DPI proof is invalid because
the helper returned the main-window HWND. This invalidates that popup proof;
the other recorded A2 workflow evidence remains valid within its checked scope.
Final1 and Final2 each stopped before their first stage, exhausting the 2/2
allowance. Final1 stopped after 5.71 seconds because the helper used an
SDK-illegal Escape value; its PowerShell-only correction was reviewed. Final2
stopped after 25.60 seconds because a fixture Ctrl+Alt shortcut was queued but
not dispatched under the existing AltGr/native-input guard introduced by
`dd245b37ac`. This is a fixture/input failure, not a B/C product failure; the
product guard remains unchanged.

A separately authorized single follow-up passed on Windows x64
RelWithDebInfo / 120 DPI: CTest 39.70 seconds, worker 38,036 ms, supervisor
39,154 ms; all 13 exact ordered markers completed, and both process IDs
103312 → 21464 exited normally with code 0. The two lifetimes used the same
profile and document without reseeding. Independent readback confirmed 420
original HTTP responses (300 strict UTF-8 complete JSON and 120 exact Queued
responses), the 134,946-byte PCM export against the selected source range and
independent sample formula, byte-identical saved/restarted ASS files, and the
continued edit. Three original captures were reviewed; cleanup confirmed no
owned process, worker or port 8932 listener remained.

This bounded pass closes ACCEPT-05 for the tested configuration. It is separate
from A2's invalid popup HWND/client/DPI proof; Final's View popup does not repair
or retroactively validate that earlier proof. Independent review cross-checked
the new Actor/Effect/File popup identities, owners, native clients, raw Controls
and fresh input receipts. No broader platform or exhaustive-DPI acceptance is
claimed. See the [Final result](gacui-final-integration.md) and
[ACCEPT-05](gacui-migration-ledger.md#acceptance-and-release-obligations).

No claims are made for Linux/macOS, real IME/physical keyboard, exhaustive DPI or
monitor matrices, full wx color/instant-commit parity, release packaging, or all
older unresolved reports. Current windows/process observations are not latency
benchmarks. Failure artifacts remain outside Git and must be preserved separately
before any worktree cleanup.
