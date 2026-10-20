# Gac core structural row editing

## Scope and ownership

This batch starts from `1ef4b9d43` and implements EDIT-03, the four Join modes
within EDIT-06, and EDIT-07 from the [migration ledger](gacui-migration-ledger.md).
The separate preparatory regression-test correction is `327ea5f4b`.
The retained acceptance manifest identifies the final atomic implementation
commit and the actual binaries; no earlier worktree acceptance is substituted.

**Implemented and accepted for the bounded Windows x64 / RelWithDebInfo / 125%
workflow on 2026-10-20.** `entry-fourth.xml` records all 15 ordered cases passing
in **75.83 seconds**, with explicit empty failures and normal exits **84292 / 0**
and **20968 / 0**. The complete raw run is
`build-gacui-preferences-validation/artifacts/entry-structural-editing/gacui-entry-persistence-89520c30c9c7491a822fe13fc0d3d060-profile Ω space`.
The first three failed attempts remain retained below.

The completed affected regression selection is an **aggregate of 12 distinct
CTests, not one 12/12 execution**: two current model/editor passes, eight passes
in the original nine-test related selection, the separately corrected workspace
pass, and the new real-entry structural workflow. Only the workspace test source
changed after those eight product-regression passes; product binaries stayed
unchanged. Complete C++ and static-analysis evidence is separate.

The document remains the owner of source rows, dialogue identities, selection,
history and `AssFile::Folding`. No second row model, history stack, fold codec,
Unicode tokenizer or Join algorithm is introduced. Default UI construction stays
in the workspace XML, with the existing menu/command binding owner.

| Shared command | Default entry | Contract |
| --- | --- | --- |
| `edit/line/join/concatenate` | Subtitle > Join Lines > Concatenate | At least two source rows; shared space-concatenation policy. |
| `edit/line/join/with_line_breaks` | Subtitle > Join Lines > With `\N` | At least two source rows; literal ASS `\N`, not a physical newline. |
| `edit/line/join/keep_first` | Subtitle > Join Lines > Keep First | At least two source rows; retain the first selected source text. |
| `edit/line/join/as_karaoke` | Subtitle > Join Lines > As Karaoke | At least two source rows; shared karaoke-duration/gap policy. |
| `grid/swap` | Subtitle > Swap Lines | Exactly two selected source rows, including noncontiguous selections. |
| `subtitle/select/all` | Subtitle > Select All; native grid Ctrl-A | Every source row, including hidden and offscreen members. |
| `edit/line/split/by_whitespace` | Subtitle > Split lines by whitespace | Nonempty source selection; shared Unicode whitespace semantics. |

Join/Swap/Split have no new default chord. All seven commands can use the
existing configurable command machinery; grid-only shortcut routing preserves
native text-field Ctrl-A. Explicit menu/Commands Bar intent remains distinct
from a text-editing shortcut. Captions and activity messages use existing
localization boundaries.

## Data, selection and transaction contracts

- **Join:** selected rows are processed in source order. The first keeps its ID,
  Start, comment/layer/style/actor/margins/effect and unrelated extradata. End is
  the selected maximum; an earlier Start on another selected row does not move
  the first Start. Other selected rows are removed. The first becomes the only
  selected/active row and its body caret resets. Removed-row ownership survives
  synchronous commit observers through the existing deletion result.
- **Swap:** the shared reorder helper moves the exact two source identities.
  Active/selected IDs and the live Shift-anchor identity are remapped, rather
  than retaining obsolete row numbers. The text bookmark follows the active ID.
- **Split:** fewer than two nonempty tokens leaves that source unchanged,
  including all-whitespace, padded single-token and literal ASS-escape input.
  Each changed original retains its ID and first token; fresh fragments copy
  timing, metadata and unrelated extradata but not fold markers. Original
  selected rows remain selected and new fragments join the selection. The
  original active ID remains active; its caret resets only when its body splits.
  A non-split active body keeps its text bookmark.
- **Select All:** uses the full source range, not realized or displayed rows.
  It retains active ID, live anchor, body caret, valid staged timing and fold
  state. A changed selection increments observation revision, not committed
  revision, dirty state or content history. Repeated Select All is a no-op.
- Content edits use one normal history transaction and the existing commit-time
  fold repair. Undo/Redo restore complete source identities, content and fold
  markers. The existing history-bookmark anchor fallback is still active-row
  based; this is not independent selection history or wx's pinned return anchor.
- Structural editor refresh retains its existing staged-timing policy; it does
  not silently invent an implicit Apply. The native workflow explicitly presses
  Enter to commit a valid timing draft before Join and checks two separate
  Undo/Redo boundaries. Select All does not reload the same-active editor.

Normal Save preserves the saved checkpoint. Undo away from it is dirty and Redo
back is clean without rewriting the file. Fresh-process reopen checks complete
persisted ASS and fresh unique loaded identities; it does **not** claim that
process-local dialogue IDs are serialized into the subtitle file.

## Reproducible validation

The real-entry CTest is `gacui_entry_structural_editing_http_smoke`. It uses the
ordinary `AegisubGac` entry with opt-in observation/AutomationService, an isolated
inactive desktop, default Subtitle menus and native control input. No new
custom command bindings, direct document mutation service or alternate loader
supplies the tested operations.

The final fixture has 64 complete multilingual events, comments, distinct
timing/metadata, two fold groups, unrelated extradata and a graphics payload.
Expected permutations, Join bodies, timing, tokens, fold boundaries, ID lineage
and selected source sets are independently specified. The native End editor
and realized Start/End cells are compared with the ASS timing oracle too.
The 64-row fixture is reader-stable at ASCII line boundaries and retains actual
Unicode-whitespace-only content.

The predeclared budget is four retained attempts, at most two application
launches per attempt, with a non-resetting 600-second worker deadline,
610-second supervisor and 625-second CTest timeout. Individual observation
waits do not extend the scenario deadline. No failure or earlier attempt is
removed from the evidence inventory.

Run from the repository root against an already configured observation-enabled
RelWithDebInfo build:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo --target AegisubGac --parallel
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo -R '^gacui_entry_structural_editing_http_smoke$' --output-on-failure
```

Or give the runner an explicit artifact root:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/AegisubGac.exe `
  -ArtifactsRoot build-gacui/artifacts/structural-entry-reproduction `
  -Port 9012 -StructuralWorkflow
```

Do not overwrite another build's options to enable observation. The ordinary
observation-disabled `build-gacui` application is built separately.

### Exact native workflow cases

1. `EntryStructuralInitialMultilingualFoldedSourceAndCompleteAss`
2. `EntryStructuralDefaultSelectAllIncludesHiddenAndOffscreenRowsButPreservesTextInput`
3. `EntryStructuralSwapAndJoinArityGuardsUseRealSelection`
4. `EntryStructuralNoncontiguousSwapPreservesIdsMetadataFoldingAndUndoRedo`
5. `EntryStructuralJoinConcatenatePreservesFirstMetadataAndHistory`
6. `EntryStructuralJoinAssLineBreaksPreservesFirstMetadataAndHistory`
7. `EntryStructuralJoinKeepFirstPreservesFirstMetadataAndHistory`
8. `EntryStructuralJoinKaraokePreservesFirstMetadataAndHistory`
9. `EntryStructuralHiddenSourceRangeJoinRepairsFoldBoundariesAndUndoRestoresThem`
10. `EntryStructuralUnicodeWhitespaceSplitPreservesTimingMetadataIdsAndFoldProjection`
11. `EntryStructuralWhitespaceOnlyAndSingletonSplitCreateNoHistory`
12. `EntryStructuralPendingTimingCommitAndJoinHaveDistinctUndoRedoBoundaries`
13. `EntryStructuralCombinedNormalSaveRetainsCompleteAssAndSavedCheckpoint`
14. `EntryStructuralFreshProcessReopensSavedFoldsMetadataAndCleanHistory`
15. `EntryStructuralReopenedUnicodeEditUndoRedoNormalSaveAndBothNormalExits`

Focused model cases are `DocumentJoinModesRetainFirstIdentityFieldsAndSharedHistory`,
`DocumentSwapMovesTwoSourceIdsAndRestoresFoldedHistory`,
`DocumentSelectAllIncludesHiddenSourcesWithoutContentHistory` and
`DocumentWhitespaceSplitPreservesUnicodeMetadataIdsAndFolding`.
`EditorStructuralCommandsRespectSelectionDraftAndTextInput` covers real editor
routes, cardinality guards, native text/grid Ctrl-A and the existing direct
structural draft behavior. These cases were written before their corresponding
production implementations; only proven oracle corrections followed.

## Retained evidence and failure classification

Raw receipts are retained under
`build-gacui/artifacts/structural-editing-20261020`. CTest output indexes the
unique application/fixture directories in the validation build's artifact tree.
`acceptance.json` binds the delivered commits, actual configuration, key binary
and result fingerprints, report inventory and remaining coverage limits.

| Receipt | Actual result and interpretation |
| --- | --- |
| `baseline.xml` / `baseline.log` | Both original smokes failed before execution because sandbox `CreateDesktop` was denied. Not a product baseline. |
| `baseline-native.xml` / `baseline-native.log` | Original editor passed. Original document executable emitted 14 passing cases but lacked the already registered folded-grid case: stale binary/report mismatch, not new feature acceptance. |
| `editor-red.xml`, `document-red-build.log`, `*-red-test.patch` | Test-first missing-command runtime failure and missing-API compile failure, before implementation. The stalled sandbox build was terminated as its own recorded build-process failure. |
| `model-editor-first.xml`, `whitespace-oracle-evidence.json` | New Join, Swap and Select All cases passed; whitespace case failed because its expected untouched text preceded the existing ASS reader's ASCII boundary trim. Untouched rows now compare complete post-load/pre-edit snapshots; split tokens remain independent literals. No product trimming policy was changed. |
| `model-editor-corrected.xml` | Both current document/editor CTests pass. |
| `entry-first.xml` / `entry-first-directory.txt` | Failed before any named case: 24 source / 22 display / 22 visible rows all fit the viewport. Fixture expanded to 64; offscreen assertion retained. |
| `entry-second.xml` / `entry-second-directory.txt` | Failed before any named case: new script used the wrong observation-map property. Corrected to the existing published command-state field; replay against the actual 64-source / 62-display / 36-visible observation passes. |
| `entry-third.xml` / `entry-third-directory.txt` | First five exact cases passed; next Join submenu hover did not open. Reused native popup retained its graphics host's previous hover chain. This is the input-transport boundary described below, not a failed Join mutation or a proven physical OS-hover defect. |
| `entry-fourth.xml` / `entry-fourth-directory.txt` | All 15 exact ordered cases and seven default command routes pass in 75.83 seconds. Both distinct owned processes exit normally with code 0. Complete 64-row input, 66-row combined saved/reopened result, continued Unicode editing and final normal Save are verified; source/report/capture/disk receipts remain in the indexed raw directory. |
| `related-regressions.xml`, `workspace-event-investigation.json` | Eight of nine selected regressions passed; workspace failed after 25 named passes. `a69b80fc5` correctly rejected an event already marked handled; the old test reused that event for a second click. `327ea5f4b` creates a fresh event without weakening the guard or frame assertion. |
| `workspace-corrected.xml` | Corrected workspace regression passes, including its later three isolated toolbar UIA observations. |
| `full-cpp.xml`, `full-cpp-result.json` | `test-aegisub` exits 0: 2,926 tests, 2,904 passed, 22 explicit environment/renderer skips, no failures. Skips are not passes. The Gac-disabled unit-build source projection is unchanged by later Gac-only/test-oracle corrections. |
| `tidy-final-summary.json`, `workspace-tidy-summary.json` | Six changed C++ TUs plus the entry observation context parse successfully. Corrected added lines have no `modernize-*` or `performance-*` diagnostics. Existing/full-TU diagnostics and nonblocking added-line readability/designated-initializer findings remain recorded. |

The related selection's eight passes are media workflow, hotkeys, Paste Over,
clipboard, visual-edit document, grid, and the previous real-entry grid and
folding workflows. The failed workspace run is not counted as a pass; its
separate corrected report supplies the ninth current regression result.
Independent production review found no actionable P1/P2 finding. Independent
test-gap/assertion-quality review identified and verified the oracle corrections
recorded above; the remaining denial-matrix limits are not silently promoted
to tested coverage.

### Native popup input transport

The third run's successful and failed Join-parent requests used the same
native popup/window and the same verified center. The failed run's 23 later
Controls responses contained the parent only, not duplicate submenu captions.
`GuiMenuButton::OnMouseEnter` opens the cascade; `GuiGraphicsHost::MouseMoving`
only emits enter for a changed composition chain. AutomationService IO does
not reproduce a physical cross-window MouseLeaved transition for that reused
host. The parent was already highlighted before the second hover request.

The scenario now performs one explicit, deterministic semantic pointer gesture:
hover the verified same-popup Select All leaf **without clicking**, verify
complete document/selection/history non-mutation, then hover the verified Join
parent. Both target receipts must identify the same native popup, process,
client allocation and DPI. There is no arbitrary coordinate shift, tolerance,
fallback retry or extended timeout. The original strict four-mode submenu
wait remains. Raw transit/capture/Controls receipts and negative offline
identity/document-guard checks are retained. This adapts the test input
transport; it does not patch the SDK or certify physical OS hover behavior.

## Parallel worktree boundaries

This batch's row operations share document/editor/history/folding files and
one composition workflow. It used parallel file ownership and independent
reviews, not competing feature worktrees over those same files. Builds and
native desktop use have explicit owners.

The follow-up TOOL-02/TOOL-09 batch used two independent worktrees based on
this integration point, `b56552069`:

- **TOOL-02 replacement-report aggregation:** own the search-results data/UI
  files and existing shared per-subtitle-line report consumer; no second
  replacement engine.
- **TOOL-09 font-usage inventory frontend:** own new dialog/resources and the
  already imported inventory/watch engine consumer; no second font scanner.

One integrator owned shared `editor_window`, workspace XML and CMake wiring;
GUI acceptance was serialized. The [real-entry tools composition](gacui-tools-workflow.md)
records the shared-session Save/watcher/history boundaries and same-profile
two-process restart instead of substituting separate feature passes.
EDIT-05 text/length sorting and FILE-02 input
adoption touch the same document/editor boundaries and should not overlap this
structural-editing implementation in separate worktrees.

## Explicit limits

Acceptance is Windows x64 / RelWithDebInfo / 125% scaling / English UI with
multilingual subtitle content, using AutomationService/native controls on an
isolated desktop. Other DPI/platforms, real IME, physical OS-hover and native
cross-application clipboard are not signed off. Invalid native timing and all
seven availability guards are covered; the exhaustive new direct-method,
loading and blocked-owner matrix is not.

Recombine, direct adjoin/continuous timing and lead-both now have the separate
[combined native acceptance](gacui-recombine-timing-workflow.md); they are not
retroactively covered by this older scene. Cursor/frame/karaoke
splits, independent selection history and new sort keys remain separate gaps.
Normal Save/reopen here does not close the retained Save As/HTTP-stall or
Win32 1175 investigations. No dedicated exhausted diagnostic budget was reused.
