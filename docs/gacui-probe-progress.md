# GacUI Host Probe: Requirements and Acceptance Gates

## Purpose and baseline

This is an evidence tracker, not a declaration that the host probe or migration
is complete. Historical baseline: `476a425ea` (`gacui: Connect asynchronous video
sessions`). Workspace integration landed in `dafd23966`, following the shared GL
edge correction in `ca65b657e`. The current timing increment, validated on
2026-09-21, adds selected-row timing and frame snaps; its six-check dedicated
smoke passed together with the existing GacUI/core suites. Historical workspace
results and current validation are recorded separately below. Later changes need
their own validation before updating a gate.

The user-authored migration plan distinguishes three levels:

1. **First task / empty-host probe:** independent build switches, pinned GacUI,
   native entry/theme, core linkage, and preservation of wx/core tests.
2. **Useful host and workflow increments:** runtime services, real subtitle grid,
   shared editing/history, and media. The media increment explicitly includes
   audio and timing, not only a video rectangle.
3. **Full migration and release switch:** ordinary dialogs, styles, export,
   Automation/script UI, remaining application behavior, then removal of wx only
   after retained workflows no longer need it.

Completing level 1 does not complete levels 2 or 3. Working separately in two
probe windows did not establish integration; the current `AegisubGac` workspace
now has its own combined-workflow checks, without closing the broader gates.
The active request is to continue until the GacUI host probe is complete. Do not
silently redefine that as "the targets currently present build successfully."
Items inherited from the full migration plan remain visible below; any boundary
requiring a product decision must be agreed, not relabeled as implemented or
removed from the checklist.

## Status vocabulary

- **Established:** implementation plus specifically identified acceptance evidence
  exists for that narrow requirement, not for all neighboring features.
- **Partial:** implementation or useful evidence exists, but the stated gate has
  remaining behavior or environment coverage.
- **Open:** no completion evidence has been established here.
- **Reported defect:** user-observed behavior takes precedence over narrower
  passing automated checks. Deferred means still open.

Checked boxes below apply only to the exact item stated. All unresolved gates,
including platform and release obligations, remain unchecked.

## Original six increments

| Increment | Current evidence | Remaining acceptance gate |
| --- | --- | --- |
| 1. Build and empty host | Independent `AegisubGac`, host switches, pinned Lite runtime, native entry and skin; prior wx-free/core link-audit checks. | Repeat clean-dependency and dual-host audits when the dependency graph changes; actual non-Windows builds remain open. |
| 2. Runtime integration | Shared `AppRuntime`, main queue, timers, isolated configuration, dialog adapters, bounded runtime smoke. | Positive native-dialog interactions, shared cancellable background-runner service, locale/language behavior, and enabled optional runtime facilities. |
| 3. Read-only subtitle grid | Real ASS load, shared visible-row projection/layout/selection policy, bounded virtual rows and rapid-wheel regression checks. | Folding/display-row semantics beyond the implemented view, font/column/DPI invalidation coverage, and measured wx-versus-GacUI performance parity. |
| 4. Editing and history | Shared `SubtitleHistory`; body edit/save workflow; exact timing fields and atomic mixed edits with six passing timing checks. | Full IME acceptance, remaining ASS editing assistance, row/script operations, and equivalent sequences through both actual hosts. |
| 5. Media | Accepted composited GL surface; actual providers/asynchronous seeks; unified workspace with live libass overlays, shared-history updates and active-line seek; shared CFR/VFR snaps and timing-boundary pixels tested. | Two reported seek defects and physical-present caveat, audio/playback, active font-initialization and attachment-font replacement proofs, video input/tools/detachment, platform compatibility and recovery. |
| 6. Tools and Automation | Existing core facilities and reusable CDB launcher; host snapshot hooks. | Ordinary dialogs, styles, export, script UI, commands/hotkeys, retained feature inventory and workflow parity, packaging and eventual wx retirement. |

## Detailed gates

### Build, dependency and runtime boundaries

- [x] Keep new GacUI code under `src/ui/gacui`; do not move existing source files,
  create a hidden wx application, or put GacUI types/macros into shared core APIs.
  Evidence: `src/ui/gacui/CMakeLists.txt`, `cmake/Gacui.cmake`, existing core/runtime
  target separation.
- [x] Pin the GacUI subproject instead of following a moving branch. Current
  runtime is Release 1.4.1.2, commit
  `3f8b914a8f23d316314522871fa52cb532144e05`, with the Lite Windows source set.
- [x] Reuse `AppRuntime` and existing queue/timer/service interfaces. Named runtime
  checks include `MainQueueDispatchesAndContainsExceptions`,
  `UiTimerStopRestartAndDestructionRejectExpiredCallbacks`, and
  `ShutdownOrderDrainsThenClosesQueue`.
- [x] Isolate probe configuration from the user's editor profile; fail requested
  capabilities whose hooks are absent rather than install success-shaped stubs.
  Evidence: `RuntimeUsesIsolatedProfile` and
  `RuntimeRejectsRequestedCapabilitiesWithoutHostHooks`.
- [x] Re-run whole-archive core audit and the five core/facade/static C API/shared
  C API/provider-registry CTests for the workspace increment; the audit exited
  zero and all five CTests passed.
- [x] Complete the workspace increment's final wx/shared-GL rebuild and regression
  checks: wx `Aegisub` built, 12/12 GacUI/core CTests passed, and the full C++ suite
  passed. The current timing increment also rebuilt `Aegisub` and ran
  `test-aegisub` successfully, followed by its dedicated timing smoke and the
  existing GacUI/core tests (13/13).
- [ ] Keep clean-dependency/wx-free configuration audits and affected tests current
  when their inputs change; an ordinary static link is not a dependency audit.
- [ ] Finish shared background progress/cancellation facilities. Video opening
  currently has a dedicated runner and asynchronous track choice; that is not a
  general `BackgroundRunnerFactory` implementation for all tools.
- [ ] Validate affirmative/cancel/save-overwrite/directory native-dialog flows
  and locale selection. Invalid-lifetime tests and fake dialogs do not cover
  those native interactions.

### Subtitle document, grid and editing

- [x] Load real ASS data without replacing it with a reflected UI model. Preserve
  the accepted document on load failure or cancellation. Evidence:
  `FailedLoadPreservesDocument`, `CancelledLoadPreservesDocument`, and
  `AsyncLoaderCancellationWinsBeforeAndAfterWorkerCompletion`.
- [x] Bound retained visible-row data and use shared selection authority.
  Evidence: `LargeDocumentQueriesStayBounded`, `SelectionUsesCorePolicy`,
  `VirtualGridWheelFramesFillViewport`, and `VirtualGridScrollKeepsBoundedCache`.
  Very long visible fields still have transient full-string projection cost;
  retained-cache bounds are not a whole-process memory bound.
- [ ] Verify folding/projection behavior, column/font/display-option/DPI cache
  invalidation, and large-document cost against wx, not merely against a fixed
  cache-size assertion.
- [x] Use shared history for the first body-edit workflow, with UTF-16 bookmarks,
  no competing native text undo authority, explicit save and dirty guards.
  Evidence: `ModelFullTextApplyUndoRedoRestoresBookmarksWithoutImplicitSave`,
  `EditorControlsApplyUndoRedoSaveFullUnicodeText`,
  `EditorMultilineShortcutsRestoreReverseUtf16Bookmark`, and
  `EditorFailedCloseSavePreservesUnsavedAndExternalData`.
- [ ] Exercise equivalent editing sequences through actual wx and GacUI hosts,
  including old-row reference lifetime during commit/history restoration.
  Reusing a class plus unit tests is useful evidence, not complete UI parity.
- [x] Validate exact Start/End fields, selected-row timing, CFR/VFR snaps and
  atomic mixed text/timing Apply through shared history. The dedicated timing
  smoke passed six named checks, including invalid/save/cancel preservation,
  accepted-versus-queued frame selection, native undo suppression and actual
  libass timing-boundary pixels. Physical presentation remains a separate caveat.
- [ ] Connect row insertion/deletion, sorting and script mutations to the same
  history/selection/dirty contract. Timing work does not complete these operations.
- [ ] Accept real IME composition: start/update/commit/cancel, candidate placement,
  selection replacement, CJK and non-BMP input, focus transitions and shortcuts.
  Current tests call text/control APIs; correct Unicode text replacement does
  not prove Windows IME behavior. Use framework input support, not a replacement
  IME implementation; automated acceptance must not steal global input focus.
- [ ] Migrate ASS syntax coloring, completion, tips and spelling assistance with
  explicit behavior checks. A multiline text box is not evidence these exist.

### Media workflow and presentation

- [x] Preserve a single host presentation path. GL renders into a dedicated
  shared texture, then the parent composes video and controls together. The user
  confirmed that transparent flashes, disappearing chrome and resize slowdown
  did not occur in the accepted run. See `gacui-composited-video.md`.
- [x] Validate the actual composed image, alpha/black bars, clipping, fractional
  DPI, native sizing loop and both destruction orders. Evidence includes
  `CompositedSurfaceProducesOpaqueD2DPixels`,
  `CompositedSurfacePresentsDuringSystemSizingLoop`, and
  `CompositedSurfaceReleasesBothDestructionOrders` in both GL pipelines.
- [x] Select real providers and asynchronously request decoded frames. Evidence:
  `VideoSessionSelectsFFmpegSourceAndSeeksRealAviContainer`,
  `VideoSessionSelectsLsmasNativeAndSeeksRealAviContainer`,
  `VideoSessionRejectsStaleFrameAlreadyQueuedOnUiThread`, and
  `VideoSessionMarshalsTrackChoiceAndCancelsWithoutWaitingForReply`.
- [x] Initialize the populated edges of oversized GL texture allocations so
  linear filtering does not sample padding. Actual workspace pixels exposed the
  320 x 180 source / 512 x 256 allocation case; the shared renderer now replicates
  right/bottom/corner guard texels on full and edge-touching dirty uploads, without
  a CPU staging image. Evidence:
  `CompositedSurfaceReplicatesNpotSourceAndDirtyOverlayEdges`, both GL pipelines.
  This is a separate bug, not a resolution of either reported seek defect.
- [ ] Resolve both reported seek/picture defects below, then validate actual
  input routing and output pixels together under sustained input.
- [x] Integrate subtitle editor, media session and live libass rendering in
  `AegisubGac`'s `WorkspaceWindow`. Validate actual overlay pixels through
  Apply/Undo/Redo, explicit clear/restore, latest-snapshot video reopen, active-line
  selection seeking, and failed/cancelled document replacement. Evidence:
  `gacui_workspace_smoke`, seven named checks listed below.
- [ ] Establish shutdown while font initialization is deliberately still active,
  plus attachment/transient-font replacement coverage. The queued-load shutdown
  check and ordinary video reopen do not prove either case.
- [ ] Add audio opening, playback/stop, waveform or relevant timing controls,
  shared time mapping and a real timing-and-preview sequence. Frame stepping is
  not audio/video playback or subtitle timing completion.
- [ ] Validate video pointer input, capture/release, coordinate transforms among
  window/video/ASS spaces, visual handles/guides, separated windows, and their
  resource lifetimes. Do not assume ordinary UI overlays can bypass compositor
  ownership rules.
- [ ] Establish non-NVIDIA, integrated/hybrid GPU, RDP and VM behavior with real
  capability checks and tested compatible fallback paths. Current interop-only
  support is not universal; no automatic CPU/WARP fallback or device-loss/session
  recovery is implemented at this baseline.
- [ ] Establish Wayland and Cocoa platform builds and media/IME/input evidence.
  The current CMake entry explicitly rejects non-Windows/MSVC configurations.
  A working HWND adapter does not close these platform obligations.

### Tools, Automation, accessibility and release

- [ ] Inventory and migrate retained tools: ordinary dialogs, styles, export,
  script dialogs and remaining application behaviors. For each, record its shared
  operation, host UI, failure/cancel handling and acceptance scenario.
- [ ] Enable real command/hotkey, Automation factory/global script and export
  hooks for their consumers. These facilities are currently disabled by the
  probe entry points; core availability and wx/headless tests are not GacUI UI
  coverage.
- [ ] Validate script-driven mutation through shared history plus script UI,
  cancellation and errors. Do not create a separate GacUI Automation engine.
- [ ] Adopt pinned XML-to-C++ generation for stable ordinary layouts/dialogs,
  keeping business logic in C++; verify regeneration consistency and explicit
  resource linkage. Handwritten C++ remains appropriate for experiments but does
  not establish the planned generated-resource workflow.
- [x] Retain reusable native debugging rather than relying on screenshots alone.
  Evidence: `tools/debug-cpp.ps1`, GacUI Natvis integration and host debug snapshots.
- [ ] Complete development-only automation against the pinned release's actual
  capabilities. Audit snapshots for revision, selection anchor, visible IDs,
  pending refresh ranges, requested/accepted/rendered frames and cache size.
  Distinguish application Automation scripts from test/debug automation.
- [ ] Establish accessibility behavior: keyboard-only navigation, names/roles,
  text/selection exposure, focus order, high-contrast/scaling and assistive-tool
  compatibility. Framework controls alone are not acceptance evidence.
- [ ] Establish packaging and fresh-machine launch: app-local provider/native
  dependencies, resource registration, profile behavior and uninstall/update
  assumptions. Manually copied local runtime DLLs prove only that test setup.
- [ ] Review redistribution obligations for the pinned GacUI runtime and other
  dependencies, retain required notices, and avoid assuming the upstream license
  is unmodified Apache 2.0. No new release permission follows from a local build.
- [ ] Measure old wx workflow performance and GacUI's additional conversion,
  layout, refresh and memory costs on equivalent inputs. Keep latency and visible
  correctness evidence distinct from successful API return codes.
- [ ] Switch release/default host and remove wx only after retained workflows
  pass without wx fallback. This is the original plan's final migration gate,
  not something already achieved by the first probe task.

## Open user-reported defects: final cleanup queue

The user requested recording these and deferring their repair until final
cleanup. They remain completion blockers; neither is marked fixed here.

| ID | Exact reported behavior | Missing acceptance evidence |
| --- | --- | --- |
| GAC-VIDEO-001 | Clicking the seek slider does not seek. | Native/GacUI pointer dispatch to the slider, requested and accepted frame transition, and visibly changed decoded output at the clicked position. |
| GAC-VIDEO-002 | Repeatedly clicking Next updates the seek/frame number, but the picture remains unchanged. | A burst through the actual Next input path, event-loop/render scheduling, and frame-distinct final pixels rather than only a changed numeric snapshot. |

At the baseline, `VideoWindowControlsOpenSelectProviderSeekAndCloseRealMedia`
sets the seek control's position directly and checks session/control state.
It does not simulate a pointer clicking the track or prove that every successful
session callback becomes a changed visible picture. The compositor pixel tests
exercise another path. Their success does not invalidate either user report.

After repair, add a bounded regression at the missing boundary and recheck native
resize, opaque black bars and parent chrome. Preserve the single-present design;
do not revive independent child-window swaps as a workaround.

## Recorded evidence and rules for closing gates

### Historical asynchronous-video baseline

The baseline's local records under `build-dir/artifacts/gacui-video-session`
show `RelWithDebInfo` results: six GacUI CTests passed, and `test-aegisub` ran
2,626 tests with 2,590 passes, 36 existing skips and no failures. The committed
video-session rerun contains 12 named process assertions. These are historical
baseline evidence, not a claim that newer working-tree changes have been tested.

### Established unified-workspace increment

`gacui_workspace_smoke` passed these seven checks with actual libass output and
the combined editor/video controls:

1. `WorkspaceOpensSubtitleAndVideoControlsWithRealLibassPixels`
2. `WorkspaceRejectsAlreadyQueuedSubtitlePacketAfterNewEdit`
3. `WorkspaceClearsRestoresAndPreservesLatestSubtitlePixelsAcrossVideoReopen`
4. `WorkspaceApplyUndoRedoUpdatesRealOverlayAndClearsOldGlyphs`
5. `WorkspaceActiveLineSelectionSeeksSharedTimelineAndReplacesOverlay`
6. `WorkspaceFailedAndCancelledSubtitleLoadPreservesMediaDocumentAndDraft`
7. `WorkspaceShutdownRejectsQueuedMediaLoadsAndDisconnectsDocumentSignals`

The output-level check exposed the NPOT padding defect instead of accepting a
changed frame counter as success. After the shared edge-guard fix, a bounded
`until-fail:5` run passed all five repetitions of each of
`gacui_workspace_smoke`, `gacui_video_default_smoke`, and
`gacui_video_compatibility_smoke`: 15 process runs total. The surface suites include
`CompositedSurfaceReplicatesNpotSourceAndDirtyOverlayEdges`; assertions were not
relaxed to pass the original workspace failure.

After removing temporary capture diagnostics, the empty-overlay assertions were
strengthened to require every RGB byte to equal zero. A final bounded
`until-fail:3` run passed all nine process executions of the same three suites.

Local records are under `build-dir/artifacts/gacui-workspace`. In the existing
`RelWithDebInfo` configuration:

- The built `aegisub_core_link_audit` whole-archive executable exited zero.
- `aegisub_core_smoke`, `core_api_facade_smoke`, `core_c_api_smoke`,
  `core_c_api_shared_smoke`, and `provider_manager_registry_smoke` all passed.
- The final wx `Aegisub` target built with the shared GL correction, and the full
  `test-aegisub` run passed 2,590 tests with 36 existing skips and no failures,
  under a 300-second total build/test deadline. The explicit shared host/runtime
  link contract remains intact.
- All seven GacUI CTests and five core CTests passed together (12/12); the
  subsequently strengthened workspace assertions and final surface-test source
  were rebuilt and passed the bounded nine-execution run above.
- The actual `AegisubGac` executable opened its identified `VczhWindow` workspace,
  resized from 1100 x 900 to 1400 x 940, responded to a message probe and exited
  normally after `WM_CLOSE` on an isolated desktop. No global input was used.

These results establish the stated workspace/renderer cases, not native slider
clicks, the reported sustained Next behavior, active-font-initialization shutdown,
attachment-font replacement, audio/timing, other platforms or full migration.

### Established timing increment

The implemented model/UI path now provides:

- Exact `h:mm:ss.mmm` Start and End fields. `ParseEditorTime` bounds the input
  before using the existing `AssCompat::ParseTime` and canonical `FormatTime`
  round-trip; it does not add a separate time parser. The accepted range is
  `0:00:00.000` through `596:31:23.647`. Abbreviated times, comma decimals, signs
  and noncanonical component formatting are not accepted by these probe fields.
- A combined Apply for active-row text and optional selected-row timing.
  `SubtitleDocument::ApplyEdit` validates both before document mutation and
  records one history entry. Timing-only operations reuse the same document and
  selection authority; invalid ranges and unchanged values must not create edits.
- Exact millisecond display, preserving an unchanged endpoint instead of
  reparsing a rounded centisecond display. ASS saving still uses the existing
  `LegacyRounding` output contract: values round to centiseconds, so very short
  exact intervals can collapse at save. This increment does not silently change
  saving to `FrameSafeProjection` or impose a ten-hour limit.
- Start/End snap buttons using the session's accepted frame rather than a newer
  queued seek target. The model reuses `Framerate::TimeAtFrame(START/END)`,
  `ProjectAssTimeForStorage`, and `SnapSelectionToVideoRange` for CFR/VFR boundary
  semantics, opposite-endpoint conflict adjustment and shared history.

Here "displayed frame" currently means the frame accepted by the synchronous
surface upload, not independently confirmed physical parent presentation.
This distinction is material while GAC-VIDEO-002 is open; the timing controls do
not by themselves prove the user is snapping to the picture visibly on screen.

The final build of `gacui-timing-smoke` passed all six named assertions in
`tests/smoke/gacui_timing_smoke.cpp`:

1. `TimingModelAppliesSelectedRowsWithBookmarksHistoryAndSaveProjection`
2. `TimingModelRejectsInvalidAndNoopWithoutMutatingHistory`
3. `TimingModelSnapsCfrVfrBoundariesAndPreservesFrameIdentity`
4. `TimingControlsValidateDraftsAndApplyTextAndTimingAsOneHistoryEntry`
5. `TimingControlsSnapDisplayedFrameInsteadOfQueuedSeekTarget`
6. `TimingControlsRenderFrameBoundariesAndPersistSnappedTiming`

The timing assertions include malformed/overflow/reversed drafts, unchanged
history, selected-versus-active row behavior, preservation across failed/cancelled
replacement and close, exact untouched milliseconds, suppression of native time
control undo stacks, one-step mixed-edit Undo/Redo, and saved/reloaded snapped
times. Pixel checks require all RGB bytes to be zero outside the subtitle range.
The queued-seek test withholds UI dispatch until a real decoder completion is
queued, then confirms the accepted frame is still the snap source.

Final timing-increment records are under `build-dir/artifacts/gacui-timing`, all
using the existing `RelWithDebInfo` configuration:

- `build-verified.log`: `AegisubGac`, `AegisubGacVideoProbe`, and all seven GacUI
  smoke executables built successfully.
- `tests-verified.log`: all eight GacUI CTests and five core CTests passed (13/13),
  including the strengthened timing smoke source, not an earlier binary.
- `build-core.log` and `full-cpp.result.txt`: wx `Aegisub` built and the full
  `test-aegisub` run completed with 2,626 tests total, 2,590 passed, 36 existing
  skips and no failures. Exit code was zero, timeout false, with a 300-second
  total deadline.
- Changed C++ files completed clang-tidy with exit zero and no newly introduced
  `modernize-` or `performance-` warnings; existing diagnostics remain. Final
  records include `tidy-editor-final.log`, `tidy-final.log`,
  `tidy-test-final.log` and the subtitle-model analysis record.

The timing CTest uses a 120-second process-tree deadline and a 135-second CTest
deadline. It runs on an isolated desktop through owned controls/framework APIs,
without global mouse/keyboard input, focus theft or desktop switching. These
results close only the narrow timing gate, not either user-reported video defect,
audio/playback, other platforms or the complete host-migration goal.

Before declaring completion:

- [ ] Close reported defects with output-level evidence, not only state changes.
- [ ] Run the affected targets and direct tests on the final code; run the full
  C++ suite for shared infrastructure/runtime/cross-module changes and retain
  actual configuration, named checks, skips and finite timeout results.
- [ ] Revalidate integrated editing/media/open/cancel/error/close flows while
  preserving unsaved data and draining workers before runtime teardown.
- [ ] Keep automation on owned/inactive test surfaces or framework event APIs;
  do not move the user's mouse, steal keyboard focus or switch the desktop.
- [ ] For device/platform/IME/accessibility gaps that this environment cannot
  test, retain an explicit outstanding gate and report the required environment
  or user acceptance. Absence of evidence is not a successful result.
- [ ] Reconcile this tracker with the complete requested scope. Do not mark the
  active goal complete while an applicable required gate remains open, and do
  not claim full migration or remove wx based only on the probe's passing tests.

The original local `gacui-host-probe.md` is intentionally not edited or committed.
This tracker does not replace the source migration plan; it makes its outstanding
requirements and the limits of current evidence reviewable.
