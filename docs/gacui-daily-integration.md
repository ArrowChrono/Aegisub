# GacUI daily-affordance integration

## Outcome and ownership

The four requested feature lanes are implemented and individually accepted.
Five atomic feature commits are integrated on `agent/gac-daily-integration`,
from `a9c003dff47abdcc27b00ba9ab0eee023eee43d3` through
`695b9e3217f29613afd882604e13cef5cbda47c8`.

**The complete combined workflow is not accepted.** Its original two attempts
and one explicitly authorized supplemental attempt all failed. The last attempt
completed the first five of seven stages, then stopped at a new test predicate
which confused single-file startup with aggregate project input. The corrected
continuation is offline-only; it has not been run. No fourth attempt is authorized.

The main checkout and the other chat's Close/Exit work were not modified,
stashed, reset or merged into this branch. Each feature and this integration
use separate managed worktrees and build directories. GUI/native slots were
serialized with the other chat and released after owned processes exited.
No worktree or ignored failure artifact has been deleted or archived.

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

The integrated executable used by all three GUI attempts has SHA-256
`A6D41BFB368E4FAB94C94B66FCF362B3141E77B32A781FC3511797BDD2E931FC`.
The later fixes are scenario/document-only; product, observers and executable
are unchanged. Exact source snapshots bind each attempted script to its result.

All integrated receipts are under `build-dir/artifacts/daily/`, including
`final-build-01`, `final-build-02`, `full-suite-01`, `main-tidy-01`,
`main-tidy-02`, and `gui-candidate-01` through the offline continuation.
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
| Supplemental 1/1 | Failed after five markers, at `daily-restart-media`. Single-ASS argv startup uses `editor.OpenPath`/OrdinaryOpen, not aggregate `OpenInputs`; aggregate generation/path state correctly remained 0/empty. The predicate incorrectly expected generation 1 and the document in aggregate paths. The startup branch is rooted in `9d5ab8622c` and retained by `ec4fdcb13b`. Current-route correction is offline-only, not a successful fourth run. |

The last raw result is in
`gui-03/gacui-entry-persistence-d055ad3c3c364020be971068606bc9c8-profile Ω space/`.
It records only `daily-edit` as a normal exit (PID 53724, exit 0).
The restart PID 64152 was cleaned up after failure, not normally completed.
Overall `normal_exit=false`; there is no final `daily-proof.json`.

### Last actual requirement matrix

| Requirement | Evidence |
| --- | --- |
| Real choices and one selected metadata application | PASS: `EntryDailyMetadataChoicesStageAndCommitOneSelectedTransaction` |
| Unicode free metadata and coalesced global Undo/Redo | PASS: `EntryDailyFreeMetadataUnicodeUndoRedoPreservesUnselectedRows` |
| F6 round-trip and actual keyframe/non-keyframe presentation | PASS: `EntryDailySeekFocusRoundTripAndDisplayedKeyframeHintPreserveEditor` |
| Noncontiguous applied-range export ignoring the timing draft | PASS: `EntryDailySeparatedSelectionExportsOwnedExactAppliedPcmRange`; independently read 67473 mono 16-bit PCM samples at 44100 Hz, all matching source samples `[882,68355)`, 134990 bytes including header. |
| Actual Save preserves complete subtitle content and media | PASS: `EntryDailySavePreservesMetadataMediaAndCompleteSubtitleContent`; saved references and exact `Video Position: 26` verified. |
| Same-profile maximized restart and saved document/media adoption | NOT ACCEPTED: `EntryDailyNormalCloseRestartsSameProfileMaximizedAndSavedDocument`. Raw native state shows maximized restart and 116 fresh observations show clean saved document, current sources, maps and drawn frame 26, but the full marker stopped on the incorrect route predicate. |
| Continue editing after restart, save and normal close | NOT RUN: `EntryDailyRestartContinuesMetadataEditingAndNormalSaveClose` |

See [scenario contract and exact markers](gacui-daily-workflow.md) for the
current offline continuation. Source review, retained positive observations and
negative oracle mutations do not execute the remaining workflow or create GUI
budget. Any further complete run requires separate authorization and GUI-slot
coordination. The original 2/2 and supplemental 1/1 records remain separate.

## Remaining limits and next boundary

The next concrete gap is completion of the already-defined restart/continued-edit
workflow on the offline-corrected scenario, not another feature expansion.
The main checkout's separate Close/Exit changes must be reconciled by ownership
before merging this branch there; these results do not accept that combination.

No claims are made for Linux/macOS, real IME/physical keyboard, exhaustive DPI or
monitor matrices, full wx color/instant-commit parity, release packaging, or all
older unresolved reports. Current windows/process observations are not latency
benchmarks. Failure artifacts remain outside Git and must be preserved separately
before any worktree cleanup.
