# Adaptive subtitle-grid columns

## Scope and behavior

The Gac grid uses its own font-aware layout rather than copying wx pixel widths.
The stable column order is **Line, Layer, Start, End, CPS, Style, Actor, Text**.
Effect/margin columns, column visibility preferences, theme switching and
persistent column-width preferences are outside this change.

- Automatic columns retain their localized headers. Empty Actor and zero Layer
  do not hide columns or move their neighbors.
- Numeric columns reserve sufficient space for their value ranges, using the
  widest regular/bold digit and the required sign/separator widths. Start/End
  follow ASS, exact-time or frame display. CPS reserves its integer/decimal
  format independently of subtitle text.
- Style/Actor measure the distinct displayed values. Their content contribution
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
line IDs identify entries; Style/Actor values are bounded with the same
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

`AllocateSubtitleGridColumns` is a pure eight-column calculation with wide
intermediate sums. Native column sizes are published in a batch, with equality
and reentrancy checks. Native minimum-size feedback is not treated as a user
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
| Viewport resize | Fixed eight-column allocation/comparison; refresh visible styles only if published widths change |
| Time format, CPS precision, same-object timecode reload | Derive widths from indexed extrema and cached numeric glyph widths |

The ordered value/reference indexes make a full rebuild approximately
O(N log N), and a known K-row edit approximately O(K log N), excluding bounded
string costs and genuinely new glyph measurements. Scroll-time allocation is
O(1) relative to document length; publishing changed columns also has O(V)
visible-style work.

The index intentionally uses O(N + U) additional metadata memory, plus distinct
bounded string bytes and container overhead. N is the row count and U the
number of distinct Style/Actor values. Only the UI row cache is viewport-bounded;
the complete grid is not a constant-memory structure. Removed names are evicted
when their reference count reaches zero. Structural edits still rebuild the
index and are not claimed to be incremental.

## Verification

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
