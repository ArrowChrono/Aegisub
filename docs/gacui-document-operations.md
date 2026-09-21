# GacUI Document and Row Operations

The initial New/Insert/Delete baseline is `a6e0543ec`. Its acceptance records
below remain historical evidence for that baseline. The subsequent
duplicate/move/sort increment is documented separately at the end; its final
affected-target, host-smoke and full C++ regression evidence is recorded there.

## Shared operation boundary

The host adds New, Insert before, Insert after and Delete lines without creating
a separate document/history model. Existing subtitle source files remain in
place. Insertion uses `subtitle_editor_ops::CreateLineBeforeActive` and
`CreateLineAfterActive`; deletion uses `DeleteSelectedLines`, extracted from the
wx command and now called by both hosts.

The delete helper unlinks selected events but returns ownership of those events
to its caller. The result must outlive commit and selection observers, which may
still borrow the old active line. It chooses the first survivor after the first
selected run, or the preceding survivor when deleting the tail. This preserves
the wx policy even for discontiguous selection. Deleting every event inserts a
default dialogue; an empty or unmatched selection makes no change. The helper
does not commit history or own either host's selection controller.

The GacUI document records structural changes with `COMMIT_DIAG_ADDREM` through
the existing shared history. It captures the previous bookmark before mutation,
rebuilds its borrowed row index and establishes the new selection before
publishing the new history/content state. Undo/Redo restores line identities,
selection and the text bookmark. The native grid is notified when row count
changes before refreshing realized row properties, including on Undo/Redo.

## New documents and unsaved changes

New uses a fresh `AssFile` and existing application default/style-catalog
loading. It does not call the append-style default loader on the current file.
The accepted document is untitled, initially clean, and has its own fresh
history. Save opens Save As with the suggested name `Untitled.ass`.

New follows the same unsaved-change guard as Open and Close: Yes saves, No
discards, Cancel keeps editing. Cancelled Save As and invalid timing do not
apply a draft. An explicit Save of a valid draft first applies it through shared
history, then writes the file, as before. If writing fails, New is not performed:
the original document/path and edits remain, but that valid draft is now applied
and dirty, with Undo available. This is not a transactional rollback of Apply;
the external-change guard still prevents overwriting a changed source file.

Insert and Delete are disabled while loading or while any text/timing draft is
unapplied. Their public methods enforce the same rule; they neither silently
apply nor discard edits. New is unavailable while loading. Ctrl+N invokes the
same guarded action; Insert/Delete do not intercept ordinary text-box keys.

## Workspace and presentation

Accepted changes use the existing content/active-line notifications to update
libass snapshots and active-line seeking. Loaded media remains loaded across New.
The parent still owns all video presentation; row operations add no native video
child, separate Present, provider access on paint or replacement media engine.

The four actions fit the existing logical minimum. New occupies the top toolbar;
the three structural actions occupy the spare portion of the timing row. This
increment does not add another toolbar row or increase the window minimum.

## Initial New/Insert/Delete acceptance evidence (`a6e0543ec`)

The wx/core run used `RelWithDebInfo` and targets `Aegisub` and `test-aegisub`.
The wx executable built; the complete C++ suite ran 2,644 tests in 269 suites:
2,608 passed, 36 existing skips, zero failures. Exit was zero after 61.611 seconds
under a 300-second hidden supervisor. Records are
`build-dir/artifacts/gacui-document-ops/full-cpp-final.log` and
`full-cpp-final.result.txt`. Existing configuration and
`VCPKG_MANIFEST_INSTALL=OFF` were preserved.

Six focused `subtitle_editor_ops` cases verify contiguous and discontiguous
successors, tail predecessors, delete-all defaults, unmatched/empty no-ops and
removed-row lifetime across actual commit and selection callbacks. The last
case also verifies that the helper itself does not commit.

The dedicated `gacui_document_ops_smoke` passed its final narrow run (1/1 CTest,
2.14 seconds), with these nine checks:

| Check | Evidence boundary |
| --- | --- |
| `DocumentNewCreatesUntitledDefaultsAndResetsHistory` | Empty/absent-document no-ops, fresh default content/history, first Save As and persisted data. |
| `DocumentInsertPreservesFieldsIdsBookmarksAndSaveCheckpoint` | Literal before/after timing, style-only inheritance, stable original IDs/fields, selected new identity, bookmarks and saved/dirty Undo/Redo. |
| `DocumentDeletePreservesSurvivorsAndRestoresNoncontiguousHistory` | Head/middle/tail/discontiguous/all/sole deletion, survivor/default identity, metadata, selection and history restoration. |
| `DocumentWorkspaceStructuralEditsRefreshGridAndLiveMedia` | Real controls, native row cells/highlights, accepted active-line seeking and actual libass output pixels after deletion and Undo/Redo. |
| `DocumentWorkspaceVirtualRowsFollowStructuralUndoRedo` | Scrolled EOF shrink/restore, native cell text/timing/style and same-count sole-row replacement. |
| `DocumentWorkspaceGuardsDraftsAndPendingLoads` | Disabled buttons and direct-command refusal while text/timing drafts or a pending load exist; preserved caret, state and media. |
| `DocumentNewGuardsCancelInvalidSaveAndRetainsMedia` | Cancel, cancelled Save As and invalid timing retain exact draft state; guarded replacement retains loaded media. |
| `DocumentNewFailedSaveRetainsAppliedHistoryAndExternalFile` | Valid draft Apply followed by failed I/O cancels New, retains original identity/path, applied caret/history and dirty state, and preserves external bytes. |
| `DocumentNewSuccessfulSaveAndDiscardStartFreshHistory` | Saved accepted edits, explicit discard and fresh untitled history, including the routed Ctrl+N action. |

The first run exposed an untitled-path Save As error: Windows cannot resolve
`absolute(empty_path)`. Overwrite-current detection now skips comparison when
there is no current filename. The successful New/Save As case verifies the
actual on-disk result rather than only a dialog return value.

The final host run rebuilt `AegisubGac`, `AegisubGacVideoProbe`, all eleven GacUI
smoke executables and the five core smoke targets, then passed **17/17 selected
CTests** in `RelWithDebInfo` (27.07 seconds). The document-operations case passed
all nine checks in 2.13 seconds. Records are
`build-dir/artifacts/gacui-document-ops/build-all-final.log` and
`tests-all-final.log`.

The actual main process also launched, responded and closed with exit zero on
an isolated desktop, without global input or a desktop switch. Its record is
`build-dir/artifacts/gacui-document-ops/main-process/validated-run/lifecycle.txt`.
The physical 820 x 840 resize is lifecycle evidence, not logical layout proof;
the new smoke checks the actual logical minimum's controls for clipping and
overlap separately. New/changed C++ sources were formatted and checked with
clang-tidy, without new modernize/performance diagnostics.

Automated input remains window-local on an isolated desktop, with finite
process deadlines and no audible playback fixture. Native row-cell checks are
separate from document-derived debug IDs; media readback still does not prove
physical scan-out or cross-GPU compatibility. Sharing deletion and compiling wx
does not establish complete interaction parity through both actual hosts.

At this initial baseline, duplicate/move/sort, clipboard row operations, folding
UI parity and script-driven edits remained unimplemented. The subsequent
duplicate/move/sort work is described below; the other boundaries remain open.
Neither increment closes real IME, accessibility, platform/back-end recovery,
either reported video seek defect, or the complete host-probe/migration goal.
See [the progress tracker](gacui-probe-progress.md).

## Duplicate, move and sort increment

### Shared mutation and history contracts

Plain duplication and the wx frame-split commands now use the shared
`subtitle_editor_ops::DuplicateLines` operation. Each contiguous selected run is
copied immediately after its originals, preserving event order and dialogue
fields while assigning fresh dialogue IDs. Complete copied fold groups receive
fresh group IDs with their collapsed state preserved; partial groups lose their
copied fold markers instead of introducing orphaned or reused group identities.
Unrelated extradata is retained. The wx split path supplies its existing timing
adjustment through the helper's callback; the GacUI duplicate action supplies no
timing adjustment and is not a frame-split UI.

The helper does not commit or own host selection. GacUI selects all copies,
makes the first copy active, clears the new text caret and records one
`COMMIT_DIAG_ADDREM` change. It captures the old bookmark before mutation and
reindexes borrowed rows before publishing the new selection and content.

Move uses the existing `subtitle_grid_ops::MoveSelectionUp/Down` operations.
Selected runs cross one adjacent unselected row in the requested direction;
runs already against the corresponding boundary stay in place while other runs
can move. Sorting uses the existing `AssFile` Start, End, Style, Actor, Effect
and Layer comparators, without introducing locale-aware or secondary-key rules.
Equal keys retain their relative order. **Sort selected blocks** sorts each
contiguous selected block independently; it does not gather selected lines
across unselected gaps. **Sort all lines** explicitly sorts the whole document.
An empty selected-only scope is rejected before the shared API, whose empty
limit otherwise means sort-all.

Reorders retain dialogue IDs, active/selected identities and the text bookmark,
including an active line outside the selection. Rows and selection are coherent
before a `COMMIT_ORDER` notification. Empty selections, complete boundary runs,
and already sorted scopes do not create history, mark the file dirty or advance
the document revision. Actual changes remain one undoable history step.

Live Move/Sort also retain the Shift-selection anchor by dialogue identity, not
by the old row number or the current active row. A subsequent Shift selection
therefore extends from that anchor's new position. This does not expand the
shared history bookmark schema: historical Undo/Redo still restores the range
anchor to the active row, as before. Full historical range-anchor parity remains
a separate limitation, not an implied result of live-anchor preservation.

### Rows menu and workspace boundary

A **Rows** dropdown occupies the remaining top-toolbar space. Its commands are
Duplicate selected lines, Move selected lines up/down, Sort all lines and Sort
selected blocks; the two sort submenus expose the six existing keys. No toolbar
row or larger preferred window minimum is added. These actions use explicit
menu commands rather than taking ordinary clipboard or text-navigation keys
away from the text editor.

Both menu availability and public action methods enforce the existing pending
load and unapplied text/timing-draft guards. They neither apply nor discard a
draft implicitly. Reorders refresh actual native detail cells and selected/active
styles without a row-count reset; duplication uses the existing count-change
notification path. Selection identity remains authoritative in the document.

Content notifications update the existing libass snapshot while keeping loaded
media sources. An order-only operation does not pretend that the active dialogue
identity changed or force a new active-line seek. Video remains composited by
the same parent surface: this increment adds no child video window, independent
Present, decoder or paint-time provider access.

### Final row-order acceptance evidence

The extended `gacui_document_ops_smoke` retains the earlier nine groups and adds
these five, for fourteen successful named checks:

| Check | Evidence boundary |
| --- | --- |
| `DocumentDuplicateUsesFreshRunCopiesAndSharedHistory` | Literal discontiguous run/copy placement, distinct copied IDs and complete field preservation, fresh collapsed fold groups, unrelated extradata, selection/caret and saved-history Undo/Redo. |
| `DocumentMovePreservesIdentityBookmarksAndBoundaryNoOps` | Independent Up/Down permutations, boundary runs, active-outside-selection identity/caret, no-op revision/history, and the next Shift selection after live Move and Sort remap a distinct anchor. |
| `DocumentSortUsesStableKeysAndSelectedRunScope` | All six independent comparator permutations and stable ties, selected contiguous-block scope, singleton-run/empty-event/single-row/already-sorted no-ops, selection bookmarks and Undo/Redo. |
| `DocumentRowsMenuRoutesCommandsAndPreservesDraftGuards` | Real native popup/submenu hierarchy and command identity for all keys/scopes, actual seven-cell labels and active/selected styling, scrolled EOF movement/duplication, and refusal/closure during drafts and pending loads. |
| `DocumentReorderRefreshesNativeCellsAndLiveOverlay` | Overlapping same-layer red/blue vector drawings change actual output order after Move and Actor sort; exact Undo/Redo pixels and retained media generations. |

The selected-only empty-scope test uses an empty-event document. The public
selection policy does not permit deselecting the last selected row of a nonempty
document; a nonempty document with zero selection was not fabricated or claimed
as an exercised interaction. The reachable noncontiguous singleton-run case
separately verifies that selected sorting does not become sort-all.

Final evidence uses `RelWithDebInfo`; records are under
`build-dir/artifacts/gacui-row-order` unless noted otherwise:

- `build-all-final.log`: `AegisubGac`, `AegisubGacVideoProbe`, all eleven GacUI
  smoke executables and the five core smoke targets rebuilt successfully.
- `tests-all-final.log`: **17/17 selected CTests passed**, exit zero in
  **28.03 seconds**; the fourteen-group document case took **2.48 seconds**.
  Its final named report is
  `build-gacui/artifacts/gacui-document-ops-5513d313487e4ee9a8493934a5388bff/document-ops-result.txt`,
  with fourteen PASS entries and `STATUS passed`.
- `build-final.log` and `test-final.log`: the exact-source narrow document run
  also passed **1/1 CTest**, fourteen groups, in 2.65 seconds (2.66 seconds total).
- `full-cpp-final.log` and `full-cpp-final.result.txt`: wx `Aegisub` built and
  `test-aegisub` ran **2,651 tests in 269 suites; 2,615 passed, 36 existing skips,
  zero failures**. The command exited zero in **48.619 seconds**, without timeout,
  under a 300-second hidden supervisor. All seven shared duplicate regressions
  passed, including complete/partial fold metadata and callback behavior.
  Existing build configuration and `VCPKG_MANIFEST_INSTALL=OFF` were preserved.
- `main-process/final-run/lifecycle.txt`: the latest actual main binary was
  found after 215 ms, responded in 5.6174 ms, resized and closed with exit zero
  on an isolated desktop. Global input and desktop switching were false.
  The physical resize is lifecycle evidence, not logical layout or scan-out.

One narrow harness check initially expected native menu closure synchronously.
Pinned GacUI's Windows `Hide` posts `WM_CLOSE`, while the smoke holds a single
main callback. The harness now dispatches at most 32 pending `WM_CLOSE` messages
per known, owned popup window before checking closure. It does not pump the
general queue, synthesize input, or add a production nested message loop; the
closure and draft-preservation assertions remain intact.

These are current-source results, separate from the historical `a6e0543ec`
records above. Native menu checks use framework events and real popup objects;
the output oracle reads completed retained GL pixels, not physical display
scan-out. This establishes the narrow duplicate/move/sort workflow, not complete
actual-host wx interaction parity, clipboard/script workflows, folding UI,
historical range-anchor parity or the broader outstanding migration gates.
