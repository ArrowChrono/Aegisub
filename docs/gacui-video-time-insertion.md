# EDIT-08: video-time row insertion

## Behavior and ownership

`subtitle/insert/before/videotime` and
`subtitle/insert/after/videotime` insert beside the active **source** row,
independently of which other rows are selected or visible. They are mounted
beside ordinary insertion in the default localized Subtitle menu.

The existing shared `subtitle_editor_ops::CreateLineAtVideoTime` creates a
fresh dialogue: only Style is inherited. Text, Actor, Effect, comment state,
Layer, margins and extradata retain fresh-dialogue defaults. The inserted row
has a new identity and becomes the only selected/active row, with a reset text
bookmark. All original rows retain their fields and identities. The document
uses the same insertion/history transaction as ordinary insertion, including
fold normalization, one ADDREM commit, Undo/Redo and saved checkpoints.

The editor requires a loaded document, active row and selection, no loading,
external command block or pending input, and a valid **actually drawn** video
frame with loaded timecodes. An uploaded frame alone is insufficient. Native
metadata and valid/invalid timing drafts are neither applied nor discarded by
these commands. The existing current-frame split and the new insertion routes
share this presented-frame policy without changing cursor-split policy.

Time is `TimeAtFrame(frame, START)`, not the raw frame timestamp, END boundary,
nominal FPS conversion or neighboring subtitle timing. START uses the existing
adjacent-boundary policy. Start receives that value and End receives that raw
value plus `Timing/Default Duration`; assignment through `agi::Time` retains
its existing clamp. In particular, at 25 fps frame zero START is -20 ms: with
1370 ms default duration the new range is **0..1350**, not 0..1370. No shared
timing arithmetic or validation policy is changed by this increment.

| Native input | Literal expected range with 1370 ms duration |
| --- | --- |
| CFR 25 fps, first frame 0 | `0..1350` ms |
| CFR 25 fps, interior frame 50 | `1980..3350` ms |
| CFR 25 fps, last frame 299 | `11940..13310` ms |
| Alternating 40/80 ms VFR, frame 50 (timestamp 3000 ms) | `2960..4330` ms |
| Chinese fresh-process continuation, CFR frame 25 | `980..2350` ms |

## Verification contract

The native scenario is
`tests/smoke/gacui_entry_video_insert_http_scenario.ps1`, registered as
`gacui_entry_video_insert_http_smoke`. It has one initial bounded attempt,
600-second immutable worker deadline, 610-second supervisor deadline and
625-second CTest cap. A failure is retained and diagnosed before any separately
declared changed-source or diagnostic attempt; unchanged retries do not turn
the result green.

The scenario starts with 64 multilingual events, comments, collapsed/expanded
folds, unrelated extradata, complete styles/Script Info and an attachment. It
checks exact complete ASS, IDs, fold projection, selection, bookmarks, history
and on-disk state. Native input uses the actual default XML menus, not a test
command endpoint. Each seek must reach matching requested/displayed/drawn
frame identities, source generation, timing revision, upload/draw revision and
the owned native process/window/surface.

Both insertion routes then remain in one continued document with an explicit
timing commit and Unicode cursor split. Normal Save, saved-checkpoint
Undo/Redo, a distinct Chinese same-profile process, both localized insertion
routes and another normal Save exercise persistence and continued ownership.
The supervisor requires all 15 ordered cases, the exact three-route inventory,
an explicit empty failure array and two distinct typed normal-zero exits.

| Requirement | Evidence |
| --- | --- |
| Fresh defaults, Style only, active source/nonmember after a collapsed fold, IDs/folds/history/save | `DocumentVideoInsertUsesFrameTimeFreshFieldsAndFoldedSourceWithHistory` |
| No document/active source, first/last document insertion, raw zero/negative START clamp | `DocumentVideoInsertHandlesFrameZeroAndRejectsMissingActiveWithoutHistory` |
| Presented VFR START, both routes and native reverse bookmark Undo/Redo | `EditorVideoTimeInsertRoutesUsePresentedVfrStartAndNativeHistory` |
| Loading, missing/invalid/opening/unpresented frame, external block, metadata/timing/incomplete Unicode preservation | `EditorVideoTimeInsertGuardsPreserveDraftsSourceAndHistory` |
| Native no-video and pending-field refusal | `EntryVideoInsertInitialCompleteAssAndNoVideoGuards`; `EntryVideoInsertPendingNativeMetadataDisablesBothRoutesWithoutMutation`; `EntryVideoInsertValidAndInvalidTimingDraftsDisableBothRoutes` |
| Literal first/interior/last CFR and VFR boundaries | `EntryVideoInsertCfrFirstFrameBeforeClampsStartButRetainsLegacyDurationEndpoint`; `EntryVideoInsertCfrInteriorAfterUsesStartBoundaryAndFreshDefaults`; `EntryVideoInsertCfrLastFrameBeforeCommentCopiesOnlyStyle`; `EntryVideoInsertVfrBeforeUsesDrawnStartBoundaryAndSeparateTimingHistory` |
| Hidden selected sources and only one active-source insertion | `EntryVideoInsertHiddenSelectedRangeInsertsOnlyAtActiveSourceAndSelectsFreshRow` |
| Same-session composition and saved checkpoint | `EntryVideoInsertVfrAfterContinuesSameDocumentWithBothFreshIdentities`; `EntryVideoInsertSameSessionCursorSplitRetainsBothInsertedRowsAndCompleteSource`; `EntryVideoInsertNormalSaveAndUndoRedoRetainCombinedCompleteAssCheckpoint` |
| Chinese same-profile restart, both localized routes and continued Save/normal exits | `EntryVideoInsertChineseRestartReopensCompleteSourceAndCleanHistory`; `EntryVideoInsertChineseBeforeMenuContinuesSavedSourceAndUndoRedo`; `EntryVideoInsertChineseAfterMenuRetainsBothContinuedFreshRows`; `EntryVideoInsertCombinedContinuationNormalSaveAndBothNormalExits` |

## Acceptance record

**This increment is accepted on Windows x64 / RelWithDebInfo.** The final
focused batch passes document 36, editor 42, media-command 15 and workspace 52
cases, taken from complete native result files, not shortened console lists.
The complete C++ target runs 2942 tests: 2920 pass, 22 explicit skips, no failure.
Ordinary instrumentation-disabled GacUI and wx targets both link. Six changed
C++ translation units parse with the separate tidy database, with no new-line
modernize/performance diagnostics; independent static review has no remaining
blocker after the corrections below.

One, and only one, full native video-insertion attempt passes all 15 ordered
cases, three exact routes, empty failures and two typed normal-zero exits
(PIDs 76784 and 89564). Its directory is
`build-gacui-preferences-validation/artifacts/entry-video-insert/gacui-entry-persistence-cbd5430d33c645018ce4583e8eed9e83-profile Ω space/`.
The supervisor measures 91677 ms, with no timeout and its unchanged 610-second
deadline; CTest measures 92.16 seconds. These are complete scenario durations,
not inferred per-command latency.

The primary review inspected English saved-composition and Chinese final-save
PNG captures against their complete-source receipts. The former shows both
VFR inserted rows at `2.96..4.33` seconds and the cursor fragments; the latter
shows the continued fresh blank Note row at `0.98..2.35` seconds with clean
saved state. Capture metadata binds each to its owned process/window.

`build-gacui/artifacts/edit08-completion/video-acceptance.json` binds source,
key executable/PDB fingerprints, exact reports, screenshots and build/static
gates. Karaoke splitting and the final all-eight-route EDIT-08 composition
remain subsequent gates at this increment. Independent selection history is
not part of EDIT-08.

### Retained development failures and corrections

- Both document and editor test-first builds fail on their missing public
  APIs before implementation. Their patches and complete compiler logs are
  retained under `build-gacui/artifacts/edit08-completion/`; these establish
  ordering, not a passing behavioral result.
- The first focused batch exits 8: the new document test fails before any
  insertion because it assumes `ApplyVisualSelection` can leave an active row
  hidden. Existing `ApplySelection` calls `EnsureActiveVisible`, which reveals
  that row. This is a newly introduced test-setup assumption, not an insertion
  defect. The corrected test selects a hidden source while keeping its active
  nonmember after an earlier collapsed fold, explicitly checking distinct
  source/display indices. Exact insertion position, all original fields/IDs,
  folds, bookmarks and history remain asserted. The original failed native
  receipt and `video-focused-failure-classification.json` remain intact.
- Independent review identifies an uncommitted menu grouping error: XML
  interleaves ordinary/video insertion, and the fallback tries to locate
  ordinary standalone buttons in a menu that does not own them. The final XML
  groups ordinary Before/After then video Before/After, matching the reference.
  The fallback keeps its ordinary standalone controls and places the ordered
  video pair immediately before Duplicate. Strengthened real menu/control
  order assertions precede that correction; no tolerance or retry is added.
- The initial separate-database tidy run parses document/editor but rejects
  the layout TU because its generated XML header lacks the new controls. Only
  the existing workspace code-generation target is refreshed before the final
  affected checks. The original failed parse log is retained, not relabeled.

The runtime matrix is Windows x64 / RelWithDebInfo with deterministic Dummy
Video and explicit synthetic timecodes. Other platforms, DPI scales, real
decoders, OS IME and physical devices require separate coverage; successful
builds do not certify those runtime configurations.
