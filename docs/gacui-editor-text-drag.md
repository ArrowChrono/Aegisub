# Same-control ASS body text dragging

## Editing contract

The editable ASS body keeps the stock `GuiDocumentViewer` and subtitle document owner. Press inside an existing selection and exceed the current native DPI-aware drag threshold to preview a move; hold Ctrl for a copy. The drop marker is a non-text, input-transparent composition using the configured Normal foreground. Its retained fill is refreshed on preview updates, including gestures after an editor palette change. Hit testing and marker placement use live stock caret geometry, clipping and native coordinate conversion after wrapping, scrolling or resizing.

Preview, cancellation, drops outside the body and drops on either selection edge or inside it leave body text, document state, bookmarks, staged metadata/timing and global history unchanged. A below-threshold release is an ordinary caret click, not an edit. A byte-identical result is a no-op and is not broadcast to other selected rows.

A real drop reuses `BuildTextDragPreview` and ordinary `UpdateText` selected-plus-active semantics. All selected rows, plus an active row outside that selection, receive the new complete active body text. Existing conversions connect UTF-8 helper offsets, UTF-16 bookmarks and native caret positions. One global Undo/Redo restores affected full texts and the directed bookmark. Drop preserves unrelated staged fields; global Undo/Redo keeps its existing full-refresh draft policy. There is no second layout, input or Undo engine.

## Input and lifetime boundaries

`EditorWindow::TextDrag` owns the adapter in `src/ui/gacui/editor_text_drag.cpp`. Native Down identifies the current document, selected rows, active line, revision, body and caret before arming. Ordinary unmarked SDK automation Down retains stock selection handling and cannot authorize a custom drop.

Esc, actual null/non-null capture loss outside a legal native release, cancel-mode, focus/enable changes, source/caret/selected-set/row/document changes, close and controller retirement cancel. Late, replayed or foreign requests cannot commit or drain a newer owned stream. Queued callbacks use weak lifetime and current interaction/source checks. An idle adapter does not release another stock gesture’s capture.

Native MouseUp is provisional: commit happens only after the routed native dispatch frame retires. The controlled smoke stream additionally leases the complete window/controller/model owner, performs official SDK mouse/modifier draining and acknowledges only the current source/lifetime ticket. Ctrl stays held across Down/Move/native Up, and is released after official SDK LeftUp but before the zero-input drain ACK. Dead queued owners retire without SDK work on a destroyed window.

This is a Windows application-owned native/stream boundary, not an SDK fork or proof that arbitrary external HWND destruction or stock global HTTP IO state has equivalent lifecycle behavior. The controller is split from the already large editor command-routing TU; no `/bigobj` or vendor change is required.

## Independent acceptance

The existing private non-input desktop runner executes `gacui_text_drag_smoke`, with exactly 30 ordered named cases and 45/60/85-second business/supervisor/CTest bounds. The business deadline begins after workspace setup, not at process creation. Every actual launch and failure remains in the original cumulative drag/cancel ledger.

| Revision/run | Observed outcome |
| --- | --- |
| Regression-first 13 | The strengthened first case changed the private Normal foreground after a prior gesture. The unchanged controller retained black marker ink instead of configured blue and failed its actual-pixel oracle. Only then was color refresh fixed in the owning preview-update path. |
| Correct 14 | Complete 30/30, raw CTest0/worker0; 13 actual native images viewed and independently reviewed. |
| Independent fault 15 | Suppressing only a valid drop failed the literal Unicode move oracle after exactly one prior PASS; raw CTest8/worker1. |
| Independent fault 16 | Transparent marker fill retained valid state/allocation but failed actual GPU pixels before any PASS; raw CTest8/worker1. |
| Exact-restored 17 | Byte-exact source restoration, forced controller recompilation and fresh PDB/runtime binding, then complete 30/30. |
| Actual integrated 18 | Preserved trial-OFF `build-gacui` configuration, actual checkout app/smoke source/PDB/runtime binding, then complete 30/30; 13 actual native images viewed and independently reviewed. |

Each complete reviewed run verifies four native owner lifetimes, 34 ordered native-Up → official zero-input drain → ACK chains, sustained Ctrl, foreign/replayed tickets, real close/destruction and actual controller retirement. Raw BMP reading independently confirms move/configured-blue/copy before/preview/cancelled columns each 0/16/0, wider copy ink, and recomputed scroll/resize markers. Rendering is not inferred from state fields alone.

The actual integrated app and smoke bind 11 and 17 source/header inputs respectively, with three runtime libraries. Three existing shared drag tests pass; full C++ is 3229 passed, 22 skipped, zero failures/errors. Four actual changed TUs pass clang-tidy with no additional modernize/performance warnings; new C++ files are formatted. Original caches, tidy database and unrelated mixed work remain intact.

Local revision-bound evidence, exact commands, patch identities, failures and receipts are under `build-gacui/artifacts/gac-single-document-20261115-remaining/text-drag-candidate/`, especially `test-value-evidence.md` and `integration/final-review.json`. That standalone boundary ended at cumulative drag 18/24 with combined 36/42 unchanged; the later real-entry composition below uses the existing combined ledger. Failed 9/10/11, the pre-GUI build error, the stale-color regression and metadata-only verification failures are retained, not relabeled as passing scenes.

## Real-entry composition

On accepted product base `8903469c8`, original combined runs 38, exact-restored 41 and actual-checkout 42 each pass 16 ordered checks and seven distinct normal process lifetimes. The original 13 checks retain their relative order. Three new checks compose scalar-safe Unicode move, sustained Ctrl-copy, non-mutating preview, cancel-mode/late native Up and exact one-transaction global Undo/Redo with the existing color, source, playback and reload-race workflow. The copied Unicode suffix remains untouched by the subsequent ordinary edit, is written by real Save As and is visible after same-profile restarts.

The entry runner uses fresh Controls/native mappings and directed owned Down/Move/Up messages, validating non-input desktop, HWND/PID/thread, client containment, DPI and the fixed business deadline for each message. Copy carries Ctrl flags across all three native messages. This uses the product's deferred native-release commit path, not the standalone fixture's private owned SDK stream or a claim of stock global-HTTP IO-state equivalence.

Original combined 39 suppresses only drop commit and fails the exact authored Unicode move after valid native release. Run 40 retains valid preview state/allocation but makes marker fill transparent; the actual GPU pixel assertion fails. Both raw CTest 8 results remain expected reds, not passing scenes. Exact source restoration and recompilation return 41 to full green; 42 binds the actual trial-enabled checkout consumer, 38 actual source/header PDB inputs and three runtimes. Fresh full C++ is 3229 passed plus 22 skipped, and the actual trial-main TU/changed observer range passes analysis with no new modernize/performance diagnostics.

Each correct composition retains 36 actual GPU captures. Independent raw-BMP marker columns distinguish absent/present/cleared ink for move, wider copy and cancel, alongside ten complete directed native messages. An image-capable read-only reader supplies actual visual facts; the parent independently checks pixels, native lifetimes and producer/consumer binding. This is rendering evidence, not state-only acceptance. The original 37 fixture-literal failure and all pre-GUI verification/staging failures are preserved.

The original combined budget is now 42/42 with unchanged 360/380/400-second bounds; drag remains 18/24 and is not rerun. Revision-bound commands, counterfactuals, literal/history/save oracles and the actual mixed-checkout context are in [composition test-value evidence](../build-gacui/artifacts/gac-single-document-20261115-remaining/drag-composition-candidate/test-value-evidence.md). Original configuration/tidy databases and unrelated mixed work are preserved.

## Scope limits

Acceptance is bounded to Windows x64 RelWithDebInfo at 120 DPI and an existing selection in the same editable body. No system clipboard, cross-control/window DnD, file drop, autocomplete, full STC parity or stock global-HTTP equivalence is claimed. The representative real-entry composition above does not accept every combined gesture path. Physical input/IME, other platforms, real different-DPI migration and broader UIA/system-theme/device compatibility remain separate acceptance work. The overall single-document plan and EDIT-14 family are not marked fully complete.
