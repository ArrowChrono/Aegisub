# Ordinary Matroska text intake (FILE-02)

> Evidence availability: some historical artifact paths in this document are no longer present at their original locations. See the [validation artifact index](gacui-validation-artifact-index.md) for the checked paths and archive locations.


## Selected input boundary

This batch connects the shared Matroska text-subtitle reader to ordinary Open,
Subtitle Recent and one startup filename through the existing guarded
replacement/adoption owner. The shared extensions are `.mkv`, `.mka` and `.mks`.
The selected acceptance batch is ASS and UTF-8 text tracks. The shared reader
also routes SSA, but no SSA container is runtime-certified by this batch. Bitmap
subtitle extraction and Open
embedded subtitles from the currently loaded video are different FILE-03
consumers, not silently enabled by accepting a Matroska file as a document.

The existing parser filters unsupported codecs/content encodings before choice.
No recognised text track is an error; one supported text track bypasses choice;
multiple supported tracks use the existing shared subtitle-track request and
labels. Cancel or invalid selection throws cancellation before adoption. Ordinary
intake does not adopt an initialized empty owner on cancellation, does not rewrite
the container, and requires explicit ASS Save As for edits.

## Snapshot and background ownership

Only UTF-8 tracks consume app defaults: they use the shared **SRT** default-style
catalog. The explicit input snapshot owns the initialized default file, including
resolution and actual catalog contents, before the worker starts. ASS/SSA instead
retain their embedded CodecPrivate script information and styles; the UTF-8 seed
must not overwrite them. Existing virtual/secondary consumers retain their
contracts. Style-only import is not document replacement.

Matroska extraction runs inside the existing progress runner and checks its
progress sink for cancellation. Simply passing the current Gac factory into a
loader worker is unsafe: it synchronously invokes the UI, while ordinary close
can join that worker before the queued invocation runs. The new opt-in worker
bridge must distinguish **queued withdrawal** from **accepted running work**.
Queued stop can withdraw an owned request without pumping the UI. A later queued
callback must not touch the old owner or invoke its withdrawn task. Once the UI
claims the task, the worker must wait for actual runner completion and cleanup,
even after stop: the extraction callback borrows importer stack state. A forwarded
sink combines the per-job stop with the real progress-dialog cancellation.

Read-only container sources skip source-format backup writer lookup; default
backup remains enabled for other formats. A container has no writer, so treating
its successful import as a writable-source backup would reject adoption.

The document also retains its full before/after source fingerprint checks; their
chunk loops observe stop, but they run outside extraction progress.

The shared metadata/header scan before extraction currently has no stop sink.
This integration does not promise bounded cancellation or shutdown latency during
that scan, nor rewrite shared parser behavior under a UI integration change.

## Predeclared verification

Baseline is `00b3edbcb`. Before production changes, the protocol records at most
three complete native scenes with non-resettable 600-second worker, 610-second
supervisor and 625-second CTest deadlines. At most four directed CTest cycles,
including narrowed/final cleanup cycles, are allowed after implementation. One
meaningful existing-API red is separate. Final full-C++ verification permits at
most two runs if a final source correction requires another build. Exhaustion
requires new authority; no counter reset or deletion of failed scenarios.

Native composition uses tiny real subtitle-track containers and one shared
profile across dirty Open cancellation/acceptance, explicit ASS conversion,
actual Recent selection, startup cancellation/recovery and startup edit/save.
Independent full-content/raw-millisecond oracles, configuration/MRU/source bytes,
owned modal geometry and three normal application lifetimes form acceptance.
A short real progress modal may finish between Controls observations; record only
UI actually observed. Deterministic queued/active runner cancellation belongs to
component coverage rather than a machine-speed race against a large fixture.

All raw failures, source snapshots, build/analysis outputs, worker/supervisor
reports, Controls/native receipts and captures are retained in the build artifact
roots. Final results and untested boundaries will be recorded after execution.

## Retained baseline and first directed failure

The existing-API red built successfully and failed at the unchanged ordinary
extension gate, run `08efb1530b36450d87b12361850b8c1c`, CTest exit 8. Its exact
fixture and test source are retained. This precedes the Matroska format/document
integration; the independent worker-progress bridge had already been added after
its own prewritten tests, so this is not claimed to be a pure baseline binary.

Directed cycle 1 exercised the runner bridge and existing progress suite. All six
new worker-runner cases passed, followed by the existing progress cases through
reentrancy/lifetime. The cycle then failed with an access violation in the
existing font-consumer test. No retry concealed it. A first CDB setup correctly
refused the interactive desktop and did not reproduce the crash; the corrected
isolated CDB launch captured the actual AV and a dump.

The dump preserves the first semantic failure: the old test expected CheckFonts
as the tenth Tools command. That assertion came from `e00cb4a1d` and was first
invalidated by menu expansion in `d02f468596`. Exception unwinding then destroyed
its local document while the long-lived host still owned a live subtitle grid;
a queued layout callback dereferenced the freed document. The test now validates
all 23 ordered current menu labels and exact CheckFonts pointer/index, and owns a
local font-test window whose controls are destroyed before their borrowed
document. Product editor/control ownership was not changed to hide a fixture bug.
The original failed report, CDB setup failure, actual stack and dump all remain.

Before the next cycle, static review also corrected the existing TTXT test's
exact Open wildcard inventory to all nine advertised extensions. Final analysis
removed a test-only unnecessary stop-token copy; the inherited shared-reader
choice-sink warnings were attributed against the parent rather than reported as
new. A plain legacy-backend analysis failed on unavailable PCH setup; the
separate analysis-only legacy compilation database completed successfully.
An empty-output sandbox-stalled analyzer launch was retained and terminated
before the corrected, elevated final analysis. These are not acceptance runs.

Native scene 1 failed after successful dirty-owner track cancellation and full
ASS adoption. The complete imported ASS oracle, raw row identities, Exact mode,
path, progress retirement and owner restoration had passed. The test then reused
a generic editor-binding helper which compared the serialized event body with
the editable body. ASS serialization includes the `{=0}` extradata reference;
the model correctly separates it from `Text`, and actual native Controls showed
the prefix-free editable body. The Matroska scene now has independent literal
editor-body oracles as well as its unchanged complete serialized-event and
extradata oracles. This is a test representation-boundary correction, not a
product parser change or removal of the metadata assertion. The original result,
Controls, source snapshots and CTest exit 8 remain retained.

Native scene 2 passed the first four cases, including complete ASS adoption and
conversion, then observed the UTF8 Recent adoption between model replacement and
final UI publication. The loader clears `loading` before invoking its completion;
the owner subsequently refreshes the grid, resets time mode, promotes MRU and
enables fields. The retained sample had the new complete UTF8 source but old
disabled editor fields, ASS display mode and old disabled MRU order. The retained
disk MRU had already reached the correct final order. Testing `loading == false`
alone was not a complete adoption-readiness barrier. The scene now waits, within
the same original twenty-second deadline, for the full exact MRU routes, field
binding, time mode and owner/progress state, pins the accepted source identity,
and then applies all original strict content/disk assertions. It does not extend
timeouts or retry input. Original partial publication and failure remain retained.

## Final revision-bound acceptance

The final production diff is identical to the candidate used by the successful
trial/non-trial builds and static analysis. The final editor/progress component
sources were built before the passing directed cycle. Only the Matroska native
scene's representation/readiness oracles changed after that component cycle;
its corrected bytes were exercised by the final native run.

| Requirement | Evidence |
| --- | --- |
| Supported aliases, ordered/default track selection, invalid/cancel/no-text/corrupt partitions | `ModelMatroskaOrderedTrackChoiceAndSingleTrackAliasesUseLiteralContent`, `ModelMatroskaCancelledInvalidNoTextAndCorruptInputsNeverAdoptEmptyOwner` |
| Owned UTF8 defaults including actual catalog contents; embedded ASS stays independent | `ModelMatroskaUtf8SnapshotOwnsResolutionAndCatalogContentsAcrossChoiceAndReuse`, `EditorMatroskaUtf8TrackAdoptsOwnDefaultsAndExactPacketMilliseconds`, `EntryMatroskaAssTrackAdoptsCompletePrivateMetadataAndExactEvents` |
| Cancelled replacement retains dirty owner, draft, caret, history, MRU and full config | `EditorMatroskaTrackCancelPreservesDirtyDraftCaretHistoryMruAndFullConfig`, `EditorMatroskaCancelLoadReleasesWaitingTrackWorkerAndModal`, `EntryMatroskaTrackCancelRetainsFullDirtyOwnerMruAndConfiguration`, `EntryMatroskaActualRecentRepromptsAndCancelRetainsCompleteOwner` |
| Queued withdrawal and accepted-task borrowed lifetime | `WorkerRunnerQueuedStopJoinsWithoutUiAndSuppressesLateCallback`, `WorkerRunnerQueuedOwnerExpirationCancelsWithoutExecutingTask`, `WorkerRunnerActiveStopWaitsForBorrowedTaskCompletion` |
| Runner forwarding, error precedence and no cancelled-result publication | `WorkerRunnerFactoryFailureWinsSimultaneousStop`, `WorkerRunnerExecutionFailureWinsSimultaneousStop`, `WorkerRunnerPreservesInjectedFactoryAndEveryProgressOperation`, `MatroskaLoaderAcceptedExtractionEntryCancelSettlesWithoutDocumentPublication` |
| Read-only source protection, conversion cancellation and complete ASS output | `ModelMatroskaEmbeddedAssRequiresExplicitAssSaveAs`, `EditorMatroskaSaveCommitsDraftThroughExplicitAssConversion`, `EntryMatroskaCancellableAssConversionPreservesSourceAndFullDisk` |
| Real Recent UTF8 choice, exact raw milliseconds and progress retirement | `EntryMatroskaRecentUtf8TrackUsesIndependentDefaultsAndExactTimes`, `EntryMatroskaCompletedImportsRetireProgressAndRestoreNativeOwner` |
| Same-profile startup cancellation/recovery, accepted input, edit/save and normal exits | `EntryMatroskaStartupTrackCancelRetainsEmptyOwnerAndRecoversAss`, `EntryMatroskaStartupAcceptedTrackAdoptsCompleteExactSource`, `EntryMatroskaStartupEditAssSaveAndThreeNormalProcessesCompose` |

Actual results on Windows x64, RelWithDebInfo, modern libmatroska backend:

- Native `gacui_entry_matroska_http_smoke`: **attempt 3/3 passed**, CTest exit 0,
  40.36 seconds. Run `708f7f7c986749789a75b5b7c5d297d3` contains all nine exact
  cases, three distinct owned application processes with exit 0, one normally
  completed/drained two-request UIA client, no failures or error, and a passed
  supervisor without timeout. One of three accepted imports exposed its real
  progress Controls during observation; all three prove final retirement and
  enabled-owner restoration. The other two are not reported as observed modals.
- Directed cycle **2/4 passed**, four of four CTests:
  `gacui_progress_smoke` (15 PASS), `gacui_workspace_smoke` (53 PASS),
  `gacui_editor_smoke` (77 PASS) and `gacui_style_manager_smoke` (5 PASS).
  Every raw suite reports `STATUS passed`; all supervisors exit 0 without timeout.
  The remaining two directed slots were not consumed merely to repeat green.
- Full C++ verification **1/2 passed**: 2947 tests run, 2925 passed, 22 existing
  optional rendering cases skipped. Skips are not runtime evidence.
- Trial and non-trial `AegisubGac` builds passed; the selected four trial smoke
  targets built successfully. The non-trial binary was built, not native-tested.
- All changed C++ translation units were analyzed, including separate legacy
  analysis. No new modernize/performance warnings remain; inherited diagnostics
  are not called clean. Final script parsing: 104 files, zero errors.
- No-app report-validator checks rejected 54/54 corruptions. Separate retained
  binding/readiness checks rejected or withheld readiness for 8/8 and 13/13 bad
  variants. These simulated/offline checks are not additional native runs.

Raw receipt roots are `build-gacui/artifacts/matroska`,
`build-gacui-preferences-validation/artifacts/entry-matroska` and the individual
component artifact directories recorded in `directed-2-verified.json`.
The successful native run includes original container bytes, independent literal
oracles, every-row raw-time records, converted disk checks, full Controls/native
receipts, startup spawn/modal receipts, configuration/MRU and screenshots.
Key binary/result fingerprints and the staged-source diff bind these results;
no exhaustive asset fingerprint catalog is required. Failed baseline, directed
cycle 1, both native failures, both CDB setups, dump and tooling/analysis failures
remain alongside the green results. No failure was removed or counted as pass.

The parent visually inspected the actual ordered track modal, adopted ASS owner
and final startup-saved ASS captures. Independent source and raw-result review
supplements, rather than replaces, the passing actual CTest.

## Remaining boundaries

SSA containers, font attachments, the legacy parser backend at runtime and
non-Windows configurations remain **unverified**, not declared broken or absent.
There is no native mid-parser Cancel or bounded metadata-scan/shutdown-latency
claim. The deterministic loader case cancels at accepted runner entry; active
borrowed-task lifetime and native ProgressDialog cancellation are separate
component proofs. FILE-03 embedded-from-current-video/charset, FILE-04 recovery,
and remaining FILE-06 operands/drop remain separate workflow batches.

An inherited Karaoke Copier smoke still has an old Open title/filter oracle
already stale at the parent revision. That unrelated target was neither changed
nor run here; the four directed suites are not a claim that every Gac smoke
suite passed. Default Style Manager behavior and the existing TXT actor-separator
issue also remain separate from ordinary Matroska adoption.

The native receipt uses an explicit shared profile (`default_profile_runtime_tested`
is false). Its six track-modal geometry receipts passed all 126 containment
checks each at the observed 125% device scale. This does not certify every DPI,
locale, default-profile configuration or repeated-resize drift scenario.
