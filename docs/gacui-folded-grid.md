# Folded subtitle-grid projection and commands

## Status and scope (2026-10-20)

The folded-grid migration on Gac parent `3201b784d` is **implemented and accepted
for the bounded Windows RelWithDebInfo workflow at 125% scaling**. The actual
14-case/two-process native run, selected 12-test regression aggregate, complete
C++ suite and changed-source static-analysis records are distinguished in the
evidence ledger below. This is not full wx/Gac or all-platform acceptance. The earlier
[roadmap proposal](gacui-probe-progress.md#next-folded-grid-batch) remains a
historical description of the gap, not the current implementation status.

This migration connects the existing shared `AssFile::Folding`,
`SubtitleGridFolding` and `presentation::BuildFoldedSubtitleGridWindow` to the
Gac document, native provider and editor command owner. It does not add a second
fold codec, change the shared folding algorithm or modify vendored GacUI.
The [adaptive column contract](gacui-grid-column-layout.md) continues to own the
eight content columns.

The later [core structural-editing batch](gacui-structural-editing.md) adds
Join, Swap, whole-document source selection and Unicode split consumers of
this same projection and history. It records its own combined workflow;
the original 14-case evidence below is not reused as proof of those commands.

## Source and display identity

The document remains the authority for source rows and stable dialogue IDs.
Folding is a view of those rows, not a replacement document or a selection
filter.

| Boundary | Index space and owner |
| --- | --- |
| Document rows, active row, selected rows and Shift anchor | Source rows; `SubtitleDocument::RowCount` still counts every event. |
| History bookmarks and saved grid scroll position | Source identity/rows; history keeps stable dialogue IDs, and saved scroll is not a native display offset. |
| Native provider count, row cache window, page extent and navigation target | Display rows from the shared folding projection. |
| `QueryRows(first_row, row_count)` request and returned window `first_row`/`total_rows` | Display-row space. |
| Each projected row's `row_index`, displayed line number and `line_id` | Original source row and dialogue identity, even after earlier rows are hidden. |
| Native click/keyboard target entering the shared selection policy | Converted from display to source before selection planning; active/selected styling converts back through the same map. |

Up/Down, Home/End and PageUp/PageDown operate on native display items. Shift
selection still spans the real source range between its source endpoints, so it
can include hidden interior rows. Hiding the folding gutter does not expand the
groups or change navigation semantics. The viewport owner retains its top
dialogue ID across projection changes and maps a now-hidden source anchor to
the containing fold header; saved scroll restoration performs the same
source-to-display conversion.

`QueryRows` retains the existing bounded-window and UTF-8-safe field limits.
The shared projection can transiently copy a requested row's full strings
before bounding them; this is not a constant-memory or whole-process memory
claim.

## Commands, history and editor drafts

The editor's existing guarded dispatcher registers the eight wx command names;
the XML Subtitle menu exposes them under **Fold Groups**. The native gutter
toggle returns through that editor owner rather than bypassing its guards.
Existing loading, modal/activation and uncommittable-input restrictions apply.

| Command | Existing shared/wx scope retained by Gac |
| --- | --- |
| `grid/fold/create` | At least two selected source rows; group the entire range between the first and last selected rows, if it does not overlap an existing group, and initially collapse it. |
| `grid/fold/toggle` | Toggle the active source row's group, or the validated group whose native header was clicked. |
| `grid/fold/expand` | Expand the active source row's group. |
| `grid/fold/collapse` | Collapse the active source row's group. |
| `grid/fold/clear` | Remove the active row's group, or clear invalid fold markers attached to that row, without deleting events. |
| `grid/fold/expand/all` | Expand all valid groups. |
| `grid/fold/collapse/all` | Collapse all valid groups. |
| `grid/fold/clear/all` | Remove all group markers, including invalid markers, without deleting events. |

A changed fold operation records one shared `COMMIT_FOLD` history transaction.
An unavailable operation or a request for an already-effective state is a true
content/history/revision/dirty no-op; it must not discard a Redo branch. Fold
metadata changes do not rewrite ordinary event fields, styles, Script Info,
attachment payloads or unrelated per-line extradata.

When a collapse would hide the active interior source row, the active row and
Shift anchor move to the group header, while the selected source-row set is
retained. The normal active-line transition resets the editor state according
to its existing policy. In contrast, a metadata-only fold whose active dialogue
ID stays unchanged preserves a valid pending timing draft through
`EditorWindow::ApplyFold`; it must not reload the editor merely because the
projection changed. Invalid/uncommittable input continues to block commands.

An externally selected or restored active row inside a persisted collapsed
group uses the shared `EnsureVisible` temporary reveal. That reveal does not
rewrite persisted collapsed metadata or create a document edit/Undo step.
Load/adoption, history restoration, automation selection and structural/order
changes use this boundary where needed. Explicit fold commands still own
persisted state changes.

## Gutter visibility and geometry

Right-clicking a native grid header opens the existing localized **Folding
column** option, backed by `Subtitle/Grid/Show Folding Column`. This is not a
new Preferences field. The shared option defaults to true, but the effective
gutter width is zero when the option is false **or** the document has no valid
groups. Visibility is profile state, separate from ASS fold metadata.

The XML row template supplies the fold-start marker and fold-end line; C++ keeps
the provider, native events and projection owners. The compact marker slot is
20 logical units within the existing Line column, not a ninth content column.
The ordered content columns remain Line, Layer, Start, End, CPS, Style, Actor
and Text.

For a manually dragged first column, the minimum is 32 logical units of
content **plus** the effective gutter. Changing gutter visibility adjusts that
manual width by only the gutter delta. Repeated hide/show must not accumulate
minimum or width drift. A gutter-width change invalidates the corresponding
native minimum/layout feedback; an unchanged effective width does not require
new metadata/name measurement. Visibility alone must preserve active row,
selection, draft, history, dirty state and persisted folding. Widths retain
their existing same-grid-instance lifetime; no column-width persistence is
added.

## Bounded real-entry workflow

`gacui_entry_folding_workflow_http_smoke` is registered as a serial Windows
CTest. Its `-FoldingWorkflow` launcher uses the actual `AegisubGac` entry, not a
standalone grid fixture. The scenario creates a multilingual 64-source-row ASS
with one collapsed and one expanded group, a Comment event, complete ordinary
event fields, styles, Script Info, a graphics attachment and unrelated
extradata. A separate three-row no-group ASS exercises same-process document
replacement. One isolated profile spans two distinct real-entry processes,
`folding-first` and `folding-second`.

The exact ordered case IDs are part of the report contract, not a substitute
for their behavioral oracles:

| Case ID | Asserted boundary |
| --- | --- |
| `EntryFoldingPersistedSourceDisplayIdentityAndCompleteAss` | Clean initial load, bounded realized viewport and complete source/display/content identity. |
| `EntryFoldingNativeNavigationAndHiddenSourceRangeSelection` | Native scrolling/page/home/end and hidden-row skipping, with source-range Shift selection. |
| `EntryFoldingCreateToggleExpandCollapseAndHistory` | Create/current-group command transitions, fresh group identity, no-op and history. |
| `EntryFoldingAllCommandsPreserveCompleteSourceContent` | All eight routed commands and independent complete ASS preservation. |
| `EntryFoldingNativeGutterClickAndUndoRedo` | Actual gutter input and history traversal. |
| `EntryFoldingWholeGroupDuplicatePreservesIndependentMetadata` | Whole-group duplicate with fresh independent group/dialogue identities. |
| `EntryFoldingWholeGroupMoveAndBoundaryDeleteUndoRedo` | Whole-group movement, boundary deletion/repair and Undo/Redo. |
| `EntryFoldingHeaderVisibilityPreservesDraftSelectionAndHistory` | Same-active fold with valid pending timing, native header option and bounded repeated manual-width hide/show. |
| `EntryFoldingNormalSavePreservesCompleteAssAndCheckpoint` | Ordinary Save, complete on-disk ASS and saved-history checkpoint. |
| `EntryFoldingSameProcessReplacementAndReturnRebindCleanly` | Same native grid/window replacement and return without stale projection/history. |
| `EntryFoldingFirstProcessNormalExitPersistsVisibility` | First owned process exits normally and persists the independent visibility preference. |
| `EntryFoldingFreshProcessLoadsHiddenGutterAndPersistedGroups` | A distinct process consumes hidden-gutter profile state and persisted ASS groups. |
| `EntryFoldingZeroGroupsRetainEightColumnsAndNativeInput` | Clear-last-group/no-group geometry and native input, followed by history restoration. |
| `EntryFoldingRestartUnicodeUndoRedoSaveAndBothNormalExits` | Restarted Unicode edit/caret/history/Save and both normal exits. |

The observer reports native realized-row/header bounds, display and source
indexes, selected styling, fold marker geometry, editor fields and complete ASS
sections. The independent oracle compares all source events, group boundaries,
collapse state and unrelated extradata, not only group/display counts. Saved
file checks parse complete ASS sections; fingerprints are limited to the few
input/output files used to establish unsaved/save/exit boundaries.

State polling has a 20-second bound, within the non-resettable scenario budget:
300 seconds for the worker, 310 seconds for the supervisor and 325 seconds for
CTest. The launcher requires the exact 14 ordered case IDs, all eight command
routes, an explicit empty failure array, two distinct typed process IDs and two
explicit zero exit codes with normal exit. A timeout is a failure, not another
attempt. The default CTest output root is
`build-gacui/artifacts/entry-folding-workflow`; this migration's retained raw
validation root is `build-gacui/artifacts/folded-grid-20261020`.

For an already-built RelWithDebInfo host, run from the repository root:

```powershell
pwsh -NoLogo -NoProfile -ExecutionPolicy Bypass `
  -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-gacui/RelWithDebInfo/AegisubGac.exe `
  -ArtifactsRoot build-gacui/artifacts/folded-grid-20261020/native `
  -Port 9011 -FoldingWorkflow
```

## Evidence ledger and scoped acceptance

The new native document projection assertion was written before the product
change. The retained red baseline's native result reports **"Folded QueryRows
did not report the display-row extent"**. `document-red-ctest.xml`,
`document-red-ctest.log` and `document-red-console.log` index that failed run
and its raw artifact directory; `document-red-test.patch` preserves the
test-first change. This is an observed failure baseline, not a final green
result. Report filenames in this ledger are relative to the migration's raw
validation root above.

Initial resource generation rejected the new gutter/menu roots as unsupported
aggregatable base types. The correction stays in Gac XML (`ControlTemplate`
and `CustomControl` owners), not vendor code. The original
`build-tidy-codegen-devshell.log` failure and
`build-tidy-codegen-corrected.log` remain retained. An earlier
`build-tidy-codegen.log` also records a missing standard-header toolchain
environment; neither failure is erased by a later build. These records do not
establish runtime acceptance.

The following interim attempts remain part of the evidence. Their individual
failures are not retroactively converted to passes by the later accepted
reports. Corrections listed here describe their ownership and failure chain;
the accepted results are recorded separately below.

| Retained attempt | Observed outcome and correction boundary |
| --- | --- |
| `entry-first-ctest.xml` / `entry-first-ctest.log`, with raw artifacts indexed by `entry-first-directory.txt` | The first real-entry case, `EntryFoldingPersistedSourceDisplayIdentityAndCompleteAss`, passed before PowerShell rejected an assignment to its reserved read-only `$HOME` variable. CTest failed after **6.25 seconds**. The report has one assertion, an explicit empty `failures` array, a nonempty `error` and `normal_exit: false`; the empty array does not make it a pass. The scenario-local variable is renamed; no 14-case or normal-exit acceptance is inferred. |
| `entry-second-ctest.xml` / `entry-second-ctest.log`, with raw artifacts indexed by `entry-second-directory.txt` | The second attempt passed the first **7 of 14** ordered cases, then failed after **35.55 seconds** while capturing the folding-column popup. Controls request 253 described a stale **136 × 37** logical allocation; requests 254/255 showed **192 × 35**, matching the **240 × 44** device capture at **125%** scaling. The capture guard correctly rejected the old geometry. Read-only `menu_native` observation now binds the current Controls tree, same native window identity and actual native client before capture; no coordinate tolerance or capture-dimension exception is added. This partial run is not workflow acceptance. |
| `entry-third-ctest.xml` / `entry-third-ctest.log`, with raw artifacts indexed by `entry-third-directory.txt` | The third attempt passed **8 of 14** ordered cases and failed after **42.47 seconds** at the independent ordinary-Save disk oracle. Native **52/32** first-column widths, the popup and two hide/show width cycles had completed successfully. The saved live document was clean and retained all 64 events and unrelated extradata; the disk parser had not decoded canonical ASS inline `#HH` UTF-8 byte escapes, misreading the correct saved `Ω` encoding `#CE#A9`. The parser now decodes keys and `e`-encoded values as strict UTF-8 bytes. An offline full-content comparison passed for the unchanged saved ASS's **64 events / 2 groups**; **14 helper checks** exercise decoding, not native E2E. No complete-workflow pass is inferred. |
| `document-product-first-ctest.xml` / `document-product-first-ctest.log`, with raw artifacts indexed by `document-product-first-directory.txt` | Three existing document cases passed, then the native collector reported that a structural row did not expose exactly eight cells. Its traversal counted a ninth decorative/invisible gutter label as a content cell. The shared content-composition predicate now excludes invisible compositions and the exact generated `SubtitleGridFoldGutter` subtree. All exact-eight content assertions are retained; this is an observation-boundary correction, not a relaxed column contract or an accepted rerun. |
| `regression-final-ctest.xml` / `regression-final-ctest.log` | Despite the filename, this is an incomplete first regression selection: media workflow, hotkeys and font picker passed, then Paste Over failed a stale native-column-index oracle. Execution stopped after **4 of 12** selected CTests: **3 passed, 1 failed and 8 were unrun**, not 11 passes or a completed 12-test gate. The CPS reorder in `3044645c3` omitted the clipboard/Paste Over oracles; semantic merge `a953b8c9` corrected the document oracle only. Current clipboard/Paste Over checks keep exact-eight assertions and use zero-based **CPS 4, Style 5 and Actor 6**. The later accepted aggregate, not this failed report, records the completed selection. |
| `regression-corrected-ctest.xml` / `regression-corrected-ctest.log` | The next selection passed **8 CTests**, then failed `gacui_grid_smoke` at the unchanged exact first-source-row-9000 assertion. Only **9 of 12** selected tests ran; the remaining **3 were unrun**. Those eight passes preceded the row-floor product correction below and are retained, not reused as final unchanged-binary acceptance. |
| `grid-diagnostic-ctest.xml` / `grid-diagnostic-ctest.log` and `native-row-floor-investigation.json` | One explicitly bounded diagnostic run failed after **3.71 seconds**, confirming the changing native row pitch: initially **14**, then **15** after fallback glyph realization; actual scroll **126000** exposed source row **8400**, not requested row **9000**. The exact row assertion was retained. This was the sole diagnostic run authorized by `grid-diagnostic-plan.json`. |
| `grid-row-floor-ctest.xml` / `grid-row-floor-ctest.log`, with raw artifacts indexed by `grid-row-floor-directory.txt` | After restoring the inherited icon-cell vertical minimum, the grid CTest passed in **5.03 seconds**, with **24 exact named cases**. Raw scroll identity records pitch **16**, scroll **144000** and first visible source row **9000**. This is one grid result, combined with the later reports below; it is not a single completed 12-test run. |
| `regression-row-floor-remainder-ctest.xml` / `editor-input-investigation.json` | Eight product-regression CTests passed, but the old editor smoke failed after **24 named passes** because it reused synthetic mouse-event objects after their first dispatch had marked them handled. The existing gutter-bubbling guard correctly rejected those later reused events. Both reuse sites now allocate fresh events for distinct intended clicks. This is a test-only correction; the product guard and exact assertions are unchanged. The later editor pass is recorded separately, without erasing this failure. |
| `tidy-initial-classified-report.json` and its full per-source logs | Of **10 compilation contexts**, **6 exited zero** and **4 failed** because the shared observer's generated `AegisubSubtitleGridRow.h` was absent from those collectors' owning target dependencies; there were no context timeouts. CMake now explicitly links the grid-row layout target `PRIVATE` to all four collector targets. The same report retained **8 new `modernize-use-designated-initializers` warnings** in the fold command specifications; the specifications now use designated initializers. The original editor context exited zero in **121.813 seconds**, but those eight warnings make that pre-correction result unsuitable as final-source acceptance. |
| `tidy-corrected-plan.json` / `tidy-corrected-report.json` and corrected per-source logs | The original phase's absolute **700-second** window had expired before the supplement; it was not silently restarted. A separately recorded corrected phase had a **300-second** total limit and took **138.312 seconds**. Across that explicit context inventory, **9 contexts completed**, but the corrected editor context timed out at its **120-second** per-translation-unit limit. Its exit is null, not zero; `all_affected_contexts_exit_zero` is false. This was not full-green analysis. The later final-source results below are separate records. |
| `build-final-observation.log` / `build-sandbox-process-tree.json` | The sandbox MSBuild attempt printed its startup banner but made no observed build progress. Its owned process tree was recorded and stopped. This is a stopped build attempt, not an application defect, completed build or runtime result. |
| `build-grid-dependency-parse-error.log` / `build-grid-dependency-parse-error.json` | The subsequent dependency edit initially produced a malformed CMake block and failed regeneration. The block is corrected in source; the original parse-error record remains retained. It is not counted as a completed build. |

The second entry attempt also exposed a **product native-minimum coercion
defect**, separate from its terminal popup-observation failure.
`native-clamp-investigation.json` retains source observations 66 and 67: the
first-column model width was **52**, manual ownership was true and the gutter
was **20**, but the actual native header was only **16** logical units wide.
The introducing commit is
`3044645c3af137c04ee1667288408c6d72c7825f` (`gacui: Adapt subtitle grid
columns to content and viewport`). Its equality return in
`SubtitleGrid::Provider::SetColumnSize` compared only the cached width with the
clamped accepted width. When native input proposed a value below the minimum
and the cache already held that minimum, the return suppressed the native
callback acknowledgement; later adaptive layout also saw equal cached widths
and could not reconcile the actual header.

The current fix returns early only when **both** the stored width and raw
native proposal already equal the accepted width. Otherwise it republishes
native column callbacks even when the accepted cached value is unchanged.
This repair is in the Gac provider owner, with no vendor or shared-exp
algorithm change. A strict actual-header gate and the offline rejection of
retained observations 66/67 were prepared before the fix; the pre-fix scenario
is retained as `entry-test-before-native-clamp-fix.ps1`, without an additional
native launch. The exact repeated input-event route that produced those native
proposals remains **unproven**. The observed invariant violation and its
suppressed acknowledgement are established. The third native attempt observed
the corrected 52/32 widths and repeated visibility cycles, but ended at a
separate disk-oracle defect; this bounded width observation is not complete
workflow acceptance.

The row-pitch regression was introduced by this migration's **fold-gutter
integration**, not by an exp/shared change. Reusing the native icon
cell had removed its inherited vertical minimum, deliberately preserved by
`11e82ac281452e087b3b3c6a106a881a5169982f`. Without that floor, realizing
offscreen fallback glyphs changed the virtual row pitch after scrolling.
`native-row-floor-investigation.json` binds the failure to the no-group,
zero-gutter scene, so collapsed groups or gutter visibility do not explain it.
The correction restores the existing cell's inherited Y minimum rather than
hard-coding a new row height, while retaining the full-row gutter span. The
5.03-second grid pass above verifies the unchanged row-9000 contract on that
rebuilt version. The accepted aggregate below binds the other 11 selected
regressions to those product binaries, with the editor smoke's later test-only
fresh-event correction identified separately.

`acceptance-plan.json` records an explicit human authorization after the third
retained entry failure for **at most two additional complete attempts**. The
total maximum is now **5**, with **3 used at authorization**; the original
three failures remain counted and retained. This is a bounded authorization,
not a reset success counter or an automatic retry policy. The fourth complete
attempt passed. **4 of the maximum 5 attempts were used**; no fifth unchanged
rerun was made to inflate the result.

The complete C++ unit suite has an actual report: `unit-results.xml` records
**2,926 tests, zero failures, zero errors and 22 skipped cases**. Skips are not
passes. `unit.process.json` records `status: "passed"`, exit code **0**, an
explicit null `error` and **34.248 seconds** elapsed under its 180-second
process bound. This complete unit-suite report is a separate gate from native
workflow acceptance, not a rerun of every historical GUI scenario.

### Accepted native and regression records

`entry-fourth-ctest.xml` / `entry-fourth-ctest.log` record the complete new
workflow **PASS in 65.47 seconds**. `entry-fourth-directory.txt` locates its raw
artifacts. Its `result.json` contains the exact 14 ordered cases above, all
eight routed fold commands, an explicit empty failure array and
`normal_exit: true`. The two owned processes are **86868** (`folding-first`)
and **63188** (`folding-second`), both with explicit exit code **0**. The
scenario reports **63.793 seconds** elapsed. Its `supervisor.json` separately
reports passed, worker exit **0**, `timed_out: false` and **64.984 seconds**
elapsed. These are different observation boundaries, not interchangeable
timings or a whole-application latency benchmark.

The run retains **19 captures** and native geometry at **120 DPI / 125%
scaling only**. Initial, hidden-gutter pending-timing and final-saved originals
were visually reviewed; the fresh-process hidden-gutter view was also
screened. The images retain all eight ordered headers, visible `>`/`v` fold
markers and source-number gaps such as **3 to 7** for hidden members. The
hidden gutter preserves those gaps. At the deliberately dragged 32-unit manual
content minimum the Line caption can be `L...`; this is expected manual
clipping under the existing column contract, not automatic-column clipping or
a missing content column. The final saved UTF-8 content retains the
`Ж😀` / `Ω😀` edits, without losing the fold/source gaps.

`regression-accepted-summary.json` records the exact **12 selected CTests** as
passed in RelWithDebInfo. It is an aggregate, **not one 12/12 execution**:

| Report | Accepted contribution |
| --- | --- |
| `grid-row-floor-ctest.xml` | One grid pass on the restored-floor binaries, 5.03 seconds / 24 named cases. |
| `regression-row-floor-remainder-ctest.xml` | Eight unaffected-product passes: runtime, hotkey, document operations, clipboard, media workflow, visual-edit document, font picker and Paste Over. Its separate editor failure remains retained. |
| `regression-last-three-ctest.xml` | Corrected editor smoke **4.60 seconds**; Preferences HTTP **91.03 seconds**; previous real-entry grid workflow **42.09 seconds / 10 exact named cases**. Only the synthetic-input test target changed after the eight product passes; product binaries were unchanged. |

The successful `build-row-floor.json` / `build-row-floor.log` record
RelWithDebInfo App and related regression target builds with exit **0**.
`build-editor-fresh-events.log` records the subsequent successful editor-test
rebuild. This evidence belongs to the validated change against parent
`3201b784d`, not to binaries or images from an earlier worktree.

### Accepted changed-source static-analysis record

`tidy-combined-ledger.json` exactly reconciles the actual parent diff's **11
changed C++ files** with **11 selected final exit-zero contexts**. It reports
zero new modified-line modernize/performance findings, zero compile errors
and no source/shared-header drift. Inherited diagnostics, original warnings,
missing-header failures, the expired 700-second window and the later
120-second timeout remain retained; this is not a warning-free/all-platform
claim.

`tidy-final-four-revision-report.json` records four latest grid/oracle contexts
with exit zero and no new modernize/performance or compile-error findings.
The final editor supplement, `tidy-editor-final-report.json`, took **221.375
seconds** within a separately authorized fixed **240-second** total budget.
The original **180-second** per-translation-unit limit was restored because
the measured initial editor baseline, 121.813 seconds, already exceeded the
later 120-second cap. Final `editor_window.cpp` analysis exited zero in
**160.281 seconds**, and the revised editor smoke exited zero in **58.641
seconds**. This explicit static-analysis budget correction did not alter GUI
timeouts, suppress checks or reset the retained failed phases.

The native entry observer is compiled by the real App's
`AEGISUB_GACUI_ENTRY_AUTOMATION` build. The existing non-instrumented tidy main
context is **not claimed** as static coverage of that conditional observer;
neither compilation nor static analysis replaces its actual native workflow.

These are scoped accepted results. Every earlier failed attempt remains a
failure record; repaired root causes, bounded passes, unproven routes and
untested configurations remain distinct.

## Remaining boundaries

This topic does not sign off full wx/Gac editing or visual parity, measured wx
performance parity, other DPI/platforms, real IME, physical A/V, packaging,
accessibility or wx retirement. Remaining structural commands, including the
separate whitespace-split and ASS-line-break-join candidates, are not authorized
by this migration. It adds no automatic highlighting, new visual tools or
column-width persistence.

The 14-case native scene does not separately exercise every external
hidden-active adapter route or exhaust the loading/modal/invalid-input command
guard matrix. Their source/adapter contracts above are not upgraded to full
native acceptance by this pass. Other DPI values/transitions and non-Windows
platforms were not exercised by this workflow.

The retained Save As HTTP timeout and independent managed `File.Replace`
Win32 1175 retain unknown root causes; neither is rerun or repaired by this
scope. Ordinary successful Save/reopen assertions here cannot close those
separate [persistence failures](gacui-entry-persistence.md).
