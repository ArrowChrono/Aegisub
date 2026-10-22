# Gac autosave discovery and recovery

## Consumer and writer boundary

`subtitle/open/autosave` opens an application-owned recovery picker, not a
native filename picker. It reuses the existing ordinary `OpenPath` consumer;
there is no second loader, backup policy, dirty decision or adoption owner.
The existing periodic autosave, original-byte backup, save-every-change and
recovered-file writers are unchanged.

Discovery freezes a local copy of the path resolver and configured directories
when the picker opens. `?script` refers to the current document's absolute
parent, or the current working directory for an untitled document. Empty
autosave/backup settings use that same directory, matching the writers. It
does not modify global path tokens. Changing configuration or writing another
file while the picker is open does not mutate that catalog; reopening refreshes
it.

| Source | Directory | Bounded suffixes |
| --- | --- | --- |
| Periodic autosave | `Path/Auto/Save` | `.AUTOSAVE.ass` |
| Original bytes | `Path/Auto/Backup` | `.ORIGINAL.ass`, `.ORIGINAL.srt`, `.ORIGINAL.ttxt`, `.ORIGINAL.txt`, `.ORIGINAL.sub` |
| Recovered ASS | `?user/recovered` | `.ass` |

The new catalog is wx-independent; the wx picker is not migrated by this batch.
Gac recognizes bounded non-ASS original-copy formats accepted by its ordinary
readers, closing the old ASS-only discovery gap. Recognition is not a claim that
every current writer creates such a copy: ordinary backup creation separately
requires the source writer's `CanSave`. TXT always rejects direct save, and a
MicroDVD document containing ASS override tags also fails the inherited writer
check. Such catalog fixtures prove discovery/adoption, not automatic production.
SSA and Matroska are explicitly excluded from ordinary original backups.
Arbitrary `.ORIGINAL.*` files are not added.
Suffix comparison is ASCII case-insensitive because source extension case is
preserved by the backup writer; actual filename and path case are retained.

## Catalog and selection

Only immediate regular files are scanned. Missing directories are empty;
other filesystem failures remain visible. Paths in the catalog are owned,
absolute and lexically normalized. Duplicate path/source-kind pairs are
removed; an overlapping directory may still present the same path in two
different source categories.

Grouping preserves the raw basename after removing the matched suffix. A
complete, valid local `YYYY-MM-DD-HH-MM-SS` final segment is removed and used
as the version time. Invalid dates, incomplete widths, trailing data and
unrepresentable or normalized local times retain their names and use file
mtime. No source-path identity is guessed: `episode.ass.<timestamp>.AUTOSAVE.ass`
groups as `episode.ass`, while `episode.ORIGINAL.ass` groups as `episode`.

Versions sort newest first, then path and category; groups sort by their newest
version, then name. The first group and newest version are selected by default.
The version row displays local numeric time, a localized original/recovered
marker where applicable, and the actual filename. Files and Versions are real
scrollable lists in a resizable XML/EazyLayout window. Empty or invalid selection
disables Open. Open, Return and version double-click accept a valid selection;
Cancel, Escape and window close cancel.

## Shared replacement and adoption

The picker is before the dirty-document decision, like the ordinary file picker.
Cancel therefore never prompts to discard, starts a reader, changes MRU, flushes
an editing draft or writes import settings. Open and deferred modal completion
both block competing owner commands and close. The gate is released immediately
before the result callback; editor lifetime, document revision and path are
checked before handing the selected owned path to `OpenPath`.

From that point the ordinary replacement owner controls dirty Save/Discard/Cancel,
TXT options, MicroDVD FPS, asynchronous parsing, cancellation, source backup,
adoption and MRU publication. Missing or malformed selected copies use the
existing error path and retain the previous owner. TXT/TTXT/MicroDVD keep their
ordinary conversion-only save policy; ASS/SRT keep their ordinary writer policy.
Accepting shared TXT options retains the existing shared configuration snapshot
and normal-exit persistence semantics, not a recovery-specific rollback or flush.

The adopted document's path is the selected recovery copy, including its MRU
entry. The picker does not infer an original destination or silently overwrite
it. Ordinary Save/Save As rules still apply. Loading a recovery copy can itself
create its normal original-byte backup. This batch does not introduce automatic
startup recovery or a new crash writer.

## Acceptance record

The predeclared protocol permits at most three full recovery native CTests,
four directed postimplementation CTest cycles, and two complete C++ test runs.
The native worker/supervisor/CTest limits are 600/610/625 seconds with one run
attempt and an immutable scene deadline. One meaningful existing-API red was
retained separately before implementation: `gacui_editor_smoke` failed because
`subtitle/open/autosave` was not registered and enabled.

Product acceptance passed within that original budget: native **3/3** (third passed),
directed **4/4** (the final full combination and fourth editor run passed),
and full C++ **1/2**. Trial and nontrial Gac builds both passed using their
existing RelWithDebInfo configuration. Raw logs, exit codes, JUnit, worker reports,
native input receipts, Controls trees and images are kept under build artifacts;
failed runs are never overwritten or excluded by a later green run.

Final review then found a test-only calendar drift: fallback fixture mtimes used
the current time minus 60 days while candidate filenames had fixed 2026 dates.
The fixture now uses one sampled clock origin and a fixed old epoch offset,
without changing candidate contents, ordering assertions or deadlines. Independent
review, static checks and the editor build passed. With explicit authorization,
exactly one additional editor-only CTest then passed in 7.49 seconds: 114 exact
PASS records, including all 16 recovery records, `STATUS passed`, a successful
supervisor and JUnit with one test and zero failures. The two approval replies
confirm the same single allowance, not two runs. No additional native,
full-combination or full C++ run was used.

Preserved findings and final results:

| Attempt | Actual result and disposition |
| --- | --- |
| Existing-API red | Expected failure: the recovery command did not exist. The test and runner snapshots precede implementation. |
| Trial build 1 | The three smoke targets built; the final requested target name was wrong (`aegisub-gac` rather than `AegisubGac`). Correct target build 2 passed. |
| Directed CTest 1 | Editor and workspace passed; media failed its stale exact menu inventory count (95 instead of 96 after adding recovery). The test inventory was corrected with an explicit recovery binding assertion; no product change or weakened behavior assertion. |
| Directed CTest 2 | All three editor/media/workspace tests passed. |
| Directed CTest 3 | All three passed against the final product, including source-parent and local `?script` fallback coverage. |
| Directed CTest 4 | The final editor-only run passed after closing the untitled/empty-setting cwd partition; 114 exact editor PASS records. No product change and no extra directed run. |
| Nontrial build 1 | A build-graph edit during MSBuild caused parallel regeneration and an IPO probe/link collision. The build failed, not a recovery runtime scenario. Subsequent builds use frozen CMake inputs and explicit configuration first. |
| Static checks | Initial catalog/core-test analysis could not load an absent PCH in the separate compile database. The final database disables PCH. A toolchain-library mismatch then rejected the test fixture's `file_clock::from_sys`; a shared sampled clock origin now sets equal test mtimes while the oracle reads actual `ModifiedTime`. New aggregate/ranges/cast/preallocation diagnostics were corrected without changing the product contract. All seven changed C++ units were checked; final changed lines have no new modernize/performance diagnostics. Existing unrelated diagnostics remain visible. |
| Full C++ 1 | `test-aegisub` exited 0: 2,955 tests from 294 suites, 2,933 passed and 22 reported skipped. All eight new recovery catalog tests passed. Skips are not counted as passes. |
| Native CTest 1 | Empty picker geometry and actual Open/no-selection input were observed, then the test incorrectly demanded an on-disk MRU before its first adoption. MRU construction only loads defaults; it does not create that file. The new scenario now preserves initial absence or exact bytes and separately checks live MRU. No product flush, fake seed or shared-helper change. The original failure, script stack and images are retained. Exact corrected helpers also passed offline against the saved before/empty-Open snapshots; this is not another native run. |
| Native CTest 2 | The real periodic writer produced a complete 64-row ASS file, but the test expected only the active row to change. Actual native body input follows `TextChanged` → `UpdateBody` → `UpdateText`, updating both selected rows 1 and 2; `ApplyEdit` was the wrong API to infer this oracle from. Only the independent expected two-row edit changed. The original 15-second deadline and every event/metadata/extradata/attachment assertion remain. The actual `Folding-Disk` helper passed offline against the retained writer file with that corrected oracle; the native failure remains a failure. |
| Native CTest 3 | Passed the complete nine-case workflow in 54.65 seconds, with ten real recovery-menu inputs/pickers, eight selected-copy handoffs, two picker cancellations, both writer receipts, five consumed-copy byte-preservation receipts, and two normal zero-exit processes sharing one profile. Worker and supervisor both passed; JUnit reports one test and zero failures. No extra run was used. |
| Offline checks | An ordinary XML parser rejected Gac's implicit `ez` prefix; that is not a Gac compiler result. Its unconditional success text was not evidence. Two component patch writes were rejected while the analyzer held the source; neither rejection is treated as an applied test. Known output and unavailable raw detail are recorded explicitly. |
| Final fixture build | The default-sandbox editor build was stopped after more than 300 seconds without target/compiler output; it remains a failed build, not a diagnosed deadlock or a test run. The same target/configuration host build passed, with a separate retained binary log. No product or build-graph repair was made; the no-progress cause is not established. |
| Authorized final editor CTest | Passed exactly once after fixing the moving-mtime fixture; all 114 PASS records, including the 16 recovery records, remained intact. Existing 60-second process and 75-second CTest limits were unchanged. The product and previously accepted native binary were not changed. |

### Requirement evidence

| Requirement | Exact test evidence |
| --- | --- |
| Missing/empty discovery, strict timestamps, filtering, case, ordering and overlapping source categories | `autosave_recovery.EmptyAndMissingSourcesProduceNoCandidates`, `autosave_recovery.TimestampOrdersVersionsAndGroupsWithoutRemovingSourceExtensions`, `autosave_recovery.InvalidAndIncompleteTimestampsKeepNamesAndUseModifiedTime`, `autosave_recovery.BoundedOriginalFormatsRetainActualCaseAndDistinctRawGroups`, `autosave_recovery.NonrecursiveDiscoveryIgnoresDirectoriesAndUnmatchedFiles`, `autosave_recovery.EqualTimeOrderingAndOverlapsAreDeterministicAndCategoryPreserving` |
| Owned paths and visible discovery failures | `autosave_recovery.RelativeSourceProducesOwnedAbsoluteSnapshot`, `autosave_recovery.InvalidSourcesAndDirectoryIoFailuresRemainVisible` |
| Application-owned picker, empty/default/invalid selection, dirty cancellation, pending close and worker failures | `EditorAutosaveCommandOpensOwnedRecoveryWithoutFilenamePicker`, `EditorRecoveryFileDeselectDisablesOpenImmediatelyAndReturnCannotAccept`, `EditorRecoveryCancelAndClosePreserveDirtyOwnerBeforeDirtyPrompt`, `EditorRecoveryDirtyCancelReaderFailureAndWorkerCancelRetainOwner`, `EditorRecoveryEmptyCatalogDisablesOpenAndCancelsWithoutLoading` |
| Config/catalog snapshot, source-relative and untitled directory fallback without global mutation | `EditorRecoveryCatalogOwnsConfigurationUntilNextReopen`, `EditorRecoveryEmptyConfiguredDirectoriesUseSourceParentWithoutGlobalScriptMutation`, `EditorRecoveryScriptRelativeDirectoriesUseLocalSourceTokenAndPreserveOwnerOnCancel`, `EditorRecoveryUntitledEmptyDirectoriesUseCwdAndCancelPreservesOwner` |
| Selected older-version adoption, original/recovered ASS and shared backup/MRU policy | `EditorRecoveryOlderVersionAdoptsOnlyAfterWorkerPublicationWithBackupAndMru`, `EditorRecoveryOriginalAndRecoveredAssUseSharedAdoption` |
| Ordinary non-ASS options, exact content/timing and conversion policies | `EditorRecoveryTxtOriginalUsesOwnedOptionsCancelAndAcceptedConversionPolicy`, `EditorRecoveryMicroDvdOriginalUsesOwnedFpsCancelAndAcceptedConversionPolicy`, `EditorRecoveryTtxtAndSrtOriginalsRetainOrdinaryFormatPoliciesAndSourceBytes` |
| Selection removed or document changed before handoff | `EditorRecoveryRemovedSelectionReportsOneErrorWithoutChangingOwner`, `EditorRecoveryRejectsStaleDocumentSelectionBeforeDirtyHandoff` |
| Actual writers, native candidate selection, cancellation and shared-profile composition | The nine native cases below, executed by `gacui_autosave_recovery_http_smoke` |

The final native report contains these exact cases, in order:

1. `EntryRecoveryEmptyCatalogDisablesOpenAndCancelRetainsOwner`
2. `EntryRecoveryRealBackupAndPeriodicAutosavePreserveSourceAndDraft`
3. `EntryRecoveryPickerCancelRetainsDirtyOwnerBeforeReplacementPrompt`
4. `EntryRecoverySelectedCopyDirtyCancelRetainsCompleteOwner`
5. `EntryRecoveryOlderAutosaveAdoptsCompleteAssThroughSharedReplacement`
6. `EntryRecoveryOriginalAndRecoveredCategoriesUseRealPathsWithoutSourceOverwrite`
7. `EntryRecoveryOriginalTxtOptionsCancelAndAcceptUseSharedConfiguration`
8. `EntryRecoveryOriginalMicrodvdFpsCancelAndAcceptKeepExactTimes`
9. `EntryRecoverySaveAsRecentAndRestartComposeWithPersistedMru`

The root also inspected the actual empty/populated picker, TXT/FPS dialogs and
restarted saved-document captures. Long version text can be horizontally clipped;
input proof uses visible row allocations and actual owner/native bounds, not
invented full-text containment. Native evidence covers this Windows environment,
not a multi-DPI sweep, Linux/macOS or Debug/sanitizer configuration. Recovered ASS
fixtures certify discovery/adoption, not execution of the wx crash handler.
