# EDIT-08: cursor splitting

## Bounded ownership and behavior

This increment starts at `2cafdb16b` and implements only the three cursor
commands below. Frame-before/after splits, karaoke splitting, video-time row
insertion and independent selection history remain separate EDIT-08/EDIT-10
work. Existing Unicode-whitespace splitting is unchanged.

| Command | Default Subtitle menu | Timing policy |
| --- | --- | --- |
| `edit/line/split/estimate` | Split at cursor (estimate times) | Divide the original duration using the UTF-8 byte lengths of the two trimmed fragments. Empty combined text leaves both original ranges unchanged. |
| `edit/line/split/preserve` | Split at cursor (preserve times) | Both fragments retain the complete original time range. |
| `edit/line/split/video` | Split at cursor (at video frame) | Clamp the current frame between the source START/END frame conversions, then share that frame's END midpoint between the two fragments. |

The document reuses `subtitle_edit_ops::SplitTextAtPosition` and
`EstimateSplitTime`, extracted for both frontends by `9dd8cd6ac`. It does not
introduce another tokenizer, grapheme estimator, or ASS tag parser. The video
policy is now `subtitle_timing_ops::CursorSplitTimeAtFrame`, consumed by both
wx and Gac; extraction preserves the existing `max(first, min(current, last))`
priority even for empty/reversed frame spans. END conversion is deliberate,
not an exact frame timestamp or a raw millisecond clamp. At 25 fps, a source
`1000..3400` ms splits at `1020`, `2020`, or `3380` ms for frames before/start,
50, or end/after respectively. Nonuniform VFR behavior has separate shared
helper evidence.

Only the **active source row** splits, even if it is outside the nonempty
selected set. The actual native text selection's lower UTF-16 boundary is
converted through the existing UTF-8 offset helper. Override text counts in
Estimate's byte ratio; supplementary characters are not split into UTF-8
continuation bytes. Shared Unicode trimming applies at the two new edges.
Start/end positions still create a real empty fragment, matching wx.

The original keeps its ID, active status and selected membership. A fresh,
**unselected** clone is inserted immediately after it, retaining complete
metadata and unrelated extradata but not copied fold markers. Other selected
IDs and the distinct live Shift anchor are remapped by identity. The active
body bookmark is clamped to the shortened first fragment, not reset to zero.
The document owns commit-time fold repair and one normal ADDREM/FULL history
transaction. Undo/Redo restore source identities, full content, folds and
bookmarks; the existing history anchor-to-active fallback is unchanged.
Process-local dialogue IDs are not serialized into ASS.

All three routes reject loading, blocked owners, missing document/active or
selected sources, incomplete native text, and pending editor input. Valid or
invalid timing and Enter-committed metadata must be explicitly committed or
restored first; splitting neither silently applies nor discards them.
Preserve works without video. Estimate retains wx's video prerequisite, while
Estimate and Video reject an absent/opening/unconvertible displayed source.
The XML Subtitle menu and fallback menu use the same ordinary command registry
and existing gettext captions. No default shortcuts are added.

## Test-first and review evidence

The shared timing helper's missing-API build and editor missing-API build are
retained in `build-gacui/artifacts/edit08/`. Document tests were written before
the API and retain their initial patch and static missing-symbol receipt.

Independent review found that the initial, **uncommitted** cursor adapter only
checked timing/incomplete-body drafts. Actor, effect, layer and margin fields
are Enter-committed; split refresh would reload their old committed metadata
and discard pending input. This was introduced by the new adapter in this
working change, not by a historical committed cursor implementation. The
existing `HasPendingEdits` owner already detects these fields. A focused
regression was written before replacing the cursor guard with that existing
owner; no older structural command policy is broadened by this increment.
The final acceptance record distinguishes the retained red failure from the
corrected run.

## Reproducible validation

Run from the repository root using the existing configured trees and options:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo --target AegisubGac gacui-document-ops-smoke gacui-editor-smoke gacui-media-commands-smoke gacui-workspace-smoke --parallel
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo -R '^gacui_entry_cursor_split_http_smoke$' --output-on-failure
cmake --build build-dir --config RelWithDebInfo --target test-aegisub --parallel
```

The new native scenario uses the ordinary entry, opt-in observation,
AutomationService/native input and default menus on an isolated owned desktop.
It reuses existing complete-ASS, native geometry, grid, folding, sorting and
Recombine/timing acceptance helpers. Its initial 64-event source has mixed
scripts, accents, supplementary text, comments, hidden/offscreen fold members,
distinct metadata, unrelated extradata, styles, Info and an attachment.
Timing/text/permutations are literal independent oracles.

The same English process exercises all three cursor routes, lower-bound text
selection, start/end and whitespace-only partitions, exact original/fresh IDs,
hidden selected membership, distinct live anchors and history fallback,
pending timing/metadata refusal, explicit timing commit and split as separate
history steps, selected-fragment sorting, Recombine and direct timing.
Recombine/direct timing use a deterministic duplicate source pair after the
inserted fragments; complete-source checks prove the fragments/folds/metadata
survive shifted row indices rather than asserting only the edited pair.
Normal Save establishes the clean checkpoint without destroying history.
A distinct Chinese process reuses that profile/file, verifies complete clean
persistence, then continues a default-menu Preserve split, Undo/Redo and Save.

The video oracle uses a deterministic 640x480, 25 fps, 300-frame dummy source.
Explicit native Jump To requests must reach the actual drawn frame with the
same source generation, upload/drawn revision and owned native host before
splitting. SubtitleSync is explicitly disabled for that input scenario so
source selection cannot auto-seek away from the selected frame. This is not
real decoder/device acceptance.

The declared native budget is at most three retained attempts, two owned
process lifetimes per attempt, one non-resetting 600-second worker deadline,
610-second supervisor deadline and 625-second CTest timeout. Individual HTTP/UI
waits do not extend it. Artifacts retain failures and exact named case order;
no failed scene is deleted or counted as passing.

## Acceptance record

Raw receipts live under `build-gacui/artifacts/edit08/`, with unique native
process directories under the validation tree's `artifacts/entry-cursor-split/`.
`acceptance.json` binds the final atomic source commit, actual configuration,
key entry binary, full unit result, native result and saved ASS. No whole-tree
fingerprints or unrelated worktree artifacts are substituted.

**Accepted on 2026-10-21:** Windows x64 / RelWithDebInfo / 125% (native target
DPI 120), English and Simplified Chinese UI. The third and final declared
native attempt passes all **21 exact ordered cases** and all six feature/
composition routes in **120.25 seconds**. Its worker reports 118,753 ms and two
distinct owned normal exits: **76220 / 0** and **40996 / 0**. Complete saved
source has 64 rows after the English composition and 65 after the fresh Chinese
continuation. This is one two-process workflow, not an aggregate of separate
feature passes; both earlier failures below remain retained.

| Receipt | Actual result and classification |
| --- | --- |
| `shared-red-build.log`, `shared-red-build-native.log`, `gac-red-build-native.log` | The sandbox build stalled on worker IPC and was stopped. The native-permission test-first builds then failed for the absent shared/editor cursor APIs. The stall is not a product baseline or a pass. |
| `integrated-build-first.log`, `configure-serialized.log`, `integrated-build-serialized.log` | CTest registration changed while parallel ZERO_CHECK targets regenerated the same CMake tree, racing its LTO scratch projects. A single configure with the existing options followed by a stable-source build succeeded. No compiler or project option was changed to bypass a failure. |
| `model-editor-metadata-red.xml/log` | All three new document groups and the first two cursor editor groups passed inside their native reports. The editor then failed the newly added pending-metadata assertion, before the guard fix. Both outer CTests also rejected the missing new exact PASS-marker inventory; the runner list was corrected without weakening validation. |
| `focused-green.xml/log` | All four current document/editor/media-command/workspace CTests pass after the cursor guard and exact report inventories are corrected. |
| `composition-regressions.xml/log` | All three existing real-entry structural, Recombine/timing and sorting CTests pass against the integrated binary: 15, 15 and 17 exact cases, respectively. They are regression evidence, not replacements for the new cursor workflow. |
| `entry-first.xml/log`, raw `df8c535ec8b047268f584ac19646be60` | Failed before any named case: the new script read `grid.commands` rather than the existing producer's `grid.command_states`. The owning script was corrected; replay against the retained settled snapshot verifies all three actual command states. No product schema or guard was changed. |
| `entry-second.xml/log`, raw `c800f5d1aac84211a936911dd92c8f8e` | Four exact native cases passed, then the new scene mixed Grid and Visual observation counters over one mailbox. The strict predecessor/owner check correctly rejected Visual sequence 1 after Grid sequence 32. The scene now uses Grid observations exclusively, including video captures; deterministic mailbox replay verifies both same-process transitions and the exited-owner restart handoff. Common protocol guards remain unchanged. |
| `entry-third.xml/log`, `native-result-summary.json`, raw `97a78fe6254641538641a5cec193049b` | All 21 exact native cases pass with an explicitly empty failure array, exact route inventory and both owned normal exits. Complete source, persisted disk/profile, native fields, grid/history/identity and actual drawn-video receipts are retained. Root image inspection checks the English sorted fragments and Chinese continued split/final Save against those source receipts. No additional full cursor attempt was made. |
| `full-cpp.xml`, `full-cpp-result.json` | Complete `test-aegisub` exits zero: 2,938 cases, 2,916 passed, 22 explicit configuration/platform/runtime/renderer skips, zero failures/errors. Skips are not passes. |
| `build-observation-disabled.log` | The ordinary observation-disabled Gac application also builds in its existing Windows x64 RelWithDebInfo configuration. This is compile evidence, not a second native workflow run. |
| `tidy-summary.json`, `tidy-runs.json`, `tidy-added-diagnostics.json` | All nine changed C++ TUs and the actual observation-enabled Gac entry TU parse with exit zero. Added-line primary diagnostics contain zero modernize/performance warnings and 32 nonblocking readability findings. Full-TU/header diagnostics are retained separately; this is not a warning-free claim or an independently rerun HEAD diagnostic baseline. Wrong target alias, missing-PCH and argument-wrapper attempts and the superseded editor analysis remain retained. |

### Requirement evidence

| Requirement | Evidence |
| --- | --- |
| CFR before/start/interior/end/after clamp, zero/reversed spans, nonuniform VFR | `subtitle_timing_ops.cursor_split_uses_end_boundary_of_clamped_cfr_frame`; `subtitle_timing_ops.cursor_split_uses_nonuniform_vfr_midpoints_and_endpoint_frames` |
| Three policies, Unicode/reversed selection, original/fresh IDs, metadata/folds and model save/history | `DocumentCursorSplitStrategiesPreserveUnicodeSourceIdentitySelectionFoldsAndSaveCheckpoint` |
| Absent sources/selection/video time, blank and endpoint partitions | `DocumentCursorSplitRejectsMissingSourcesAndVideoTimeAndHandlesEmptyTextEndpoints`; native `EntryCursorSplitPreserveStartBoundaryCreatesEmptyFragmentAndHistory`, `EntryCursorSplitPreserveEndBoundaryCreatesEmptyFragmentAndHistory`, `EntryCursorSplitEstimateWhitespaceOnlyRetainsBothOriginalTimes` |
| Active-only source ownership, hidden selected rows and live anchor | `DocumentCursorSplitPreservesLiveShiftAnchor`; `EntryCursorSplitPreserveSelectionStartUnicodeHiddenRowsIdsAndUndoRedo` |
| Actual native lower selection boundary, stale-model-bookmark witness, ready/opening video gates | `EditorCursorSplitModesTrackVideoReadinessAndNativeSelection`; `EntryCursorSplitEstimateUsesTrimmedUtf8BytesAndPreservesOriginalSelectionIds` |
| Timing drafts, incomplete Unicode, pending metadata and explicit commit boundaries | `EditorCursorSplitRefusesTimingDraftsAndIncompleteUnicode`; `EditorCursorSplitPreservesPendingMetadataUntilExplicitCommit`; `EntryCursorSplitValidAndInvalidTimingDraftsDisableAllThreeRoutes`; `EntryCursorSplitPendingNativeMetadataDisablesAllThreeRoutesWithoutDataLoss`; `EntryCursorSplitExplicitTimingAndSplitHaveSeparateUndoRedoBoundaries` |
| Actual drawn-frame source/host identity and literal timing at five frame partitions | `EntryCursorSplitVideoBeforeStartUsesDrawnIdentityAndEndMidpoint`, `EntryCursorSplitVideoStartFrameUsesDrawnIdentityAndEndMidpoint`, `EntryCursorSplitVideoInteriorFrameUsesDrawnIdentityAndEndMidpoint`, `EntryCursorSplitVideoEndFrameUsesDrawnIdentityAndEndMidpoint`, `EntryCursorSplitVideoAfterEndUsesDrawnIdentityAndEndMidpoint` |
| Same-session selected-fragment sorting, Recombine and direct timing | `EntryCursorSplitSameSessionSortMovesFragmentsByIdentityAndHistory`; `EntryCursorSplitSameSessionRecombinePreservesSplitFragmentsFoldsAndSurvivorId`; `EntryCursorSplitSameSessionDirectTimingRetainsCombinedSourceAndHistory` |
| Full disk checkpoint, same-profile fresh Chinese process, continued native split/history/save and normal exits | `EntryCursorSplitNormalSaveAndHistoryRetainCompleteAssCheckpoint`; `EntryCursorSplitChineseSameProfileRestartReopensCompleteSourceCleanHistory`; `EntryCursorSplitChineseDefaultMenuContinuesPreserveAndUndoRedo`; `EntryCursorSplitCombinedContinuationNormalSaveAndBothNormalExits` |

## Explicit limits

The four focused CTests, three existing native composition regressions and the
new cursor workflow are eight distinct passing CTests executed in separate
selections, not a single eight-test run. Complete C++ tests and the two Gac
build configurations have their own receipts. Independent correctness review
confirmed the pending-metadata fix and found no remaining actionable finding;
independent test-gap/assertion review verified the literal oracles, full-source
composition, report inventories and the corrected producer/mailbox ownership.
Those reviews are static evidence, not additional passing native runs.

Other platforms, DPI scales, real OS IME, physical OS-hover behavior, real media
decoder/device output and exhaustive loading/blocked-owner or video-readiness
null/unloaded callback partitions were not executed by this increment. The
incomplete-surrogate refusal has focused editor coverage, not an HTTP JSON
serialization claim. No unidentified product failure remains in the exercised
cursor scenarios; the located precommit adapter issue is fixed and the two
located harness failures are retained, not counted as passes. This batch does
not certify or alter the separate existing stability investigations, nor does
it implement frame/karaoke splits, video-time insertion or selection history.
