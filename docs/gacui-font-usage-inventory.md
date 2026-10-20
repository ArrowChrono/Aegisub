# Gac Font Usage List

## Supported frontend

`tool/font_usage_inventory` opens the **Font Usage List** from the File menu,
immediately after Font Collector. Each editor owns at most one modeless list;
the editor remains usable while sources are inspected and scanned. The default
window size is 600 by 560 logical pixels.

This is the saved-ASS aggregate inventory, not Font Collector and not the font
portability audit. It calls the imported `font_usage_inventory::Scan` and
`FontUsageInventoryWatcher`; there is no second parser, font resolver or counting
algorithm. The separate `AegisubGac` entry does **not** expose the normal program's
`fontcollector inventory` JSON CLI.

Choose a directory, choose one or more saved ASS files, or drop ASS files and
directories onto the list. Each accepted batch replaces the previous sources.
Unsupported dropped paths do not replace a valid list. Recursive subdirectories
and the non-negative low-frequency threshold use the existing persisted options;
zero disables only low-frequency classification. Sources are independent of the
current document: draft edits, Undo/Redo, selection and document rebind do not
alter them. Saving a watched ASS changes its on-disk input and triggers a scan.

## Display and copying

Names and right-aligned count/status summaries are independent selectable,
read-only document text cells. They use the editbox font rather than the inspected
font. The XML/EazyLayout list deliberately does not reproduce the wx table widget.
A single cell supports ordinary fragment selection and copy; cross-cell range
selection is deliberately not provided. Stable, reliable row identity and
unchanged full cell text are required to retain a row across a refresh. A refresh
may restore its previous selected fragment and keyboard focus only when the user
has not moved focus to another control or native window in the meantime.

Enter in the threshold field, leaving that field, and its adjacent step buttons
commit a non-negative integer. Threshold-only changes reclassify the accepted
result without rescanning disk. The Enter handler belongs to the text field:
the editable single-line control consumes Enter before an ancestor key handler
can receive it.

Local tooltips retain all reasons, requested and matched names, positive matched
weights, source line ranges and matched files. The main summary shows only the
highest-priority state. Errors are red, warnings amber, low usage blue, and normal
rows use the document theme foreground; state is also written in words.

The two whole-list copy actions are available both as buttons and in the context
menu. Names-only copy writes one display name per line. Full copy writes
`display_name<TAB>localized use count`, followed by a tab and all localized reasons
when present. Windows records use CRLF with no trailing newline. Both whole-list and cell-fragment copy use the SDK plain-text clipboard boundary; neither emits ASS row formats. Tooltip metadata
and source paths are not copied. Empty, busy, stale or unavailable-all-sources
results cannot replace clipboard content; a text cell without a selection cannot
copy a fragment. A partial result with at least one successfully read file may
still expose its current rows and diagnostics.

## Ownership and updates

The shared watcher accepts a backend factory. On Windows, both the wx caller and
Gac reuse the existing `ReadDirectoryChangesW` backend in `watched_file_win.cpp`;
only its wx event-queue boundary has been extracted to the shared main-thread
dispatcher. Native I/O, rename pairing, overflow and cancellation retain their
existing owner. Notifications own their payload and borrow the listener through
a per-subscription weak delivery state. Reset clears that listener before
stopping and joining the worker, then expires queued old deliveries before any
new subscription is installed.

Named child paths matter because discovery watches source ancestors as well as
source directories. Unrelated ancestor evidence files retain their own identity
and are rejected by source filtering; they must not become broad invalidations
that continuously rescan the inventory. The abandoned coarse adapter failed this
contract in the real-entry scenario. The final implementation does not reuse or
change Gac external-subtitle reload's separate adapter and does not poll.

Sources are watched before scanning. Discovered-directory reconciliation triggers
another complete scan when subscription coverage changes. The dialog permits one
running job and one pending dirty state. Workers own source/options snapshots;
publication checks request generation and catalog generation, so an older scan
cannot overwrite a newer source or installed-font catalog. The readonly
`PublishedGeneration` and `ScanCount` observations distinguish a completed
publication from a still-running request. Source validation uses a separate revision changed only by a subsequent source-replacement request or close; file notifications, F5 and font-catalog changes cannot discard a valid pending replacement. F5 rearms failed subscriptions and
requests another scan without periodic polling or unbounded automatic retry.

The inventory native window receives `WM_FONTCHANGE`, invalidates and warms the
shared family catalog, and requests a fresh inventory publication. Every closed-to-open transition also invalidates and warms the catalog before scanning, including the first open, so changes while the list was absent cannot reuse a stale process snapshot. The UI-thread registry of open inventory owners fans that invalidation out to every open inventory in the process, so another owner cannot remain on an old catalog after one list is opened. Repeated Show on an already-open list only raises it. Stop unregisters the owner before detaching its receiver. This does not add global font-change coverage to other Gac tools. Closing stops
watchers and invalidates publication for that open session. Reopening the same
per-editor instance preserves accepted sources, rearms subscriptions and requires
a fresh result before copying. A shared worker state survives close until the old
job completes: reopening waits for that job before starting its pending refresh,
and its old-generation result cannot publish. Destruction clears the publication
receiver and removes native callbacks before the window is destroyed. No UI
callback or background scan borrows the subtitle document. System-global topmost state is not used.

## Validation status

The [current-source completion recheck](gacui-tools-workflow.md#current-source-completion-recheck-2026-10-20)
found no omitted worktree implementation or missing real-entry/XML/CMake wiring.
The rebuilt real entry passed the unchanged 12-case two-process combination once;
all eight related GUI targets then passed serially, including the independently
corrected Font Audit. The accepted-busy close/reopen and focus-publication checks
retain their exact source generations and usage oracles. This does not add
resolved-font, font-catalog, non-English inventory, DPI or native clipboard
coverage to the limits recorded in that workflow.

The following focused/CLI counts are the original integration receipts, not new
executions in the documentation-only completion recheck.

The six new watcher cases cover backend injection before discovery, subscription
coverage reconciliation, source replacement teardown, visible unavailable/rearm
behavior, precise child paths and queued Reset/rebind expiry. The native source
filter case checks changed-callback delivery, not execution of the scanner.
Actual publication and scan-count invariants belong to the real-entry scenario.

The final focused native/shared selection ran 11 cases successfully. The complete
configured C++ target ran 2936 cases: 2914 passed, 22 configuration-dependent skips,
zero failures. The normal-program inventory CLI regression ran 20 cases
successfully. Reports are under `build-dir/artifacts/tool02-tool09` as
`native-focused.xml`, `full-cpp-accepted.xml` and
`inventory-cli-final/result.json`.

The [real-entry combined workflow](gacui-tools-workflow.md) records the File-menu
entry together with grouped replacement reports, disk versus unsaved ownership,
copy/focus behavior, document lifecycle and actual native ownership. Its status
and original evidence remain separate from compilation and focused passes.

## Chinese and native font-catalog acceptance (2026-10-20)

This follow-up extends the previous coverage limits with a real Chinese-startup
entry, an installed regular font, a deliberately incomplete real font, and
native installed-font catalog changes. It does not replace the earlier
saved-source watcher or TOOL-02/TOOL-09 combination receipts.

### Defect and ownership

`10ce06ddc` introduced brace-format gettext keys in the Gac frontend, while the
existing catalogs contain the printf-format keys used by the wx frontend.
Translation lookup is exact; changing the formatter did not migrate the catalog
contract. The retained real-entry red result therefore displayed
`2 次 · Missing glyphs` and English tooltip labels alongside Chinese counts.
The fix uses the established translated keys with `agi::format`, including the
source-line plural, and supplies five missing Chinese picker/validation messages.
No global translation-service or scanner change is needed.

The GUI still calls `font_usage_inventory::Scan`. Font counting, family identity,
GDI coverage, catalog caching and request/catalog publication rules are unchanged.
Application UI language is not the shared font-name locale: the latter follows
Windows. An absent localized name is valid and does not erase the English name.

### Real inputs and lifecycle

The scenario opens **文件 → 字体使用清单…** on the real `AegisubGac` entry with
`App/Language=zh_CN` at startup. A separately loaded editor document stays clean:
no draft, undo/redo entry, row identity change or saved-file mutation is allowed.
The inventory source contains seven events and three styles; comments, unused
styles, empty/tag-only text and drawing-only text must not add font usage.

Installed Arial has one renderable interval and known complete ASCII coverage.
The existing CC0 `tests/fixtures/gdi-fonts/regular.ttf` has family
`Aegisub GDI Variant Fixture`, weight 400, and cmap entries U+0020/U+0041 only.
Its two renderable intervals contain `ABB` and `A`: real coverage must report
exactly `[66]` (B), deduplicated, rather than equating an unresolved font with
missing glyphs. GDI's returned face name is checked against `GetTextFaceW`'s
family spelling, not the font's separate sfnt full-name field.

Registration uses checked `AddFontResourceExW`/`RemoveFontResourceExW` with
`FR_PRIVATE` inside the owned app process. The controller sends actual
`WM_FONTCHANGE` only to an owned HWND. This is not a mock resolver/cache setter,
system installation, registry edit, global broadcast or external-process font
registration. Physical-file and owned-memory resolution are both legitimate.
Three add/remove pairs are checked explicitly before normal exit; RAII removal
is only failure cleanup.

Native add/remove must advance the shared catalog and produce a newer complete
publication. Changes made while closed are verified through a real menu reopen
of the retained instance. A 24-file directory with 8192 private-font intervals
and one Arial interval per file supplies a real accepted-busy refresh. Font
registration must occur while that old-catalog job is still busy; idle is not a
substitute. The obsolete job cannot become a current copyable result. The final
publication must contain exactly 196608 private uses and 24 Arial uses.

At threshold five the visible summaries are `2 次 · 缺字` and `1 次 · 低频`.
The tooltip includes both reasons, requested/returned names, weight, actual
source lines 21–22 and matched files. Hover must create an actual visible
Controls popup, not merely populate a hidden tooltip string. Whole-list copying
checks exact CRLF/TAB output, and cell selection copies the Chinese fragment
`2 次`. The native ASS picker title is also retained in its raw receipt.

### Reproduction and evidence

From the repository root, build the existing configured entry and run:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo --target AegisubGac --parallel
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo -j 1 -R '^gacui_entry_font_inventory_http_smoke$' --output-on-failure
```

The CTest registration is serial and has a 625-second outer deadline; the
scenario retains its non-resettable 600-second worker deadline. Its exact cases
are:

| Requirement | Evidence |
| --- | --- |
| Chinese real entry, singleton and independent document | `EntryFontInventoryChineseEntrypointAndDocumentOwnership` |
| Installed Arial and initially absent fixture | `EntryFontInventoryInstalledArialAndAbsentPrivateFontOracle` |
| Real registration and actual missing B | `EntryFontInventoryNativeAddPublishesResolvedGlyphOracle` |
| Real removal retires resolved data | `EntryFontInventoryNativeRemoveRetiresResolvedCatalogSnapshot` |
| Closed add and retained-instance reopen | `EntryFontInventoryClosedAddReopenRefreshesCatalog` |
| Closed remove and retained-instance reopen | `EntryFontInventoryClosedRemoveReopenRefreshesCatalog` |
| Busy old-catalog job cannot publish current data | `EntryFontInventoryBusyCatalogMutationRejectsOldJob` |
| Chinese summaries, reasons, busy status and visible tooltip | `EntryFontInventoryChineseCountsReasonsStatusAndTooltip` |
| Chinese whole-list and selected-fragment copying | `EntryFontInventoryChineseClipboardAndSelectableSummary` |
| Three checked removals, unchanged sources and normal exit | `EntryFontInventoryNormalExitChecksPrivateRemovalAndSources` |

Raw results, native input/notification receipts, Controls observations, captures,
process exits, the consumed producer identity and failure history are indexed in
`build-gacui-preferences-validation/artifacts/font-inventory-catalog/final-validation.json`.
Individual run directories remain under `artifacts/entry-font-inventory` in that
build tree. The complete configured C++ XML and process receipt are under
`build-dir/artifacts/font-inventory-catalog`.

The final post-build serial run passed all 12 GUI targets, including this exact
ten-case inventory workflow and the unchanged 12-case, two-process TOOL-02/TOOL-09
composition on the same entry binary. The other ten targets cover all four
search scopes, Font Audit, Font Picker, Style Editor, Font Collector, Workspace
and Editor. The complete configured C++ run passed 2914 of 2936 cases with 22
configuration-dependent skips and no failures, under a 120-second process
deadline. The ordinary non-automation entry also built. Clang-tidy completed
for both changed C++ files without errors or modernize-/performance- findings in
the changed sources/harness; existing readability and included-header findings
remain in the raw log.

The failure history distinguishes three initial harness/oracle errors (English
startup captions, a wrongly required optional localized name, and confusing sfnt
full name with GDI's returned face name), the actual mixed-language product red,
and a subsequent complete ten-case worker pass rejected by an incorrect generic
two-process supervisor expectation. None is erased or counted as accepted.
Correcting the one-process declaration preserves the exact case manifest and
normal-exit checks. Every rerun followed a diagnosed change or the final producer
binding after builds; the finite total cap and all attempts remain recorded.

This acceptance is Windows x64 RelWithDebInfo on an isolated owned desktop at
120 native DPI (125%): inventory UI `zh_CN`, combination UI `en_US`. It
does not establish global/system-wide installation notifications, other platforms
or DPI configurations, live language switching without restart, or cross-app
system clipboard behavior. Raw exceptional scanner/watcher diagnostic prose can
still be English; this is not complete translation of every technical failure.
The old `GetGlyphIndicesW` E_HANDLE fallback marker discrepancy is separate and
not demonstrated by this normal Uniscribe fixture path; no shared GDI repair is
claimed here.
