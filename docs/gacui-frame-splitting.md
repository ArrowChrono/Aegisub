# EDIT-08: current-frame splitting

> Evidence availability: some historical artifact paths in this document are no longer present at their original locations. See the [validation artifact index](gacui-validation-artifact-index.md) for the checked paths and archive locations.

## Bounded ownership and behavior

This increment starts at `d02f46859`, following the cursor-splitting increment.
It adds only the two current-frame commands below. Karaoke splitting,
video-time row insertion and independent selection history remain separate
work. The existing three cursor policies are composition dependencies, not
additional features of this increment.

| Command | Default Subtitle menu | Timing policy |
| --- | --- | --- |
| `edit/line/split/before` | Split lines before current frame | Inside a source's inclusive frame span, end the original at the previous frame's END boundary and start its copy at the current frame's START boundary. |
| `edit/line/split/after` | Split lines after current frame | Inside a source's inclusive frame span, end the original at the current frame's END boundary and start its copy at the next frame's START boundary. |

The timing policy is shared by wx and Gac through
`subtitle_timing_ops::ApplyFrameSplit`. Source membership uses
`FrameAtTime(copy.Start, START)` and `FrameAtTime(copy.End, END)`, including
`agi::Time`'s existing implicit **centisecond rounding**. It must not silently
be replaced with raw `GetMillisecond()` membership. Only the endpoints required
by the chosen branch change; other endpoints retain their raw millisecond
values. Neither mode estimates text duration nor uses the cursor policy's
clamp.

If the current frame is outside that inclusive source span, **both commands
leave the original unchanged** and create a copy spanning the current frame's
START and END boundaries. This is the existing wx fallback, not an error or a
clamped in-source split. For a `1000..3400` ms source at 25 fps:

| Current frame | Before: original END / copy START | After: original END / copy START |
| --- | --- | --- |
| 25, source START frame | `980 / 980` | `1020 / 1020` |
| 50, interior | `1980 / 1980` | `2020 / 2020` |
| 84, source END frame | `3340 / 3340` | `3380 / 3380` |
| 0, outside earlier | Original unchanged; copy `0..20` | Original unchanged; copy `0..20` |
| 299, last frame of a 300-frame video and outside later | Original unchanged; copy `11940..11980` | Original unchanged; copy `11940..11980` |

First-frame and single-frame degeneracies intentionally retain legacy
behavior. Assignment through `agi::Time` clamps a negative endpoint to zero;
a split at a source START frame can otherwise leave an original's END before
its START. Zero-duration and inverted ranges are not normalized by this
migration. The last actual video frame is permitted, and its next boundary is
extrapolated by the existing timecode implementation. Nonuniform VFR uses the
loaded timecode table's START/END boundaries, not a nominal FPS interval.

Unlike cursor splitting, frame splitting operates on **all selected source
rows**, even when the active row is not a selected member. It reuses
`subtitle_editor_ops::DuplicateLines` and the document's ordinary duplicate
transaction. Copies follow each contiguous selected source run in source
order, not one insertion after the active row. Every original retains its ID;
each copy receives a distinct fresh ID. The result selects only the copies,
with the first copy active, its Shift anchor active and its body bookmark
reset to zero. Hidden selected rows remain source members and are not skipped.

Complete selected fold groups are copied with fresh fold IDs and their
collapsed state. Partial copies lose the copied fold markers. Original fold
groups and unrelated extradata remain intact. Exact multilingual/ASS text,
comments and row metadata are copied without trimming, tag splitting or
retiming `\t` and `\move`. Styles, Info and attachments are not rewritten by
the command. A frame split is one normal ADDREM history transaction; Undo/Redo
restore complete source content, IDs, folds, selected membership and native
bookmarks. Normal Save establishes the clean checkpoint without deleting that
history. Dialogue IDs are process-local and are not serialized into ASS.

Both routes reject loading or blocked owners, missing document/active or
selected sources, incomplete native Unicode input, and **all pending editor
input**. Valid/invalid timing and Enter-committed metadata must be explicitly
committed or restored first. A split never silently commits or discards them.
Video must be loaded, not opening, have loaded timecodes and have a current
frame in the actual video's range. The new frame consumer also requires the
owner to acknowledge the current frame as actually drawn without presentation
failure; accepted/uploaded video alone is not that acknowledgement. The native
Subtitle menu uses the ordinary command registry, existing gettext captions
and no new default keyboard shortcuts.

## Provenance and located issue

The shared duplicate/fold implementation was extracted by `3e9156999` while
leaving the wx timing callback at its boundary. This increment extracts that
callback into `ApplyFrameSplit` and consumes it from both frontends, rather
than duplicating the policy in Gac. The older timing behavior is traceable to
`2f14c395e7`; noncontiguous duplicate selection structure is traceable to
`9b69ce7a27`. The legacy endpoint degeneracies above are preserved behavior,
not newly introduced defects or repairs in this increment.

Independent review located an issue in the **new, uncommitted frame-command
consumer**: its first guard accepted `snapshot.displayed_frame`, which is
published after upload/`on_frame_ready`, before the surface necessarily draws
that frame. It could therefore act on an accepted frame while the surface
still showed its predecessor, or after a presentation failure. The owning
video boundary already provides `VideoWindow::IsCurrentFrameDrawn()` and
`HasPresentationFailed()`. The new frame adapter must consume that actual-draw
acknowledgement rather than infer it from loaded state.

The existing displayed-video callback originated in `8ff627bcfd` and was
expanded in `0b49f5f980`; the draw utility is present in `455ee64a73`. These are
dependency provenance, **not an introducing commit for the new uncommitted
consumer issue**. This increment does not broaden the older cursor/snap guard
policies or claim to have repaired an older shared extraction regression.
The focused presentation regression was written before its field/guard fix;
the retained red and final outcome belong in the acceptance record below.

## Test-first and reproducible validation

The new shared timing tests preceded the API and its implementation. The
retained missing-API compiler failure is `shared-red-build.log`. Document tests
preceded the document API and retain `document-test-first.patch` plus the
static missing-symbol receipt `document-test-first.txt`. Initial editor tests
preceded their API and retain `editor-test-first.patch` and
`editor-red-build.log`. The later actual-draw regression retains
`editor-presentation-test-first.patch` and
`presentation-missing-field-red.log`. Those compiler failures establish
test-first ordering, not behavioral detection. With the new field and owner
wiring present but before the consuming guard fix, the focused editor CTest
then failed the actual-draw assertion. Its native `editor-result.txt` passed
the two preceding frame groups before reporting `STATUS failed` and
`Frame split accepted an uploaded but unpresented frame or failed presentation`.
That is the behavioral regression receipt, retained as
`presentation-runtime-red-test.log` with native directory
`gacui-editor-00a08a3c842f4fe8b1e59487a1f8b009`.

Artifacts for this increment belong under `build-gacui/artifacts/edit08-frame/`.
The native frame scene writes unique process receipts beneath the validation
tree's `artifacts/entry-frame-split/`; previous cursor artifacts do not count as
current frame acceptance. Run from the repository root using the configured
trees and their existing options:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo --target AegisubGac gacui-editor-smoke gacui-media-commands-smoke gacui-workspace-smoke --parallel
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo -R '^gacui_entry_frame_split_http_smoke$' --output-on-failure
cmake --build build-dir --config RelWithDebInfo --target test-aegisub --parallel
```

The new native scene uses the ordinary entry, opt-in instrumentation,
AutomationService/native input and default localized menus on an isolated
owned desktop. Its 64-event source includes mixed scripts, supplementary text,
comments, hidden/offscreen fold members, distinct metadata, unrelated
extradata, two styles, Info and an attachment. Complete ASS fields, ordering,
folds and IDs have literal independent oracles; successful route invocation
alone is not acceptance.

The intended same-session English workflow covers both commands, source
START/interior/END, first/last video frame, out-of-source fallback,
single-frame ranges, hidden full-fold and noncontiguous selections, reset
bookmarks, drafts, Undo/Redo, explicit timing commits, cursor splitting,
selected sorting, Recombine and direct timing. It saves the complete combined
source. A distinct Chinese process then reuses that profile/file, verifies
clean full-source persistence, explicitly loads its video because linked-file
loading is disabled, continues a native frame split, exercises Undo/Redo and
saves normally.

The deterministic video has 640x480 dimensions, 25 fps and 300 frames. The VFR
stage explicitly loads 300 alternating 40/80 ms timestamps, checks an advanced
timing revision without a changed video generation and uses frame 50 at
3000 ms; its Before/After boundaries are `2960`/`3020` ms. Each native seek must
reach the exact drawn frame with matching source/timing identity,
upload/drawn revision and owned native host before menu input. Subtitle Sync is
disabled so source selection cannot seek away from that accepted frame. This
is not real-decoder or physical-device acceptance.

The declared budget is at most three retained native attempts, two owned
process lifetimes per attempt, one non-resetting 600-second worker deadline,
a 610-second supervisor deadline and a 625-second CTest timeout. Grid-only
observations use one never-reset sequence over the mailbox, including process
handoff; command states use the existing producer schema. The supervisor
requires the exact ordered 26-case inventory, all six command/composition
routes, an explicitly empty failure array and two distinct typed normal
process exits. Failed scenes and earlier attempts are not removed or counted
as passes.

## Retained native failures

All three permitted full attempts are retained; a later success cannot erase
an earlier failure. The unknown/blocking classifications in the chronological
notes below describe the evidence available at that stage. The subsequent
controlled causal closure and the separately budgeted post-fix acceptance are
recorded in the acceptance section, not retroactively assigned to those runs.

- Attempt 1 (`889bcf6eec5c4e29ab05a0f83a1d88fc`) stopped after the first
  13 cases with a three-second Controls HTTP timeout. The hidden-fold split
  itself had already passed its exact complete-source/identity/fold oracle in
  observation 140. No further input, including Undo, was sent before the
  failing observation 141; its request remains unconsumed. Native inventory
  later showed an Unsaved subtitle changes modal and a disabled main window.
  The native modal can starve the queued AutomationService work, but why the
  close/discard request originated is **not established**. Timer failure and
  file-consumption exceptions are hypotheses, not a located root cause or an
  introducing commit. No speculative product patch or timeout increase was
  made. The same hidden split/history path passed in attempt 2. This remains
  a recorded runtime unknown, not a fixed defect or an overall pass.
- Attempt 2 (`8c387c291f73492eab58b8f5fe39ea7a`) passed the first 24 cases,
  including the full English composition/save and clean Chinese restart,
  before the new scene supplied serialized ASS text to a native-body caret
  oracle. Row 0 has unrelated extradata: serialization prefixes its text
  with `{=0}`, while the canonical editor body correctly omits that reference.
  The reused `CursorSplit-Caret` helper introduced by `d02f46859` assumes its
  serialized body is also native text; this new caller first violated that
  assumption on a metadata-bearing row after reload. The frame scene now
  performs that one native caret input explicitly and checks the same exact
  `1..3` bookmark against independently expected canonical text. Shared cursor
  helpers and all complete-ASS/extradata assertions remain unchanged.
  `attempt2-bookmark-replay.json` records the actual retained Controls replay:
  old serialized-text oracle has zero matches and reproduces the failure;
  canonical expected text has one match and the exact bookmark passes.
  The failure-only CDB collector completed, wrote a dump and detached; this
  is not a crash or evidence that the earlier timeout recurred.
- Attempt 3 (`3e5be5fb825444728f563e05096c0a8b`) stopped after 15 cases,
  while waiting for the first post-VFR seek to be presented, before any VFR
  split input. The Controls timeout was only the surface symptom: the owned
  process had exited with `0xC0000409` (native fail-fast). The noninvasive CDB
  launcher returned zero but explicitly could not examine the exited process;
  this is **not** a successful stack capture. The native crash remains a
  blocking unknown. The initial three-attempt budget is exhausted: no fourth
  unchanged full scene is used to seek a pass. A separately bounded diagnostic
  phase permits at most two prefix executions, each with a 240-second worker
  deadline. One temporary observer-exception receipt and native crash capture
  are diagnostic-only, not shipping changes or acceptance results.
The diagnostic phase is also exhausted. Its first prefix ran under CDB's
child debugger, reached six cases and hit the predetermined 240-second
worker deadline; first-chance exception overhead makes that result
inconclusive, not a reproduction. Its second prefix used an owned-PID
unhandled-exception collector, reached 16 cases including VFR Before and its
history restore, then stopped at an explicit diagnostic sentinel. No
unhandled dump or observer-exception receipt was produced. That is a bounded
non-reproduction, not a full-scene pass or evidence that the earlier crash
was fixed. The temporary observer diagnostic was removed byte-for-byte and
the actual entry source was force-recompiled to prevent a preserved-timestamp
cache hit. No speculative product fix is included.

The existing Windows Error Reporting record independently identifies attempt
3's PID and application timestamp. It records `ucrtbase.dll`, exception
`0xC0000409` and exception data `7`, consistent with
`FAST_FAIL_FATAL_APP_EXIT`, not a demonstrated stack-cookie failure. Its
`18:51:14.4165127Z` event is about 404 ms after Controls request 983 began and
2.615 seconds before timeout diagnostics started. That request's own timeout
and later debugger attach therefore cannot explain the earlier fatal exit.
The report contains no dump or caller stack; an abort/terminate caller and its
introducing commit remain unknown. The raw report and structured interpretation
are retained as `attempt3-Report.wer` and `attempt3-wer-summary.json`.

One separately bounded run of the four affected existing workflows used the
frozen executable and matching PDB with owned-process unhandled-exception
capture. Structural editing, Recombine/timing and sorting passed, including
both normal process lifetimes each. Cursor splitting stopped after nine cases
when its mailbox reader encountered a sharing violation opening the freshly
renamed `workflow.result`; its native process remained alive until failure
cleanup. This is a located, independent observation-protocol failure, not a
reproduction of the frame fail-fast. Seven owned collectors completed with
zero capture errors and zero matching dumps. Exact inventories and normal-exit
types are retained in `affected-regression-summary.json`; no full cursor pass
or new frame acceptance follows from that run.

Read-only inspection of attempt 2's normal-break dump reached the true
145-frame UI-thread unwind bottom, with 19 finite DXGI hook blocks and about
400 KiB of committed stack headroom. It does not prove stack exhaustion or
explain attempt 3's separate fail-fast. Its matching incremental PDB was
subsequently overwritten, so no mismatched symbols were forced. The pending
independent regressions preserve the executable/PDB pair before running.
## Acceptance record

**The current-frame increment is accepted on Windows x64 / RelWithDebInfo.**
This does not complete the remaining EDIT-08 karaoke/video-time-insertion
family. All earlier failed attempts and diagnostic limitations above remain
part of the record; none is replaced by the later acceptance.

The blocking investigation now has a controlled causal reproduction, documented
in [request rename and queued Controls lifetime](gacui-entry-persistence.md#request-rename-accepted-close-and-queued-controls-lifetime).
Commit `2471fe711d` introduced a request reader without delete sharing, and
`6134f79ce7` introduced HTTP shutdown only after the main run loop returned.
A real retained-DELETE request provokes the observer's read-error/fail-close
path; one genuinely queued Controls callback then reaches a detached main
native host and the framework's terminate path. The matching full-memory
inspection binds the destroyed interface to the application's actual main
window. The original attempt-3 dump has the same fatal signature, but does
not preserve the historical request that triggered it. The fixes grant the
reader the required sharing and stop HTTP at accepted close/pre-detach,
without weakening invariants, suppressing I/O errors or increasing timeouts.

One new post-root-cause frame execution, and only one, uses the frozen
age-125 executable/PDB pair under `post-request-fix/binary/`. Its executable
SHA-256 is `5652361933774E4FF1B91451D607B42EC1B131684C2DE0979205C763E30C033B`.
The native directory is
`build-gacui-preferences-validation/artifacts/entry-frame-split/gacui-entry-persistence-3ff1b07cdb6042fc89755062294c8af1-profile Ω space/`.
It completes the exact ordered 26-case inventory, all six command/composition
routes, an explicit empty failure array and two distinct typed normal exits.
The supervisor records 169,534 ms, no timeout and the unchanged 610-second
deadline; CTest records 169.97 seconds with its unchanged 625-second cap.
These are measured scenario durations, not inferred per-command latency.

The primary review inspected the English combined-save and Chinese final-save
PNG captures against their complete-source receipts. The English checkpoint
retains the composed fragments/folds and clean saved state; the fresh Chinese
continuation shows its own localized UI, selected fresh frame copy at
`1.98..2.02` seconds, and clean saved state. Capture metadata binds each to
its actual owned process/window/DPI, not an archived image. The scene also
checks the separate VFR frame-50 `2960/3020` ms boundaries before restarting
with its deterministic CFR video.

| Receipt | Actual result and classification |
| --- | --- |
| `shared-red-build.log` | Retained test-first compiler failure for the missing shared frame API. |
| `document-test-first.patch`, `document-test-first.txt` | Test-first document patch and static missing-symbol receipt, not a passing runtime result. |
| `editor-red-build.log` | Retained test-first compiler failure for the missing editor frame API. |
| `editor-presentation-test-first.patch`, `presentation-missing-field-red.log` | Actual-draw regression precedes its consumer contract; missing-field compiler red retained as ordering evidence, not behavioral proof. |
| `presentation-runtime-red-build.log`, `presentation-runtime-red-test.log`; native `gacui-editor-00a08a3c842f4fe8b1e59487a1f8b009/editor-result.txt` | The new field/owner wiring compiles without the consuming guard. `gacui_editor_smoke` fails with exit 8; the two preceding frame groups pass, then the exact uploaded/unpresented-frame assertion fails. This is the located pre-fix capability failure; the assertion short-circuits before mutation, so the red run does not demonstrate a mutating command. The guarded editor run `gacui-editor-5e4866dbac9743e4b883ffd02383156b` reports all 40 cases passed, including all three frame cases. |
| `full-cpp-first.log`, `full-cpp.xml`; `full-cpp-final.log`, `full-cpp-final-summary.json`; post-fix `request-fix-full-cpp-build-owned.log` | The complete `test-aegisub` target again completes 2,942 cases, 2,920 passed, 22 explicit skips and zero failures after the lifecycle repair. Complete start/end/result boundaries are retained; skips are not passes. A subsequent mistaken call to a nonexistent `test-aegisub.exe` did not execute another suite or produce XML, and is not counted as validation. |
| `focused-tests.log`, `focused-receipts.json`; post-fix `request-fix-focused.log`, `request-fix-gates-summary.json`, build-tree `artifacts/request-fix-focused.xml` | Five integrated CTests pass. Complete native result files, not the wrapper's shortened stdout, record document 34, editor 40, media-command 15 and workspace 52; the real observation workflow has ten cases including retained-DELETE request and canceled close. |
| `gacui_entry_frame_split_http_smoke`; `post-request-fix/native-ctest.log`, build-tree `artifacts/edit08-request-fix-native.xml` | One post-root-cause execution passes all 26 ordered cases, six exact routes, two distinct normal-zero process exits and the combined English-save/Chinese-restart continuation. The three earlier full failures and all diagnostics remain retained. |
| `affected-regressions-captured/regression-native.xml`, `affected-regression-summary.json`; post-fix `post-request-fix/native-ctest.log`, `post-request-fix/structural-ctest.log` and their build-tree XML reports | The earlier cursor failure after nine cases remains retained. One post-fix execution per affected workflow passes structural 15, Recombine/timing 15, sorting 17 and cursor 21 cases, each with two distinct normal-zero exits. The exact first regex omitted `structural_editing`, so that target ran separately once rather than rerunning the others. The existing two-case mailbox contract also passes. These separate regressions complement, not replace, the new 26-case composed frame workflow. |
| `ordinary-configure.log`, `ordinary-build.log`; post-fix `request-fix-ordinary-build.log`, `request-fix-wx-build.log` | Both the existing instrumentation-disabled GacUI target and affected wx frontend link successfully. This is compile evidence, not another native acceptance configuration. |
| `tidy-summary.json`, per-TU logs/YAML; `review.json`; post-fix `request-fix-main-tidy.log`, `request-fix-observer-tidy.log` | All 11 feature TUs parse and exit zero; no added-line modernize/performance diagnostics remain. The changed entry/observer is rechecked with the separate compile database. Thirteen earlier initializer warnings were corrected without changing values/oracles; readability-only warnings remain nonblocking. Independent final feature and lifetime reviews find no blocking source issue, with static-review and race-regression limitations explicit. |
| `acceptance.json` | Final source commits, unchanged tested binary/configuration, report paths, exact inventories, screenshots and selected key fingerprints are bound after the atomic commits. |

### Requirement evidence

Except for the executed full C++ row, names below identify implemented tests
and the required native scene inventory, not an assertion that those Gac/native
tests have already passed.

| Requirement | Evidence |
| --- | --- |
| Inclusive CFR membership and out-of-source fallback | `subtitle_timing_ops.frame_split_preserves_inclusive_cfr_endpoints_and_outside_fallback`; `EntryFrameSplitBeforeOutsideEarlierPreservesOriginalAndSelectsFrameCopy`; `EntryFrameSplitAfterLastVideoFramePreservesOriginalAndSelectsFrameCopy` |
| Source START/interior/END for both modes | `EntryFrameSplitBeforeStartBoundaryPreservesLegacyExtent`; `EntryFrameSplitAfterStartBoundaryUsesAdjacentBoundary`; `EntryFrameSplitBeforeInteriorUsesPreviousEndBoundary`; `EntryFrameSplitAfterInteriorUsesNextStartBoundary`; `EntryFrameSplitBeforeEndBoundaryUsesAdjacentBoundary`; `EntryFrameSplitAfterEndBoundaryUsesAdjacentBoundary` |
| First/single-frame and finite-timecode endpoint behavior | `subtitle_timing_ops.frame_split_retains_legacy_first_and_single_frame_ranges`; `DocumentFrameSplitKeepsLegacySingletonFirstLastAndOutsideFrameEndpoints`; `EntryFrameSplitBeforeFrameZeroPreservesLegacyClamping`; `EntryFrameSplitAfterSingleFramePreservesLegacyTiming` |
| Existing ASS precision, raw untouched endpoints and nonuniform VFR | `subtitle_timing_ops.frame_split_uses_existing_ass_precision_for_source_membership`; `subtitle_timing_ops.frame_split_uses_nonuniform_vfr_boundaries_not_cursor_clamping`; `EntryFrameSplitVfrBeforeUsesLoadedTimecodesAndDrawnFrame`; `EntryFrameSplitVfrAfterUsesLoadedTimecodesAndDrawnFrame` |
| Selected-source ownership, active nonmember, metadata/folds/IDs, model save/history | `DocumentFrameSplitUsesSharedRunCopiesAndPreservesMetadataFoldsAndHistory`; `EditorFrameSplitRoutesUseSelectedSourcesAndRestoreNativeHistory` |
| Hidden full-fold members, noncontiguous run ordering, copy-only selection and zero bookmark | `EntryFrameSplitHiddenSelectedFoldCopiesMetadataIdsAndCollapse`; `EntryFrameSplitNoncontiguousRunsSelectOnlyFreshCopiesAndResetBookmark` |
| Missing sources/selection/video, invalid frames and first/last video enablement | `DocumentFrameSplitRejectsMissingSelectionAndInvalidVideoInputsBeforeMutation`; `EditorFrameSplitGuardsPendingInputAndAcceptsFrameEndpoints`; `EntryFrameSplitInitialCompleteAssAndVideoGuards` |
| Actual-drawn rather than merely accepted/uploaded frame | `EditorFrameSplitRequiresPresentedFrameBeforeMutation`; native `FrameSplit-Ready` exact frame/source/timing/host and upload/drawn-revision checks |
| Pending metadata, timing/incomplete Unicode and explicit commit boundaries | `EditorFrameSplitGuardsPendingInputAndAcceptsFrameEndpoints`; `EntryFrameSplitPendingNativeMetadataDisablesBothRoutes`; `EntryFrameSplitValidAndInvalidTimingDraftsDisableBothRoutes`; `EntryFrameSplitExplicitTimingAndFrameSplitHaveSeparateUndoRedo` |
| Same-session cursor split, sorting, Recombine and direct timing | `EntryFrameSplitSameSessionCursorSplitPreservesFrameCopyIdentity`; `EntryFrameSplitSameSessionSortMovesCursorFragmentsByIdentity`; `EntryFrameSplitSameSessionRecombineRetainsFrameCursorFragmentsAndFolds`; `EntryFrameSplitSameSessionDirectTimingRetainsCombinedSource` |
| Complete normal Save checkpoint, fresh Chinese process and continued native split/history/save | `EntryFrameSplitNormalSaveAndUndoRedoRetainCompleteAssCheckpoint`; `EntryFrameSplitChineseRestartReopensCompleteSourceAndCleanHistory`; `EntryFrameSplitChineseMenusContinueFrameSplitAndUndoRedo`; `EntryFrameSplitCombinedContinuationNormalSaveAndBothNormalExits` |

## Explicit limits

Current executed evidence is Windows x64 / RelWithDebInfo for the complete C++
suite and this increment's own native workflow at 120 DPI / 125%, with actual capture DPI,
process identities, timing, screenshots, normal exits and persisted complete
sources in its receipts. Other platforms, DPI scales, real OS IME, real media decoders and physical
devices have not been exercised. The focused incomplete-surrogate case is
not an HTTP JSON serialization claim. Test counts alone do not prove the
same-session/restart composition boundaries.

All failures retain their root/introduction or unknown classification. The
automated causal/queued-close diagnostic failures are not promoted to passes;
their usable dynamic observations and missing exit-code receipt are recorded
separately. This increment does not certify unrelated stability investigations,
implement karaoke splitting/video-time insertion/selection history, or turn
unexecuted configurations into passing results.
