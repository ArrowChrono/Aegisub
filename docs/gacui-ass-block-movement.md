# Ordinary ASS block movement (EDIT-12)

## User-facing contract

The Edit menu's text-editing group contains **Move ASS Block Left** and
**Move ASS Block Right**. Their stable command identities are
`gacui/edit/block/left` and `gacui/edit/block/right`. Both appear, with localized
names and descriptions, in the existing Preferences Hotkeys catalog. There is
no parallel settings store. The ordinary ASS body also handles **Alt+Left/Right**
as built-in block navigation, before the host opens its Alt menu. Users may
assign additional conflict-free chords through the existing Apply/OK/Cancel
transaction.

A deliberate menu invocation uses the current ordinary ASS body viewer's
retained caret/selection even while the menu owns focus. A configured shortcut
requires actual body focus; it cannot repurpose a metadata/timing input, grid,
another document viewer or a modal/popup input as a body-edit request. Existing
loading, activation, editing and blocking-interaction gates remain authoritative.

The built-in gesture requires Alt alone and actual body focus; Ctrl+Alt
(including AltGr), Shift+Alt, other viewers, metadata and timing fields do not
borrow the body caret. Existing Grid/Video Alt-arrow commands are unchanged.
The command uses the same source, selection and global-history transaction as
the Edit menu. Text dragging, autocomplete, character markers, swatches and
full STC parity are separate capabilities.
EDIT-12 remains partial beyond this sub-capability; EDIT-13 and EDIT-14 are not
closed. [GAC-EDITOR-MARKER-001](gacui-sdk-known-issues.md#gac-editor-marker-001-current-line-character-markers-shelved)
remains explicitly shelved, without SDK/vendor or build-local interface changes.

## Shared semantics and ownership

The consumer tokenizes the current complete active source for each operation
and calls `subtitle_edit_ops::MoveBlockAtPosition`; it does not reuse syntax
paint tokens or reproduce the parser. Movable units are complete override or
comment `{...}` blocks and individual literal `\N`, `\n` and `\h` escapes.
Adjacent blocks exchange as wholes; adjacent ordinary text is crossed using the
shared Unicode-codepoint and backslash-run rules. This is not a grapheme-cluster
promise. Inclusive block edges, forward bias at a common boundary, individual
escapes and the escaped-brace lexer dead-end retain their shared meaning.

The helper's ranges and delta are UTF-8 bytes. Body selection capture converts
native WString positions into fixed UTF-16 document bookmarks, then the existing
offset helpers convert those bookmarks into bytes. When anchor and caret are
both inside the moved block, both follow the delta and preserve selection
direction; otherwise the selection collapses to the moved caret. New bookmarks
are calculated against the complete replacement string, not the old text.

A successful content move is computed once from the active body and sent once
through ordinary `SubtitleDocument::UpdateText`: **selected plus active**, even
when active lies outside Ctrl-selection. Differently worded selected rows receive
the same new body; unselected, non-active rows do not change. This is deliberately
not the active-only spelling/thesaurus replacement contract.

`EndTextEdit` brackets the operation so preceding input, the block move and later
input have separate subtitle-global history transactions. Reloading only the
body and grid projection avoids applying or discarding pending timing/metadata
fields. Existing Undo/Redo reload semantics are not expanded into a new draft
history system. Source/revision-bound syntax and assistance use their existing
invalidation lifecycle; no viewer-local content history is introduced.

Unhandled moves and byte-identical exchanges bypass `UpdateText`, so they cannot
create a content history entry or broadcast the active body's unchanged text to
different selected rows. A byte-identical exchange may still move the valid
bookmark; a selection revision is not a content edit. Accepted moves focus the
body and ensure the resulting caret is visible.

Implementation: [editor consumer](../src/ui/gacui/editor_window.cpp),
[XML menu](../src/ui/gacui/resources/workspace.xml),
[shared move contract](../src/subtitle_edit_ops.cpp),
[document transactions](../src/ui/gacui/subtitle_document.cpp).

## Validation status

### Built-in Alt navigation follow-up (2026-11-17)

On GacUI 1.5.2.0, the native ASS semantics fixture first failed on the missing
Alt+Left move, then passed the new Alt-arrow case and its four existing cases.
The new case checks Unicode movement, reverse selection, timing-draft retention,
two separate global Undo steps and isolation from another focused viewer. The
supervisor initially rejected the added PASS record because its expected
inventory was not updated; the corrected inventory was checked against the
complete recorded result. Physical-keyboard input and the reported user-specific
double-click failure remain unverified; the existing double-click matrix passed.

### Original menu and configurable-shortcut acceptance

This sub-capability is implemented and accepted in the bounded Windows workflow
below. The baseline was `3632f8aa19`; the separately authorized marker
shelving record was committed as `1367bb457` before this feature work. The six
original dirty files remain outside this change. Historical thesaurus/marker
results and unused budgets are not evidence or authorization for this batch.

### Current build and test evidence

- Windows x64 RelWithDebInfo, existing `build-dir` and
  `build-gacui-preferences-validation` configurations retained.
- Fresh `gtest-run` build; direct `subtitle_edit_ops` run **58/58**, including all
  **9 `nudge_*` cases**. The earlier baseline-only nudge run was also 9/9.
- Fresh complete C++ XML: **2,993 = 2,971 passed + 22 skipped**, zero failures or
  errors. Seventeen skips require unavailable xy-VSFilter, three require the
  unavailable AviSynth runtime, and the remaining two are the existing
  Skia-backend drawing and native-library environment skips. Complete XML, not
  truncated console output, is the count authority.
- `AegisubGac` built with the real XML menu and read-only observers. The two
  changed production `.cpp` files completed independent `build-tidy` analysis;
  zero new modernize/performance diagnostics were found on the changed code.
  Existing diagnostics were retained rather than suppressed.
- The first unit launch was rejected at `CreateDesktop` before starting the
  executable. Authorized private-desktop execution then succeeded. Two initial
  build attempts ended with exit 1 without a compiler diagnostic; their logs and
  receipts remain retained. Subsequent builds passed without a product-source
  repair; the earlier build-exit mechanism is not established by those logs.

Receipts and source/binary identities:
`artifacts/gac-block-move-20261025/validation-summary.json` and
`baseline-and-budget.json` in that directory.

### Retained directed failures

| Entry | Actual result and owning cause | Correction boundary |
| --- | --- | --- |
| A1 | Failed before the first move: broad caption lookup found both the main Edit menu and the style-row Edit button. No checkpoint completed. | New scenario now selects the actual MenuBar/MenuBarButton owner with fresh ancestor/native-client containment. No product change. |
| A2 | All 20 literal cases and the selected-plus-active/draft/discrete-history checkpoint passed; then broad Preferences `Command` label lookup confused the list-column header with the edit form. | New scenario resolves the real form Label/SinglelineTextBox outside ListView, retaining exact values and geometry checks. No product change. |
| A3 | Repeated those two checkpoints, accepted real Hotkeys Apply/Cancel/OK and reached media checks. Grid Alt arrows actually drew `0→10→0`. Video assertion timed out because the scenario had focused the seek tracker, not the Video display. All 68 post-key fresh snapshots retained frame 0, source 1 and the unchanged body/bookmark. | Keep this as a seek-context negative check, then use real display input and independently observe exact display focus and `Video` context before the unchanged positive frame assertion. No SDK or product routing change. |

The A3 distinction is the established contract of
`WorkspaceMediaCommands::KeyboardContext` (from `bd8fb264ce`) and
`VideoWindow::ToggleSeekFocus` (from `15ac506b71`), not a regression introduced by
block movement. Current Alt-host navigation is also preserved: Help opens via
Alt+H, Right is consumed while that host is active, and Escape exits. Do not
describe that as Help-to-File arrow traversal or default body Alt-arrow parity.

After A3 exhausted the original three directed slots, the user explicitly
authorized at most **A4/A5**. This is a cumulative maximum of five directed
entries, not a reset. The original two composition slots remain separate. All
stages keep the original 300-second worker, 310-second supervisor and 325-second
CTest deadlines. Extra native input, native diagnostics and CDB remain zero.

### Accepted A4 and same-session I1

Both used the same final Windows x64 RelWithDebInfo application binary at
120 DPI on an isolated non-input desktop, through AutomationService/HTTP and
only the existing owned file-dialog/close handling. No physical keyboard,
global input, input-desktop switch, real clipboard or Apps-key exception was
used. Word menus used the supported Shift+F10 route.

| Requirement | Exact evidence checkpoint |
| --- | --- |
| Real Edit menu; Chinese/non-BMP/ASCII, override parameters, comments, adjacent blocks, each escape, backslash runs, forward/reverse/cross-block selections, edge bias and no-op cases | A4 `EntryBlockMoveMenuUnicodeSelectionAndLiteralBoundaryMatrix`: 20 distinct literal cases; I1 `EntryBlockMoveRepresentativeMenuUnicodeSequence`: two consecutive representative moves, not another claim of all 20 cases |
| Differing selected bodies, active outside selection, hidden/folded rows, same-byte/unhandled no broadcast, exact typing/move/typing Undo/Redo and preserved legal/invalid drafts | `EntryBlockMoveSelectedActiveHiddenRowsAndDiscreteDraftHistory` in A4 and I1 |
| Actual Preferences Apply/Cancel/OK, complete accepted hotkey map, body-only scope including foreign original viewer/metadata/timing/grid/modals/popups, unchanged modifier and Alt-host behavior | `EntryBlockMovePreferencesApplyCancelOkAndFocusBoundaries`; original Grid and actual Video-display Alt arrows each draw `0→10→0`; seek-tracker focus is a separate negative case |
| One live document/window/profile session: menu move → keyboard move → calltip parameter edit → actual spelling and thesaurus candidate applications → toolbar off/on → draft/history → Save/Close | I1 `EntryBlockMoveCalltipSpellingThesaurusToolbarDraftHistoryComposition`; the same live owner/source remains bound throughout the combined editing segment |
| Long soft-wrapped text, resize/scroll-to-caret containment, exact Save, row change and file rebind retire old word targets | `EntryBlockMoveLongWrapResizeRebindAndSave` |
| Same-profile restart without reseeding, accepted hotkeys still move text, complete configuration and saved-file oracle, mapped current-process normal exit | `EntryBlockMoveSameProfileRestartUsesAcceptedBindingAndNormalClose` |

A4 passed all five stages in **102,700 ms** of worker time with two normal
process exits. I1 passed all six stages in **81,020 ms**, also with two normal
exits. The complete saved files are independently byte-equal to their literal
oracles (A4: 2,318 bytes at each save; I1: 2,329 bytes at each save), and all four
full ASS Save-state comparisons report zero unexpected changes. The Gac staged
writer's no-generator-header, BOM/line-ending, attachment spacing, group order,
extradata and disabled Save UI State rules are explicit parts of the oracle;
they are separate from the expected body edits. The original input is unchanged.

The final persisted Hotkeys map is the complete 173-entry seed plus the two
accepted `Default` bindings, not a partial lookup. `Ctrl+Shift+F8/F9` are this
isolated test profile's chosen examples, **not shipped defaults**. Cancel left
the previously accepted map unchanged; the same right binding was added only
by the later OK transaction. Normal close/restart preserves the whole accepted
options map. The source and binary snapshots are in `A4.json`/`I1.json` and their
referenced run directories; close receipts bind each actual Controls window to
its HWND/PID and exit 0 rather than merely acknowledging a posted close message.

Independent review checked production offsets, ownership, history/drafts and
focus gates, then the actual A4/I1 traces, complete hotkey map, raw saved bytes,
same-owner combined sequence and close receipts. No blocking finding remains.
Final usage is **4/5 directed and 1/2 composition**; A5 and I2 were not run.
The three directed failures remain retained and are not erased by these passes.

### Scope limits and recovery

This is Windows x64 RelWithDebInfo/120-DPI evidence, not Linux/macOS, other DPI,
wx runtime, physical keyboard, IME or clipboard acceptance. Loading/no-active/
read-only command gates retain their source-reviewed contracts but were not
separately forced in the GUI. The original viewer was dynamically tested as a
foreign focus; that is not an exhaustive inventory of every document viewer.
The known escaped-brace dead-end is preserved, not repaired. Direct text/Save
events while a protected word popup remains open are not claimed: the natural
body/File interaction retires it before those operations.

Keep `artifacts/gac-block-move-20261025` and the A1–A4/I1 run directories referenced
by its receipts. They contain the baseline/budget, per-attempt source snapshots,
key binary/result fingerprints, full XML, tidy/build logs, all failed requests,
literal expected/actual ASS copies and normal-close receipts. No hot build,
shared vendor, shelved-marker archive or checkout was removed; there was no
push, new worktree or merge of the Gac branch into exp. This is source/binary-bound
pre-commit acceptance, not a claim of a post-commit GUI rerun.
