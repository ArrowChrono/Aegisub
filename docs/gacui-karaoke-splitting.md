# EDIT-08: karaoke line splitting

## Shared policy, owning transactions

`edit/line/split/by_karaoke` is mounted in the localized Subtitle menu after
Recombine and before Swap, matching the reference grouping. It does not need
video. Loading, external command ownership, missing active/selection and pending
metadata/timing/incomplete text block execution without applying or discarding
input. Availability does not parse the selected text: an enabled command may
correctly produce no change.

wx and Gac share `subtitle_editor_ops::CreateKaraokeSplitLines`. The helper
uses the existing `AssKaraoke` defaults: normalization enabled, automatic
whitespace splitting disabled. Fewer than two parsed syllables returns no
replacements. Otherwise, each unlinked owned clone retains source metadata and
unrelated extradata, receives a fresh dialogue ID, loses copied fold markers,
and takes its time and `GetText(false)` from the existing parser. No second
karaoke parser or guessed tag slicing is introduced.

The existing parser accepts `\k`, `\K`, `\kf`, `\ko` and `\kt`. Normalization
extends the last syllable to the line end, truncates overruns and retains
zero-duration/empty syllables where the parser actually emits them. Explicit
`\kt` offsets may produce gaps and backward overlap; they are not forced into
contiguous time. Non-karaoke overrides, comments, drawings and UTF-8 offsets
are reconstructed by the existing syllable policy.

The shared helper only prepares; event-list insertion/removal and history stay
in the owning frontend. wx keeps its existing ADDREM/FULL commit, retained
removed-source lifetime, generated-only selection and pointer-set active
fallback. Its pointer ordering is not a promise of document-first selection.
Gac deliberately follows its source-ordered transaction contract: it replaces
only splittable sources, retains skipped source IDs, selects all and only the
generated rows, and makes the first generated row active/anchor with a zero
text bookmark. Removed sources remain owned through synchronous commit and
active callbacks.

Gac prepares all replacements and reserves capacity before mutation, then
publishes one ADDREM/FULL history entry. A no-op retains source, bookmarks,
history and font-preview ownership. When a real split consumes a source with
an outstanding rendered font preview, preparation uses its pristine text and
retires that transient preview before the permanent history transaction; font
preview tags do not become karaoke output. The direct document tests exercise
this boundary even though the editor normally blocks commands owned by the
child interaction.

Replacing a fold boundary strips the generated markers and lets the existing
fold model repair the source structure; complete source-fold replacement does
not copy a fold. Surviving groups retain persisted IDs/collapse flags. Revealing
a newly active interior row is **temporary effective expansion**, not rewriting
the persisted `collapsed` marker. Save/restart and Undo/Redo must distinguish
those two states.

## Verification contract

The native scenario is
`tests/smoke/gacui_entry_karaoke_split_http_scenario.ps1`, registered as
`gacui_entry_karaoke_split_http_smoke`. One initial attempt has immutable
600-second worker, 610-second supervisor and 625-second CTest deadlines. A
failed attempt is retained and diagnosed; unchanged retries cannot obtain
acceptance.

Its 64-event multilingual source includes comments, hidden/offscreen rows,
collapsed/expanded groups, unrelated extradata, complete styles/Script Info
and an attachment. Seven literal parser/selection partitions compare exact
complete ASS and survivor/generated IDs, not just row counts. The native caret
oracle receives independent **canonical text**, never serialized extradata
references such as `{=0}`. Pending fields and no-op behavior precede real
replacements. Two replacements then remain in one document through normal
Save and checkpoint history, followed by a clean same-profile Chinese process,
continued localized replacement, no-op re-splitting and another normal Save.

The supervisor requires the exact ordered 18-case inventory, the one command
route, an explicit empty failure array and two distinct typed normal-zero
exits. This is stage acceptance, not a substitute for final eight-route
EDIT-08 composition.

| Requirement | Evidence |
| --- | --- |
| No/one tags, plain multiword and collapsed zero-empty no-op | `subtitle_editor_ops.karaoke_split_noops_without_two_syllables_or_automatic_space_splitting`; `EntryKaraokeSplitNoTagsSinglePlainMultiwordAndZeroEmptyCreateNoHistory` |
| Shared normalized tags, fresh ownership, metadata and marker stripping | `subtitle_editor_ops.karaoke_split_prepares_normalized_fresh_clones_and_strips_only_fold_markers`; `EntryKaraokeSplitKUpperKKfKoNormalizeTailAndPreserveForeignMetadata` |
| Explicit gaps/overlap, end truncation, zero/empty syllables, overrides/drawings/UTF-8 | `subtitle_editor_ops.karaoke_split_preserves_explicit_kt_gaps_and_overlaps`; `subtitle_editor_ops.karaoke_split_truncates_past_end_and_preserves_zero_duration_and_empty_syllables`; `subtitle_editor_ops.karaoke_split_preserves_override_comment_drawing_and_utf8_positions` |
| Missing/empty selections, no-op history/preview ownership | `DocumentKaraokeSplitRejectsMissingAndUnsplittableSourcesWithoutHistory` |
| Hidden/mixed source replacement, IDs, fields, folds, selection, save/history | `DocumentKaraokeSplitReplacesMixedHiddenSourcesPreservingFieldsFoldsAndHistory`; `DocumentKaraokeSplitRemovesReplacedFoldBoundariesWithoutCopyingMarkers` |
| Pristine font-preview composition | `DocumentKaraokeSplitRetiresRenderedPreviewWithoutPersistingTransientTags` |
| No-video dispatch, native controls/bookmarks and pending-input refusal | `EditorKaraokeSplitReplacesSelectedSourcesAndRestoresNativeHistory`; `EditorKaraokeSplitGuardsDraftsAndKeepsNoOpHistory` |
| Native full/partial fold replacement and selected interior preservation | `EntryKaraokeSplitHiddenFullFoldMixedSelectionStripsBoundariesAndSkipsNoops`; `EntryKaraokeSplitPartialExpandedFoldBoundaryReplacementRepairsRemainingMarker`; `EntryKaraokeSplitMixedNoncontiguousSelectionPreservesExpandedInteriorAndSelectsOnlyGenerated` |
| Same-session replacement, normal Save and separate explicit timing history | `EntryKaraokeSplitExplicitTimingAndReplacementHaveSeparateUndoRedo`; `EntryKaraokeSplitSameSessionSecondReplacementRetainsPriorGeneratedIdentities`; `EntryKaraokeSplitNormalSaveAndHistoryPreserveCombinedCompleteAssCheckpoint` |
| Chinese restart/continued replacement/no-op/final Save and normal exits | `EntryKaraokeSplitChineseRestartReopensCompleteSourceWithCleanHistory`; `EntryKaraokeSplitChineseMenuContinuesCommentCropAndUndoRedo`; `EntryKaraokeSplitAlreadyGeneratedFragmentsCreateNoAdditionalHistory`; `EntryKaraokeSplitCombinedContinuationNormalSaveAndBothNormalExits` |

## Execution record

The executed matrix is Windows x64 / RelWithDebInfo at 120 DPI (125%). The
following are executed receipts, not counts inferred from truncated wrapper
stdout:

| Gate | Recorded result | Receipt |
| --- | --- | --- |
| First and final complete C++ suite | Each run: 2,947 tests, 2,925 passed, 22 skipped, zero failures | `build-gacui/artifacts/edit08-completion/karaoke-full-cpp-first.log`; `karaoke-full-cpp-final.log` in the same directory |
| Document smoke | 40 exact named cases, `STATUS passed` | `build-gacui-preferences-validation/artifacts/gacui-document-ops-ecac17ca7679497480cc8c41fa107d1a/document-ops-result.txt` |
| Editor smoke | 44 exact named cases, `STATUS passed` | `build-gacui-preferences-validation/artifacts/gacui-editor-1f147e7b28204a18b2095a31560f3b45/editor-result.txt`; `build-gacui/artifacts/edit08-completion/karaoke-editor-final.log` |
| Media-command smoke | 15 exact named cases, `STATUS passed` | `build-gacui-preferences-validation/artifacts/gacui-media-commands-97e4b586b56f451580b0fa2ca8ac7f9d/media-commands-result.txt` |
| Workspace smoke | 52 exact named cases, `STATUS passed` | `build-gacui-preferences-validation/artifacts/gacui-workspace-dee9aeaf7d574fa09b6fdab859fbd700/workspace-result.txt` |
| Instrumentation-disabled Gac target | `AegisubGac` built successfully in the ordinary `build-gacui` tree | `build-gacui/artifacts/edit08-completion/karaoke-ordinary-build.log` |
| Affected wx target | `Aegisub` built successfully in `build-dir` | `build-gacui/artifacts/edit08-completion/karaoke-wx-build.log` |
| Changed-scene native stage | Exact ordered 18-case inventory passed, empty failures, two distinct typed zero-exit launches; CTest 78.48 seconds | `build-gacui/artifacts/edit08-completion/karaoke-native-after-serialization-fix.log`; native receipt below |

The accepted native-stage receipt is under
`build-gacui-preferences-validation/artifacts/entry-karaoke-split/gacui-entry-persistence-812e8c2cba1d4efda21a7c2ceb0ff536-profile Ω space/`.
Its `result.json` records `status=passed`, all 18 names, `failures=[]`,
`normal_exit=true`, and launch PIDs 72416 and 53268 with integer exit codes zero.
Its separate `supervisor.json` records worker exit zero, no timeout, a 610-second
budget, an isolated inactive desktop and no global input or real clipboard.
These process results distinguish the same-session Save/history checks from the
second process's same-profile Chinese reopen and continuation.

The primary agent inspected the English normal-Save screenshot
`EntryKaraokeSplitNormalSaveAndHistoryPreserveCombinedCompleteAssCheckpoint.png`
and the Chinese final-Save screenshot
`EntryKaraokeSplitCombinedContinuationNormalSaveAndBothNormalExits.png` in that
receipt. Those inspections supplement, rather than replace, the exact ASS,
identity, selection, history and native-control assertions named above.

### Retained failures and bounded corrections

The first native invocation failed before launching either application process.
The original receipt remains under
`build-gacui-preferences-validation/artifacts/entry-karaoke-split/gacui-entry-persistence-567dc2e438304838a7fbf232a12bedd0-profile Ω space/`:
`result.json` is still `failed`, with empty launches/assertions, and the worker
exit is one. The new scenario's oracle export passed integer-key replacement
Hashtables to JSON serialization, which requires string keys. The introducing
change was this stage's new scenario export, not the subtitle implementation.
`karaoke-bootstrap-failure-classification.json` and `karaoke-native.log` under
`build-gacui/artifacts/edit08-completion/` retain that diagnosis and failure.

The correction changes only the exported representation to a sorted array of
`source_row`/`fragments` records. Runtime integer-key Hashtables, independent
literal oracles, behavioral assertions, inventory and deadlines are unchanged.
The `812e8c2cba1d4efda21a7c2ceb0ff536` execution is one separately bounded
changed-scene run, not an unchanged retry or a relabeled first attempt. Its
success does not erase the failed bootstrap receipt.

Shared-helper, document and editor missing-API compiler-red receipts and
pre-implementation test patches also remain under
`build-gacui/artifacts/edit08-completion/`. Missing-helper `auto` expressions
caused cascading GoogleTest diagnostics; no assertion was changed
speculatively to hide them. Earlier EDIT-08 frame/request and video-insertion
failures remain in their separate records.

### Static analysis and final test-spelling gate

The first clang-tidy invocation could not parse three translation units because
the separate compilation database referenced unavailable MSVC PCH files. Those
failed invocations remain in `karaoke-tidy-runs.json` and their logs. The
configuration-only `/Y-` correction disables the unavailable PCH while retaining
the forced source header; the three separately recorded corrected invocations
parsed successfully in `karaoke-tidy-no-pch-runs.json`. After that correction,
all nine changed translation units were parsed.

The initial added-line diagnostic comparison recorded nine new modernize
diagnostics in two test translation units: five aggregate initializers in the
editor tests and four escaped/raw literal spellings in the shared-helper
tests. Those original diagnostics and logs are retained. The correction changes
only the five designated-initializer spellings and four raw-string spellings,
not test data or assertions; `karaoke-shared-raw-spelling-equivalence.json`
records equal runtime UTF-8 bytes for all four converted literals.

After separate final analysis of those two test translation units,
`build-gacui/artifacts/edit08-completion/karaoke-tidy-summary.json` records all
nine changed translation units parsed, no missing units and zero added-line
`modernize-*` / `performance-*` diagnostics. This is an added-line diagnostic comparison
against the parent revision, not a claim that all whole-translation-unit or
header warnings are absent. The final complete C++ rerun again passed 2,925
of 2,947 tests with 22 skips and zero failures; the final editor rerun passed
all 44 exact named cases. The final logs are listed in the gate table above.

There is no additional native-stage rerun for test-only spelling changes: the
application implementation and native scenario/oracles have not changed. The
native result above belongs to the separately identified changed-scene
execution, while final test-spelling build/static results are tracked
separately.

### Limits

The active-line-change notification mutant has not been executed; the current
assertions and static ownership review are not claimed as counterfactual proof
for that notification. The wx target was built, but its native command route
was not run. Other operating systems, other DPI scales/configurations, real OS
IME, physical devices and the default user profile remain unexecuted. This
karaoke stage does not by itself close the final eight-route EDIT-08
same-session/restart composition requirement.
