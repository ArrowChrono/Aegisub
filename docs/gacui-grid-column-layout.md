# Adaptive subtitle-grid columns

## Scope and behavior

The Gac grid uses its own font-aware layout rather than copying wx pixel widths.
The logical column order is **Line, Layer, Start, End, CPS, Style, Actor, Effect,
Left, Right, Vert, Text**, matching the shared grid preference positions. Missing
visibility entries default to visible; Text is always visible. The header menu
writes all twelve positions. Hidden columns are removed from the native header,
cell and splitter mapping, while the folding gutter follows the first visible
column. The stored list controls visibility. Manual width overrides live only
in the grid instance.

- Automatic columns retain their localized headers. Empty Actor and zero Layer
  do not hide columns or move their neighbors.
- Numeric columns reserve sufficient space for their value ranges, using the
  widest regular/bold digit and the required sign/separator widths. Start/End
  follow ASS, exact-time or frame display. CPS reserves its integer/decimal
  format independently of subtitle text.
- Style, Actor and Effect measure the distinct displayed values. Their content contribution
  is capped at 24 widest-digit widths, plus the cell's 16 logical-unit padding.
  Headers can require a larger minimum than this content cap.
- Automatic Text takes the remaining viewport, with a minimum of the header or
  12 widest digits plus cell padding. When space is short, only automatic
  Style/Actor shrink, proportionally to their available shrink capacity. If the
  minima still do not fit, horizontal overflow is intentional.
- A native splitter drag makes that column manual. Manual columns do not take
  part in automatic shrinking, and manual Text stops filling the remainder.
  Widths survive font, viewport, display-mode and document changes within the
  same grid instance. They are not saved across process restarts. There is no
  new reset-to-automatic action in this change. Deliberately narrow manual
  columns may clip their text.

All sizes are Gac logical units. The budget comes from the actual scroll
viewport, excluding the arranger's trailing splitter; it is not derived by
dividing rounded native-device dimensions by DPI.

## Measurement and ownership

`SubtitleGridMetrics` owns the narrow metadata index and measurement cache.
It does not retain borrowed dialogue pointers or subtitle body text. Stable
line IDs identify entries; Style, Actor and Effect values are bounded with the same
UTF-8-safe `SubtitleDocument::BoundGridField` rule as displayed rows.

Natural, unellipsized labels measure both regular and bold fonts using the
grid's actual render target. The temporary element owns its renderer and
detaches from the borrowed render target on destruction. Font/target changes
invalidate measurements; an in-place timecode update invalidates numeric
derivations without measuring names again.

Header text and header chrome have separate owners. The cache measures the
title; the grid reads the **inner control template's** cached minimum for its
padding and adornments. The outer header bounds are not intrinsic chrome:
`GuiBoundsComposition::Layout_CalculateMinSize` includes its requested bounds,
so treating that value as padding feeds the last allocation back into the next
one. Font-based recomputation runs after inherited child font propagation.

`AllocateSubtitleGridColumns` is a pure twelve-column calculation with wide
intermediate sums and zero allocation for hidden columns. Native column sizes
are published in a batch, with equality and reentrancy checks. Repeated layout
requests with the same inputs reuse the previous allocation. Native minimum-size feedback is not treated as a user
drag. The grid owns and disconnects its document commit subscription before
the native provider is destroyed; row-count notification precedes any layout
that can query new/deleted rows.

## Performance contract and tradeoffs

This contract concerns column sizing, not the entire editor or renderer.

| Event | Column-sizing work |
| --- | --- |
| First document, replacement, Undo/Redo, add/remove, unknown changed metadata/time rows | Scan narrow metadata and rebuild the index; measure distinct names, not repeated rows |
| Known metadata/time edit affecting K rows | Update those IDs and value counts; measure only new distinct names |
| Text-only edit, pure reorder, selection, scrolling, palette/frame highlight | No full metadata scan or new name measurement |
| Font/render-target change | Remeasure distinct names and bounded numeric/header samples, without rescanning document rows |
| Viewport resize | Fixed twelve-column allocation/comparison; refresh visible styles only if published widths change |
| Time format, CPS precision, same-object timecode reload | Derive widths from indexed extrema and cached numeric glyph widths |

The grid snapshot reports metadata rows scanned and updated, text measurements,
layout publications, layout attempts, allocations and row-style refreshes.
The G1 comparison uses the first four counters shared by both revisions.
An unchanged gutter width avoids a redundant row refresh and forced layout on
ordinary commits.

The ordered value/reference indexes make a full rebuild approximately
O(N log N), and a known K-row edit approximately O(K log N), excluding bounded
string costs and genuinely new glyph measurements. Scroll-time allocation is
O(1) relative to document length; publishing changed columns also has O(V)
visible-style work.

The index intentionally uses O(N + U) additional metadata memory, plus distinct
bounded string bytes and container overhead. N is the row count and U the
number of distinct Style, Actor and Effect values. Only the UI row cache is viewport-bounded;
the complete grid is not a constant-memory structure. Removed names are evicted
when their reference count reaches zero. Structural edits still rebuild the
index and are not claimed to be incremental.

## Current column and context acceptance

| Capability | Scoped evidence |
| --- | --- |
| Row context menu | The P8 real entry preserved a multi-selection when opening the menu over a different row. Duplicate created two new selected identities. Undo/Redo restored the complete event set and original identities. |
| Four added columns | P8 observed Effect, Left, Right and Vert in the twelve-column logical order on the same document. |
| Column visibility | P8 hid Effect using the live header and verified the twelve typed positions and eleven remaining native columns. P8 attempt 5 reopened the same file and profile, confirmed those twelve positions and eleven native columns, and passed the remaining restart checks. |

Both runs recorded 120 DPI. The source maps visibility by logical column
identity and keeps Text mandatory. [P8 integration acceptance](../artifacts/gacui-p8/acceptance.md) · [Visibility normalization](../src/grid_core/subtitle_grid_columns.cpp)

## Real-entry workflow acceptance

The earlier `-GridWorkflow` scene used one isolated `AegisubGac` profile,
one native main window and the same grid instance for editing and document
replacement. The companion folding scene exercised visibility across a
same-profile restart. The following results retain their original revision
and scope.

The trial-only workflow observer accepts an optional third token, `grid`, while
preserving the existing two-token request and document schema. It reads actual
header/splitter/realized-row geometry, native label text and independently
measured natural glyph widths, column ownership and sizing counters, editor
fields and selection anchor. It neither edits the document nor sets widths.
The input path still uses native Open, keyboard, mouse, Preferences and Save As
operations through the existing AutomationService infrastructure.

The generated 320-row ASS has Unicode/non-BMP bodies, three styles and a unique
longest Style/Actor plus maximum numeric values on initially offscreen row 319.
The scene checks complete live events/styles against an independent edit
oracle, not just the currently visible text. Consecutive actor/style changes
coalesce into one metadata history transaction under the existing editor
contract; text, grouped metadata and applied timing are three transactions.

| Requirement | Exact ordered case |
| --- | --- |
| Clean long document, bounded realization and offscreen metadata maxima | `EntryGridLongDocumentAndOffscreenMetadata` |
| Right-click outside a multi-selection, duplicate it, Undo/Redo and cancel a keyboard popup | `EntryGridContextSelectionDuplicateUndoRedoAndCancel` |
| Delete the unique maxima, render three-digit rows and Undo/Redo/Undo with restored widths and selection | `EntryGridLongestDeletionRestoresSelectionAndColumns` |
| Native navigation/wheel scrolling and Unicode/non-BMP typing, UTF-16 bookmark and no sizing scans/measurements | `EntryGridNavigationAndTextAvoidSizingWork` |
| Native range selection, actor Enter/style combo edits on exactly three rows, incremental counters and grouped Undo/Redo | `EntryGridMultirowMetadataCommitsAndUndoRedo` |
| Pending End-time draft plus native Style/Text splitter gestures and manual ownership | `EntryGridNativeManualSplittersPreserveOwnership` |
| Four bounded narrow/wide native resize steps, intentional overflow and exact width round trips without document/draft/history/bookmark/anchor changes | `EntryGridBoundedResizeRoundTripsPreserveDocument` |
| Native font Apply/Cancel and ASS/Exact/ASS changes retain manual widths and the pending timing draft | `EntryGridPreferencesFontAndTimeModePreserveManualWidths` |
| Apply retained timing, normal Save As, complete ASS and original-input preservation, traverse all three history transactions through the saved checkpoint without changing disk | `EntryGridSaveAsPreservesCompleteAssAndHistory` |
| Replace with a different document and return, recompute automatic columns, retain same-instance manual columns and start clean history | `EntryGridReplacementAndReturnRecomputeAutomaticColumns` |
| Reopened Unicode edit, Undo/Redo, ordinary Save, complete ASS and normal exit | `EntryGridReopenedUnicodeUndoRedoSaveAndNormalExit` |

### Reproduced numeric clipping and owning-layer correction

The read-only scene first reproduced a product defect before any product
change. Commit `3044645c3` introduced adaptive numeric widths based on 16 units
of total text padding. The inherited native detail-list first-column template
still reserved an unused icon slot and nested-table spacing, consuming 30 units.
A 48-unit Line column therefore gave its label only 18 units, while the actual
three-digit glyphs needed 25 regular or 29 bold units. The previous fixed
65-unit Line width had hidden this in the representative 320-row document.

The GacUI grid's own `Style::OnInitialize` now removes that unused horizontal
icon allocation and nested cell spacing, and gives the first text label the
same 8+8 horizontal padding as the other cells. It retains the icon cell's
existing vertical minimum: removing that as well changed row-height behavior
and was rejected by the native virtualization regression. This correction
belongs to the GacUI template adapter, not the shared editor or `vendor/gacui`.
Unexpected template structure remains an explicit invariant failure.

### Earlier results and raw evidence

Validation used Windows x64 `RelWithDebInfo`, the existing validation build and
an observed 120 DPI (125%). The frozen final runtime is
`build-gacui/entry-grid-evidence/runtime-final/`. The evidence index
`build-gacui/entry-grid-evidence/acceptance.json` binds the parent revision,
owned source changes and a small set of executable fingerprints to reports;
`run-index.json` inventories intermediate failures as well as final passes.

- The exact ten-case entry scene passed in **37.409 seconds**, with one normal
  exit, an explicitly empty failure array and supervisor exit 0 without timeout.
  Its raw directory is
  `build-gacui/artifacts/entry-grid-workflow-final/gacui-entry-persistence-3322d7dd6cda42df90ad70b14a7bb31f-profile Ω space/`.
  It retains sequenced `grid-*.json`, native Controls/input logs, complete ASS
  snapshots, final-composition BMP/PNG images and native capture identity/DPI.
- The native grid regression passed all **24** cases, including all four
  `AdaptiveColumns*` cases, in
  `build-gacui/artifacts/entry-grid-native-final/gacui-grid-d51a07f66cee4412a0c51b73552622e7/`.
- Related final-runtime regressions are recorded in the evidence index:
  `GridFont`, `GridDisplay`, `GridFocus`, the 24-case `CharacterCounter`, the
  unchanged 24-case `VisualWorkflow` and 12-case `SubtitleProviderWorkflow`.
  Their independent profiles do not substitute for the combined grid scene.
- The final full C++ gate reports **2,899 tests, 2,877 passed, 22 skipped,
  zero failures/errors**, with XML in
  `build-dir/artifacts/entry-grid-cpp-final-fixed/gtest.xml`.
  Changed C++ and the included observer were checked with the separate
  `build-tidy` database; no owned new modernize/performance diagnostic was found.

The counters establish which work was performed, not end-to-end latency or a
performance benchmark. Reopening a document normally selects row zero and
clears history/bookmarks; it does not restore the saved active row as a new
column-layout feature. No column width is written to the profile.

### Retained failures and unverified configurations

The later Preferences regression exposed an additional saved-return readiness
gap in this scene. Path, row count and loader completion could already match
while the native editor still showed the preceding document's text and was
disabled. A bounded same-process diagnostic observed the same document revision
subsequently become correctly bound without input. The
[document-binding follow-up](gacui-entry-persistence.md#document-replacement-and-editor-binding-readiness)
records the source ordering, introducing test commit `11e82ac281`, retained
failure, diagnostic limits, final ready predicate and acceptance. The fix is
confined to the scene's initial/replacement/return waits; it does not change
column layout, document loading, history, save behavior or product code.

All exploratory results remain under
`build-gacui/artifacts/entry-grid-workflow/` and are indexed individually:

- `4b294fac...`: the genuine pre-fix Line-label clipping failure.
- `459a5641...`: the initial oracle incorrectly treated consecutive actor/style
  edits as separate history transactions; it was corrected to the source
  contract, not by weakening complete-ASS or checkpoint comparisons.
- `ca600b85...`: a PowerShell array-expression precedence error in the splitter
  driver; the coordinate addition was parenthesized.
- `91810c83...`: the initial reopen oracle incorrectly expected saved row two
  instead of the normal row-zero clean editor state.
- `d660ff7d...`: after a font Apply/Cancel sequence, a Controls request exceeded
  its original three-second deadline. Native failure inventory showed an owned
  visible **Unsaved subtitle changes** dialog and a disabled main window, but
  the requested input log contained no main-window close. The process was alive
  and font 15 had persisted. At the end of the initial grid batch its root cause
  was unknown; a later passing scene did not establish a fix. The subsequent
  [observation-mailbox investigation](gacui-entry-persistence.md#observation-mailbox-ownership-after-font-applycancel)
  reproduced the publication/read overlap, captured the actual main-close
  confirmation in CDB and corrected the client handoff introduced in
  `2471fe711`, without changing the font product code. Optional failure-only
  noninvasive stack collection uses `AEGISUB_GRID_FAILURE_CDB`, remains bounded
  and cannot convert a failed scene to a pass. No stack was captured for this
  earlier failure.
- `3aa1937a...`: an intermediate ten-case pass is not the final acceptance
  result, because the native grid regression subsequently rejected its removed
  vertical row floor. The failed native result also remains under
  `build-gacui/artifacts/entry-grid-native-regression/`.

The independent `File.Replace` Win32 1175 observation remains reproduced with
unknown root cause, not repaired or bypassed here. There were no unbounded
retries, increased acceptance deadlines or excluded failure branches. Other
DPI/platform/GPU configurations and cross-process manual-width restoration
were not validated; the last is explicitly outside scope.

Reproduction from the repository root, after building the trial-enabled entry:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/AegisubGac.exe `
  -ArtifactsRoot build-gacui/artifacts/entry-grid-workflow -Port 9001 -GridWorkflow
# Or use the registered serial test in a configured trial build:
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo `
  -R '^gacui_entry_grid_workflow_http_smoke$' --output-on-failure
```

The worker has an unchanged 300-second total deadline, a 310-second supervisor
limit and a three-second HTTP request timeout. The registered CTest limit is
325 seconds. A scene or HTTP timeout is a failure, not a request to retry input.

## Initial column-layout verification

Windows RelWithDebInfo was built for `AegisubGac`, `gacui-grid-smoke` and
`gacui-preferences-http-smoke` using the existing validation build configuration.
The full C++ test target reported **2,877 passed, 22 skipped, zero failures**;
the ten test-first `subtitle_grid_columns` cases all passed. Machine-readable
results are in `build-dir/grid-columns-cpp-results.xml`.

| Requirement | Evidence |
| --- | --- |
| Fit, overflow, flex shrinking, manual precedence, large intermediate sums and resize round trips | Ten `subtitle_grid_columns.*` GoogleTest cases |
| Actual header/numeric glyphs, Unicode metadata, offscreen maxima and viewport geometry | `AdaptiveColumnsMeasureAndResizeNativeGeometry` |
| No sizing scans/measurements during navigation, text, reorder, palette and frame work | `AdaptiveColumnsCacheIgnoresNavigationAndText` |
| Exact-row update, longest-value deletion and history round trips | `AdaptiveColumnsTrackIncrementalMetadataAndHistory` |
| Font, ASS/exact/frame formats, CPS decimals, in-place FPS reload and manual-column ownership | `AdaptiveColumnsPreserveManualWidthsAndFormatChanges` |

The native suite passed all 24 checks at an observed **120 DPI (125%)**. Its
10,000-row fixture uses repeated Unicode metadata and a longest/max-numeric
row outside the initial viewport. It renders that row for a real glyph check,
exercises bounded native resize cycles, and uses actual splitter mouse events.
Geometry and images are retained under
`build-gacui-preferences-validation/grid-columns-template-green/` as
`column-geometry.tsv`, `columns-wide.bmp` and `columns-manual.bmp`.

In that run, the resize/navigation phases added no metadata visits or text
measurements. Replacing the unique longest metadata with already-cached names
added exactly one updated row and zero measurements. A font change added 52
regular/bold measurement reads, not 10,000 per-row measurements. Reloading the
same FPS object from 25 to 1000 and back changed the time widths with no metadata
scan or new text measurement. These counters are work evidence, not latency or
throughput benchmarks.

The final AutomationService runs also passed `preferences-grid-font`,
`preferences-grid-display` and `preferences-grid-focus`, with normal exits.
`preferences-character-counter` passed all 24 named cases, including native
CPS text/color checks, option persistence, complete ASS preservation and two
normal exits. The counter scenario's owner snapshot now allows only automatic
CPS/Text to reflow when decimal formatting changes; other widths, manual
ownership and all document/draft/selection comparisons remain checked.

Clang-tidy was run on the changed C++ translation units using the separate
`build-tidy` compilation database. New modernization/performance diagnostics
were addressed; existing unrelated diagnostics were not mass-reformatted or
suppressed.

### Retained failures and limits

- An initial native run passed its older assertions but its screenshot showed a
  clipped CPS header. A stronger actual-header glyph oracle failed at allocated
  width 15 versus required width 19. The red artifacts remain under
  `grid-columns-header-red/`; the corrected native run and screenshot are green.
- An intermediate attempt used the outer header allocation as chrome and failed
  the bounded process deadline before the first grid frame. CDB observed the
  UI thread in `CalculateView -> UpdateView -> UpdateColumns -> PublishColumns
  -> RefreshColumns`. Reading the inner template minimum removed that feedback
  loop. The deadline failures and CDB log remain under the validation build
  directory; they were not retried into a success count or hidden by a larger
  acceptance timeout.
- Only the available native 125% DPI environment was exercised. Other DPI
  settings, monitor-to-monitor DPI transitions, other operating systems and
  arbitrary third-party header templates were not validated.
- Existing preference Restore/editor-height and intermittent HTTP failures
  documented in `gacui-grid-color-preferences.md` are not fixed by column sizing.
  Their assertions remain intact.

Reproduction from the repository root, using the configured CMake executable:

```powershell
cmake --build build-dir --config RelWithDebInfo --target test-aegisub --parallel 6
cmake --build build-gacui-preferences-validation --config RelWithDebInfo `
  --target AegisubGac gacui-grid-smoke gacui-preferences-http-smoke --parallel 6
& tests/smoke/run-gacui-runtime-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-grid-smoke.exe `
  -ArtifactsRoot build-gacui-preferences-validation/grid-columns-native `
  -Suite grid -FixtureDirectory tests/smoke/fixtures/gacui
```
