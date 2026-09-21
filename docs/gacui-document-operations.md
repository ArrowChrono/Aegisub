# GacUI Document and Row Operations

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

## Acceptance evidence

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

This increment does not implement duplicate/move/sort, clipboard row operations,
folding UI parity or script-driven edits. It does not close real IME, accessibility,
platform/back-end recovery, either reported video seek defect, or the complete
host-probe/migration goal. See [the progress tracker](gacui-probe-progress.md).
