# EDIT-05: text and length sorting

> Evidence availability: some historical artifact paths in this document are no longer present at their original locations. See the [validation artifact index](gacui-validation-artifact-index.md) for the checked paths and archive locations.

## Delivered boundary

The Gac document, command registry and ordinary XML Subtitle menus expose all
four new keys in both scopes:

| Key | Shared command (append `/selected` for selected blocks) | Existing shared comparator |
| --- | --- | --- |
| Text | `grid/sort/text` | `AssFile::CompText` |
| Stripped Text | `grid/sort/text_stripped` | `AssFile::CompTextStripped` |
| Text by Length | `grid/sort/text_length` | `AssFile::CompTextLength` |
| Stripped Text by Length | `grid/sort/text_stripped_length` | `AssFile::CompTextStrippedLength` |

The six existing keys keep their enum positions. Both default XML submenus
contain ten keys; the existing fallback editor menu uses the same bindings.
Labels use the existing gettext messages, including Simplified Chinese.
The mounted default parent remains **Sort selected lines**, while the fallback
parent is **Sort selected blocks**; both have the same source-block semantics.

This is a Gac adapter increment, not a new core API or sorting engine. The
comparators introduced by `390c83c79` and `20d5d290e` and the document history
wrapper introduced by `3e9156999` are reused. No cursor/frame/karaoke splitting,
independent selection history, pinned return anchor or new history schema is
included.

## Shared semantics and ownership

- Raw and stripped text use their existing UTF-8 string lexical comparison,
  not locale collation, case folding or a secondary key. Stripping uses
  `AssDialogue::GetStrippedText`, not a new regex.
- Raw length uses `agi::CharacterCount(..., IGNORE_NONE)`, whose ICU character
  boundaries count grapheme clusters, not UTF-8 bytes or UTF-16 code units.
- Rendered length uses `agi::RenderedTextCharacterCount(..., IGNORE_BLOCKS)`,
  the existing CPS-style contract. Override/comment blocks and drawing payloads
  do not contribute; ASS line breaks contribute no character, and hard spaces
  follow the shared whitespace rules. It is not merely the length of stripped
  text. Grid CPS preference filters do not redefine this sort key.
- `AssFile::Sort` stably sorts actual source events, including comment and
  hidden fold members. Selected-only sorts each contiguous selected source run
  separately, leaving unselected gaps and singleton runs in place. Empty
  selected-only scope is rejected before the shared empty-limit-means-all API.
- `SubtitleDocument::SortLines` retains source IDs, selected and active IDs,
  the active UTF-16 text bookmark and the distinct live Shift anchor. It records
  one order change only when the order changes. Empty/single-row/already-sorted
  inputs and disjoint singleton runs do not create content history.
- Existing `COMMIT_ORDER` fold repair owns the result. A complete ordered group
  can survive, while a group with reordered/scattered members is removed rather
  than silently given new membership. Undo restores its original boundaries and
  collapse state. This is not a new folding implementation.
- History restores its stored source-ID bookmark and the established
  anchor-to-active convention. Live selection updates the current bookmark;
  selection changes alone do not become content Undo entries. Save establishes
  the usual clean checkpoint; identities after reopening are process-local,
  not persisted integer IDs.

## Located and repaired timing-draft regression

The original sort adapter in `3e9156999` refused pending drafts.
`dd245b37ace921bda1bc99cd8afff41833966be3` changed that gate to
`HasUncommittableInput`, allowing valid pending timing while rejecting invalid
timing and incomplete body input. Sorting then called
`RefreshRows` -> `LoadEditor`, which unconditionally reset timing fields and
cleared the draft. Retaining the same active dialogue identity did not prevent
this refresh. Thus a reorder could silently discard unapplied timing.

The focused test first called the direct sort method against the keys-only
build and failed with `Text sort implicitly discarded or applied a valid
pending timing draft`. The repair restores explicit refusal: all ten sort keys,
their command states, menu parents and leaves require no pending timing draft.
Apply/Enter or Discard is an explicit user transition; sorting does neither
implicitly. Live body edits remain live, and incomplete input remains guarded.
No unrelated row-command draft policy was changed.

The native workflow also verifies the existing timing Apply contract: entering
the active range applies both Start and End to every selected source row,
including hidden members. Its timing commit and subsequent sorting occupy
separate Undo/Redo boundaries.

## Repeatable validation entry points

Use the existing configured build without changing its generator or options.
The accepted Gac configuration uses the separate validation tree; full C++
tests use the normal tree:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo --target AegisubGac gacui-document-ops-smoke gacui-media-commands-smoke gacui-editor-smoke --parallel
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo -R '^(gacui_document_ops_smoke|gacui_media_commands_smoke|gacui_editor_smoke|gacui_entry_sorting_http_smoke)$' --output-on-failure
cmake --build build-dir --config RelWithDebInfo --target test-aegisub --parallel
```

The native entry scenario owns an inactive desktop and disposable profile,
with a fixed 600-second worker deadline, 610-second supervisor deadline and
three-second per-request bound. It uses AutomationService/native input and
same-window Controls/native-client geometry, not a second document model or
injected sort results. Its 64-row ASS contains multilingual/grapheme text,
supplementary characters, comments, ties, override tags, drawings, escapes,
malformed braces, two folds, offscreen rows, unrelated extradata, styles,
Script Info and an attachment. Expected complete event permutations are literal
and independent of the production comparators.

The English process exercises all eight real XML leaves, exact stable
permutations, hidden source selection, no-ops, bookmarks, draft refusal,
explicit timing Apply, history and normal Save. A fresh Chinese process reuses
the same profile and saved file, checks clean history and complete persistence,
then continues native selected-block sorting, an explicit singleton timing
preparation, Recombine, direct Change Start, Undo/Redo and Save. The distinct
Recombine start times make survivor identity deterministic without imposing
stable equal-start behavior on the separate shared Recombine algorithm.

## Accepted evidence and retained failures

The source baseline is `989d81f7f`; the atomic EDIT-05 commit owns the source
delta described here. Evidence is retained under
`build-gacui-preferences-validation/artifacts/edit05/`, with native process
artifacts under the adjacent `artifacts/entry-sorting/` directory. Only the key
entry binary, final result and saved ASS have small fingerprint receipts;
there is no whole-tree fingerprint inventory.

| Receipt | Actual result and interpretation |
| --- | --- |
| `baseline.log`, `model-red-build.log`, `full-cpp-build.log` | Sandboxed desktop creation was denied and sandboxed MSBuild worker IPC stalled. Owned build trees were stopped; native-permission reruns are separate receipts, not product passes inferred from these attempts. |
| `baseline-native.xml` | Existing editor and media-command smoke passed before implementation. |
| `model-red-build-native.log` | Test-first compiler failure: all four new sort enum values were absent. |
| `model-draft-red.xml` | A mistaken selector discovered zero tests. It is not regression evidence. |
| `model-draft-red-native.xml`, document-ops artifact `80725a5dce0246708785747eb12f5012` | New comparator/fold checks passed, then the unconditional direct valid-draft sort call exposed the located draft-loss regression. Failure remains retained. |
| `entry-missing-route-baseline.xml`, native artifact `cf593763a8a941c99e9ee371c6d49a17` | First native attempt failed the harness's offscreen assumption: all 22 display rows of the original 24-row fixture fitted the actual viewport. It never established a missing-route product failure. The fixed fixture has 64 source rows. |
| `integrated-tests-first.xml`, native artifact `1b1a36eba25243579002a2bd807cd26d` | Document-ops, media-command and editor smoke passed. Native initial state, draft guards and all four global sorts passed; selected-sort parent lookup then used the fallback caption instead of the mounted XML caption. Actual Controls and PO evidence established the harness correction. |
| `entry-sorting-final.xml`, `native-result-summary.json`, native artifact `ded1c5d0dee746658e110f24e7c50e24` | Third native attempt passed all 17 exact cases and all eight sort routes plus Recombine/direct timing in 146.40 seconds. Two distinct owned processes exited normally with integer code zero. Full saved/reopened source, native editor/grid state, identities, final disk/profile and captures are retained. |
| `full-cpp.xml`, `full-cpp-result.json` | Full `test-aegisub` run exited zero: 2,936 cases, 2,914 passed, 22 explicit skips, zero failures/errors. Skips are not passes. |
| `tidy-exits.json`, `tidy-refreshed-result.json`, `tidy-owned-summary.json` | Separate Ninja/MSVC compile database; five changed C++ TUs and the entry TU parse. The first mount-file analysis used stale generated XML headers; refreshing only the tidy tree's normal workspace-codegen target resolved it. All six final analyses exit zero; added/changed lines have no modernize/performance diagnostics. Existing full-TU/header warnings and the superseded failed analysis remain retained. |

The original three-attempt native budget was not reset or extended. Static
review also corrected the command-inventory producer/consumer schema, exact
PASS-marker order, distinct live anchor, full selected-range timing Apply, and
deterministic Recombine preparation before the final run. No assertion was
weakened, no failing case was removed, and no timeout was increased to obtain
the pass. Independent production review found no actionable issue; independent
test-quality review checked the corrected source-to-oracle chain. Main-agent
image inspection checked the English saved selected-block result and Chinese
continued Recombine/timing/save result against their full-source receipts.

### Requirement evidence

| Requirement | Evidence |
| --- | --- |
| Four keys, both scopes, stable ties, exact unselected gaps and no-op partitions | `DocumentSortUsesStableKeysAndSelectedRunScope`; native `EntrySortingTextAllLinesStableIdentitySelectionHistoryAndNoop`, `EntrySortingStrippedTextAllLinesStableIdentitySelectionHistoryAndNoop`, `EntrySortingRawLengthAllLinesStableIdentitySelectionHistoryAndNoop`, `EntrySortingRenderedLengthAllLinesStableIdentitySelectionHistoryAndNoop` and their four `SelectedBlocks` siblings |
| Hidden source rows, IDs, active/selected/caret and live anchor, fold repair/history | `DocumentTextSortIncludesHiddenSourcesAndPreservesLiveAnchors`; `EntrySortingInitialMultilingualFoldedCompleteAss`; `EntrySortingChineseDefaultXmlMenuContinuesSelectedBlockSort` |
| Real native menus and draft/loading guards | `DocumentRowsMenuRoutesCommandsAndPreservesDraftGuards`; `DocumentTextSortRefusesValidTimingDraftWithoutImplicitApplyOrDiscard`; `EntrySortingValidAndInvalidDraftsDisableAllEightRoutesWithoutMutation` |
| Explicit draft Apply and distinct timing/sort Undo/Redo | `EntrySortingExplicitTimingCommitAndSortHaveSeparateUndoBoundaries` |
| Complete ASS Save checkpoint and same-profile Chinese restart | `EntrySortingNormalSaveAndUndoRedoRespectCompleteAssCheckpoint`; `EntrySortingChineseSameProfileRestartReopensCompleteSourceWithCleanHistory` |
| Continued sorted document through Recombine, timing, history and final Save | `EntrySortingAfterRestartContinuesRecombineWithSurvivorIdentityAndHistory`; `EntrySortingAfterRecombineContinuesNativeDirectTimingAndHistory`; `EntrySortingCombinedContinuationNormalSaveAndBothNormalExits` |

## Explicit limits

Accepted configuration is Windows x64 / RelWithDebInfo / 125% scaling, English
and Simplified Chinese UI with multilingual source content. Other platforms,
scales, locales, real OS IME, physical hover behavior, external clipboard,
media decoder/device output and exhaustive audio-gesture draft variants were
not executed by this batch. The sort guard covers the shared timing-draft
owner, but this is not a claim of exhaustive input-device acceptance.
There is no unidentified product failure in the exercised EDIT-05 scenarios;
the retained harness/environment failures above are not silently converted
into passes. Existing unrelated stability investigations remain separate.
