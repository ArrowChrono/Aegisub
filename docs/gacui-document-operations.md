# GacUI Document and Row Operations

The [migration master ledger](gacui-migration-ledger.md#scope-and-status) is the
canonical current inventory and priority index; its
[editing/grid/selection section](gacui-migration-ledger.md#editing-grid-and-selection)
includes older unported commands as well as
[recent exp increments](gacui-migration-ledger.md#recent-exp-increments).
This topic retains the operation contracts, historical failures and acceptance
below. The source-only reconciliation baseline was `a69b80fc5`. The subsequent
[core structural-editing batch](gacui-structural-editing.md), based on
`1ef4b9d43`, owns its separate implementation and validation receipts.

Gac has six sort keys (Start, End, Style, Actor, Effect and Layer), not the four
additional Text, Stripped Text, raw-length and rendered-character-count keys.
All four Join modes (concatenate, keep first, karaoke and ASS line breaks),
Swap, whole-document row Select All and Unicode-whitespace split now use the
existing source identities, shared helpers, history and folding owner through
real default Subtitle menu entries. Recombine is now delivered in the separate
[Recombine/direct-timing workflow](gacui-recombine-timing-workflow.md). Frame/cursor splits remain
missing Gac commands. Selection history and wx return-anchor behavior
are separate older gaps; the live Shift-selection anchor described below does
not implement them. [Folded grid](gacui-folded-grid.md) is implemented by
`a69b80fc5` with scoped Windows 125% acceptance, not a remaining row-projection
implementation gap. See [next work and dependencies](gacui-migration-ledger.md#next-work-and-dependencies)
before choosing another batch.

The initial New/Insert/Delete baseline is `a6e0543ec`. Its acceptance records
below remain historical evidence for that baseline. The duplicate/move/sort
baseline is `3e9156999`, with its own final affected-target, host-smoke and full
C++ evidence below. The explicit row-clipboard baseline `0cce831b6` is partially
validated through shared-core and injected-host checks; native acceptance remains
open after a private-station environment-prerequisite failure. The subsequent
Paste Over increment is validated through shared policy/model and injected
clipboard/native field-dialog checks, without closing the native clipboard gate.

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
UI parity and script-driven edits remained unimplemented. Subsequent sections
and the current master ledger supersede that missing-feature list; its
historical acceptance limits are not retroactively passed by later work.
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
and Layer comparators, plus the [EDIT-05 text/length keys](gacui-text-sorting.md),
without introducing locale-aware or secondary-key rules.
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
selected blocks; the two sort submenus now expose ten keys (the original six
plus EDIT-05). No toolbar row or larger preferred window minimum is added. These actions use explicit
menu commands rather than taking ordinary clipboard or text-navigation keys
away from the text editor.

Menu availability and public actions refuse pending loads and invalid or
incomplete editor input. Sorting additionally refuses any unapplied timing
draft; explicit Apply/Enter or Discard is required, with no implicit transition.
Body text is live rather than a separate pending draft. The
[EDIT-05 record](gacui-text-sorting.md) documents the restored sort guard and
current native acceptance; the original six-key evidence below is historical.
Reorders refresh actual native detail cells and selected/active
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

## Explicit row clipboard increment

### Shared codec and document boundary

The new `subtitle_clipboard` module extracts the existing wx row serialization,
parsing and copied-fold policy rather than defining another subtitle format.
`Data` carries ordinary UTF-8 ASS text and the existing private payloads
`AegisubInternalDialogueExactMsV1` and `AegisubInternalDialogueFoldingV1`.
Ordinary text follows the existing frame-aware legacy ASS time projection;
the exact payload preserves millisecond timing. Copy retains selected event
order, strips copied fold markers and separately describes complete selected
fold groups. It does not record document history or touch the OS clipboard.

Paste first attempts the complete exact payload. If it is not valid ASS, the
explicit row action falls back to the existing per-line ASS/plain-text policy:
valid ASS rows retain their fields, while unparseable rows become plain dialogue
text with Start and End both zero. CR/LF splitting, trimming and blank-token
behavior remain shared with wx; whitespace-only plain rows are not silently
discarded as malformed ASS. An empty prepared result makes no document change.
The wx text-control path retains its strict ASS-only detection before falling
back to ordinary text paste; GacUI's new action is explicitly a row paste.

Preparation allocates owned fresh-ID dialogues, strips destination-recognized
fold references and validates copied group ranges without changing the target
file. The model reserves its row/selection storage and captures the old history
bookmark before allocating new destination fold definitions. Valid complete
groups receive fresh IDs; malformed or partial copied fold data is not restored.
Pasted rows are inserted before active, all become selected, the first becomes
active, and the text caret clears before `COMMIT_DIAG_ADDREM` publication. A
loaded file with no events accepts insertion at the end; an absent document does
not implicitly become a new file.

For the loaded-empty case, `SubtitleHistory::Record` gains the explicit
`EmptyDialoguePolicy::Preserve` opt-in used by GacUI. It records an empty event
baseline so Undo can remove the first pasted rows without synthesizing a spare
dialogue. The default remains `AddDefault`, preserving existing wx callers'
normalization. This is not a general history-schema redesign; the existing
historical range-anchor limitation remains.

### V1 metadata portability limit

**Unrelated extradata is not portable between documents in clipboard V1.** The
payload carries numeric per-line references, not their key/value definitions or
a source-to-destination ID map. Destination-recognized fold references are
stripped and explicit complete fold groups are rebuilt, but other and unknown
references retain the existing wx behavior. An ID can be absent in the receiving
file, refer to a different destination entry, or collide with an ID allocated
later. Retaining a numeric reference must not be described as importing its
source metadata. This increment deliberately does not invent a new clipboard
format or silently promise cross-document metadata equivalence. Styles, fonts
and attachments are not imported as document resources by copying row strings.

### Host service, guards and failure behavior

The existing Rows menu adds **Copy selected lines**, **Cut selected lines** and
**Paste lines**. Clipboard transport is an injectable `RowClipboard` service;
the document owns no HWND, clipboard handle or global input hook. Pending loads
and unapplied body/timing drafts block these explicit row commands. Refreshing
the window does not query the user's clipboard; Paste reads only on invocation.
Text-editor Ctrl+C/Ctrl+X/Ctrl+V behavior is not redirected to row operations.
At this clipboard baseline, Paste-over UI and dedicated row-command hotkeys
remained deferred. The following increment adds Paste Over; row hotkeys remain
outside its scope.

Cut finishes a successful clipboard write before invoking the existing shared
deletion/history path. Failed writes retain the rows. Cut and Paste also check
that the document revision, load state and draft state still match the captured
intent after native clipboard calls, which can dispatch messages. They refuse
to mutate a newer selection/document rather than apply stale clipboard intent.
Read/parse failures do not delete or overwrite existing subtitle rows.

The Windows adapter verifies owner lifetime, process and UI thread before native
access. It publishes `CF_UNICODETEXT` plus verbatim private payloads, and prepares
conversion/allocation before clearing the clipboard. Multi-format Win32
publication is **not atomic**: a later publication failure can leave a partial
clipboard update, but remains an error so Cut keeps its source rows. A locked
clipboard fails explicitly without an unbounded retry loop. This does not add
another video surface or alter the parent-composited presentation boundary.

### Isolated native acceptance prerequisite and failed attempt

Host workflow checks use an injected in-memory clipboard, not the interactive
Windows clipboard. Native adapter checks use a separate plain Win32 executable
launched by `run-gacui-native-clipboard-smoke.ps1` on a newly created private
window station and desktop. A hidden disposable worker creates and owns those
objects; the probe verifies its actual process station and thread desktop match
the generated names and rejects `WinSta0` **before any clipboard API**, including
format queries. Its separate lock-holder child uses the same explicit private
station/desktop and repeats the gate.

The supervisor itself contains no clipboard operations. It changes only its own
disposable process's station while creating the private desktop, restores that
association, and never switches the visible desktop or injects global input.
It starts the probe suspended, assigns a kill-on-close job before resuming, and
keeps the private station/desktop handles alive through process cleanup. Parent,
probe and lock-holder waits are bounded; descendants remain in the owned job.
Native success requires the complete named report, not only process exit zero.

The native supervisor requires authority to create a uniquely named window
station. [Microsoft's CreateWindowStationW contract](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-createwindowstationw)
allows only Administrators to specify that name. This non-elevated session
returned **`ERROR_ACCESS_DENIED` (5)** before launching the native probe, so no
native clipboard acceptance checks ran. A separate, clipboard-free diagnostic
using the documented automatic name with `CWF_CREATE_ONLY` returned
**`ERROR_ALREADY_EXISTS` (183)**. That existing station was not reopened, reused
or deleted. There is no elevation, alternate-token launcher, unnamed-station
fallback or interactive-clipboard fallback in the supervisor.

The retained supervisor uses named `CWF_CREATE_ONLY`, reports `NativeErrorCode`
and preserves its full inner-exception chain. The native CTest remains enabled
and fails visibly when its prerequisite is absent; the result is not converted
to a pass or skip. Native acceptance requires a supported execution environment
that can create a fresh private station. Diagnostic records are under
`build-dir/artifacts/gacui-clipboard/station-diagnostic`; the initial failed
supervisor record is
`build-gacui/artifacts/gacui-native-clipboard-3c5afd4fb50d4d3daf1be0dbd61ca3a2`.
The final failed attempt retains its native error/inner exception in
`build-gacui/artifacts/gacui-native-clipboard-af3911be6598479c808de16c36352b77/native-supervisor-error.txt`.

The executable was separately launched only to verify refusal of explicit
`WinSta0`: it exited 1 with `Refusing native clipboard acceptance on the user
window station`, before clipboard APIs. The bounded guard-only record is
`build-dir/artifacts/gacui-clipboard/native-guard/guard-result.txt`. This proves
the early refusal path, not the native clipboard test body or adapter behavior.

The native gate remains directly runnable in a supported environment, without
the command or supervisor attempting elevation or changing the isolation rule:

```powershell
ctest --test-dir build-gacui -C RelWithDebInfo -R '^gacui_native_clipboard_smoke$' --output-on-failure
```

### Partial clipboard acceptance evidence

The injected-host smoke passed its six named groups in `RelWithDebInfo`:

| Check | Evidence boundary |
| --- | --- |
| `ClipboardCopyPreservesExactUnicodeFoldStateAndHistory` | Exact and legacy timing, Unicode/ASS text and comments, selected order, complete-fold descriptors, unchanged source bytes/history/bookmarks. |
| `ClipboardPasteUsesFreshIdsExactTimesAndSharedHistory` | Before-active insertion, fresh IDs, complete fields and copied fold identities, save checkpoint and Undo/Redo. |
| `ClipboardPasteFallsBackToPlainRowsAndRestoresEmptyDocuments` | Malformed exact fallback, plain/ASS mixed rows, empty no-op, absent-document refusal and faithful loaded-empty Undo/Redo. |
| `ClipboardCutRequiresSuccessfulWriteAndUsesSharedHistory` | Injected Write failure retains rows/caret/history/media; successful Cut and Undo/Redo preserve copied data and actual subtitle pixels. |
| `ClipboardPasteRefreshesNativeMediaAndRejectsReentrantSelections` | Failed reads and stale selection/draft intent are rejected; native cells and actual glyph pixels recover after Paste/Undo/Redo. |
| `ClipboardGuardsDraftsLoadsAndLeavesTextShortcutsUntouched` | Menu/method guards avoid transport access, preserve drafts and media, leave host Ctrl+C/X/V preview unhandled, and permit loaded-empty Paste. |

Current records under `build-dir/artifacts/gacui-clipboard`:

- `build-all-final.log`: both GacUI entries, all thirteen GacUI smoke executables,
  five core smoke targets and the whole-archive audit target built successfully.
- `tests-all-final.log`: the complete selected run finished **18 passed / 1
  failed out of 19**, **31.89 seconds**, CTest exit **8**. The enabled native
  test failed its environment prerequisite in 1.36 seconds; all other selected
  tests passed. The injected six-group clipboard case took **2.16 seconds** and
  the fourteen-group document-operation case took **2.71 seconds**. This is
  explicitly not an all-smokes-passing result.
- `test-first.log`: injected `gacui_clipboard_smoke` passed in **2.31 seconds**;
  `gacui_native_clipboard_smoke` failed its station prerequisite in 1.89 seconds.
  The paired run was **1 passed / 1 failed**, not a successful native run.
- `full-cpp-final.log` and `full-cpp-final.result.txt`: wx `Aegisub` built and
  `test-aegisub` ran **2,663 tests / 270 suites; 2,627 passed, 36 existing skips,
  zero failures**, exit zero in **77.873 seconds** under the 300-second deadline.
  The eleven shared-codec cases include direct partial-copy payload checks, so
  later paste-time marker stripping cannot hide leaked copy-time fold IDs.
  The new history case verifies empty-baseline preservation with inserted IDs.
- `focused.stdout.log`: the codec and new history tests, plus their data fixture,
  passed **13/13 focused CTests** in **3.73 seconds**.
- `core-link-audit.log`: the whole-archive core audit executable ran and exited
  zero; this is distinct from only compiling its target.
- `main-process/final-run/lifecycle.txt`: latest actual main discovery in 201 ms,
  responsiveness in 7.5478 ms and normal close with exit zero, with no global
  input or desktop switch. This is lifecycle evidence, not clipboard interaction.

The GUI smoke uses only the injected row transport and host shortcut preview;
it does not invoke the text control's native clipboard commands. GacUI's normal
runtime still registers clipboard formats/listeners, so this is a claim about
not reading/writing interactive clipboard **contents**, not the absence of all
clipboard-related system calls. Neither older baseline results nor these
injected-host results prove actual cross-application wx/GacUI clipboard behavior.
At this baseline, native acceptance, portable extradata, paste-over, row hotkeys,
script mutations and the broader migration gates remained open. Subsequent
Paste Over work does not change the recorded native environment failure.

## Field-selective Paste Over increment: bounded host acceptance

### Shared targeting and field policy

The document adapter adds the pure query `PreviewPasteOver(source_count)` and
`PasteOverLines(data, fields)`, reusing `paste_over_policy::BuildPlan` and
`ApplyFields`. The preview returns the target row indices, available target
count and whether a count mismatch requires a host decision. It does not read
clipboard contents, change selection, or create history.

Targeting retains wx behavior:

- With one selected row, paste downward from the active row, even when active
  lies outside the selected set. If active is unavailable, use the selected row.
  Confirmation is required only when the source exceeds the remaining rows.
- With multiple selected rows, use those rows in event order without filling
  unselected gaps. Any source/selection count mismatch requires confirmation.
- After an accepted mismatch, use the smaller source/target count. Excess source
  rows are ignored; unmatched target rows remain untouched. Empty source,
  document or selection produces no targets and no confirmation request.

The existing eleven fields remain Comment, Layer, Start, End, Style, Actor,
left/right/vertical margins, Effect and Text. Existing legacy ten-field masks
are normalized with Comment disabled; short masks are padded and long masks
truncated by the shared policy. Time comparisons use exact milliseconds, not
the centisecond-rounded implicit `agi::Time` comparison. Independent field
selection does not introduce new coupled timing validation or silently adjust
unchecked fields.

### Prepared in-place edit and history

The model parses the captured exact/text clipboard payload through the shared
codec with fold restoration disabled. It prepares identity-preserving target
value snapshots and applies the shared field mask to those snapshots before
establishing a history boundary. Only genuinely changed targets are retained
for publication. No targets, no enabled fields, or unchanged selected values
return false without changing revision, dirty state or Undo/Redo history.

An accepted edit assigns the prepared value payloads to the existing dialogue
objects and records one `COMMIT_DIAG_FULL` change. It does not assign intrusive
list hooks, insert/remove/reorder rows, import source extradata, create copied
fold groups or replace document style/font/attachment resources. Existing row
IDs, extradata references, selected/active identities and the live range anchor
remain intact. The Style field changes only the selected row's style name.

The text caret clears only when the active row's actual body text changes. A
timing/style-only change, unchanged active text, or changes confined to other
rows preserve that caret. The old text bookmark is captured before mutation for
Undo; the existing historical range-anchor fallback is not expanded here.
Content notification continues through the same libass/media path, without an
active-identity-change signal or another video presentation surface.

### Guarded native field dialog

The Rows menu opens Paste Over after reading one clipboard payload and capturing
the document revision. Count mismatch uses the existing interaction service;
the field chooser is an actual GacUI modal window with eleven checkboxes and
All, None, Times, Text, Paste over and Cancel actions. The last accepted mask
persists through the existing option; cancellation does not persist a new mask.
The chooser declares a 400 by 500 client minimum. GacUI's custom title-bar area
reduces the usable container height, so layout acceptance measures the actual
eighteen child-control bounds and rejects clipping or pairwise overlap rather
than inferring fit from the requested window size.

The host retains the captured data/revision through both decisions, rejects a
changed document/selection, pending load or new draft before application, and
does not reread the transport on Apply or Redo. Body drafts and independent
invalid timing drafts block Paste Over before clipboard access. Cancel,
window-close and Escape leave rows, caret, history and accepted media unchanged.
The model itself neither opens dialogs nor accesses the operating-system
clipboard. Row-command hotkeys remain separate from ordinary text-box behavior.

GacUI's modal-close callback precedes restoration of the owner. Field completion
is therefore queued until after the close callback returns; pending completion
still blocks duplicate dialogs and normal owner close. Dialog/editor lifetime
tokens reject queued acceptance after destruction. Closing a live owned dialog
during teardown sends only that window's close message while the owner is alive,
not a global input pump. No separate video child, Present, or provider access on
paint is added; the parent-owned composited surface remains unchanged.

### Current acceptance evidence

The final configuration is `RelWithDebInfo`; existing build settings and
`VCPKG_MANIFEST_INSTALL=OFF` were retained. `Aegisub`, `test-aegisub`, `AegisubGac`,
`gacui-paste-over-smoke` and the selected GacUI/core regression targets built.
Current records below are under `build-dir/artifacts/gacui-paste-over/`, separate
from historical baseline evidence:

- `test-final.log`: `gacui_paste_over_smoke` passed **1/1** in **2.43 seconds**.
  The smoke has a 120-second supervisor and 135-second CTest limit. All seven
  required groups were emitted with `STATUS passed`:
  - `PasteOverModelMapsExactFieldsAndPreservesDestinationIdentity`
  - `PasteOverModelFallbackAndNoOpsDoNotCreateHistory`
  - `PasteOverNativeDialogPresetsCancelAndClosePreserveState`
  - `PasteOverNativeApplyUpdatesCellsMediaAndSharedHistory`
  - `PasteOverMismatchConfirmationUsesActualTargetCounts`
  - `PasteOverGuardsDraftsLoadsAndReentrantIntent`
  - `PasteOverDialogLifetimeRejectsQueuedAcceptance`
- `tests-regression-final.log`: the explicitly selected **non-native-clipboard**
  GacUI/core subset passed **19/19** in **32.43 seconds**, exit zero. The run
  excluded `gacui_native_clipboard_smoke` explicitly; it is not a 20/20 result
  or a full native-clipboard acceptance claim. Paste Over passed again in
  2.39 seconds, row clipboard in 2.27 seconds and document operations in
  2.52 seconds.
- `testagent-core/focused.stdout.log`: twelve `paste_over_policy` cases plus the
  setup fixture passed **13/13** in **1.52 seconds**. These include independent
  single-field masks, legacy normalization, unchanged values, and exact
  millisecond differences within one centisecond bucket.
- `full-cpp-final.log` and `full-cpp-final.result.txt`: `Aegisub` and
  `test-aegisub` built, then the complete C++ suite ran **2,670 tests in 270
  suites: 2,634 passed, 36 existing skips, zero failed**, exit zero in
  **40.173 seconds**, under a 300-second supervisor.
- `core-link-audit.log`: the whole-archive core audit executable ran, exit zero,
  in 0.122 seconds under a 30-second bound; this is not just a build result.
- `main-process/final-run/lifecycle.txt` and `supervisor.result.txt`: the latest
  actual `AegisubGac` was discovered in 253 ms, responded in 3.9091 ms and closed
  normally with exit zero. The supervisor exited zero in 1.609 seconds under
  a 90-second bound, with no global input or desktop switch. This is lifecycle
  evidence, not clipboard or dialog interaction acceptance.

The 19-test regression selection was explicit:

```powershell
ctest --test-dir build-gacui -C RelWithDebInfo `
  -R '^(gacui_.*|aegisub_core_smoke|core_api_facade_smoke|core_c_api_smoke|core_c_api_shared_smoke|provider_manager_registry_smoke)$' `
  -E '^gacui_native_clipboard_smoke$' --output-on-failure --timeout 135
```

The GUI smoke checks independently expected row fields and identities,
noncontiguous targets and untouched gaps, both mismatch decisions, metadata and
saved checkpoints, actual native cell labels and libass red/blue/black pixels,
and exact Undo/Redo restoration. Replacing the injected clipboard while the
chooser is open proves the original snapshot is retained. No-field and equal
applications leave history and accepted-frame counts unchanged. It also checks
owner restoration before deferred completion, destruction with queued acceptance
and destruction with the chooser still open. Control activation follows pinned
GacUI's BeforeClicked/Clicked/AfterClicked sequence; no physical input is injected.

These checks use an injected in-memory row clipboard and isolated test surfaces.
They do not exercise native clipboard contents, cross-application transfer or
physical keyboard/mouse behavior. The unchanged native clipboard test remains
registered and enabled; its previously recorded private-window-station failure
is still an open prerequisite. This increment did not retry it, alter tokens,
relax assertions or select a shared/interactive-station fallback. Actual wx/GacUI
clipboard and input parity, portable V1 extradata, row hotkeys, script mutations
and the broader migration gates remain open.
