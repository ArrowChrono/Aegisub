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
