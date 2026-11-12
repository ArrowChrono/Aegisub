# EDIT-08: complete family composition

> Evidence availability: some historical artifact paths in this document are no longer present at their original locations. See the [validation artifact index](gacui-validation-artifact-index.md) for the checked paths and archive locations.

## Scope and current status

This is the final composition gate for the eight EDIT-08 command routes. It
joins the previously accepted [cursor splitting](gacui-cursor-splitting.md),
[current-frame splitting](gacui-frame-splitting.md),
[video-time insertion](gacui-video-time-insertion.md) and
[karaoke splitting](gacui-karaoke-splitting.md) in one continued document and
profile, then tests persistence and continued editing in a distinct process.
Separate component passes do not establish this composition.

**Accepted on Windows x64 / RelWithDebInfo at 120 DPI (125%).** The first
bounded, unchanged final-family native attempt passes all 14 exact cases and
eight routes, complete source/history/persistence checks and both normal
process exits. This is the actual combined workflow, not an aggregate of
component passes. Its source is karaoke commit
`008602ae74d9ce5ee1b1dcfe60d53424305fc072` plus the final family scene, runner
and CMake registration delta; no C++ implementation changed for this gate.
The source/binary and receipt binding is described in the execution record.

Independent selection history (EDIT-10) is not part of this gate.

## One continued English session

The scene is `tests/smoke/gacui_entry_edit08_family_http_scenario.ps1`. It opens
one 64-event multilingual ASS source once, keeps its actual grid/window/process
identity and advances the complete expected source after each operation. It
does not reload or reset the document between the eight routes.

The source includes comments, non-BMP and combining text, ASS overrides,
hidden/offscreen rows, persisted fold groups `101` and `202`, unrelated
per-line extradata, complete styles/Script Info and an attachment. Group `101`
is collapsed and `202` expanded. The editing chain is outside their boundaries,
so both persisted and effective fold states remain part of the exact oracle;
this scene does not claim to exercise replacement of those fold boundaries.

The initial no-video state must disable the six existing video-dependent
routes while preserving the existence and enabled state of Preserve and
Karaoke. A deterministic 640×480, 25-fps, 300-frame Dummy Video is then opened
and sought through native UI. Every command is clicked through its actual
localized default XML Subtitle menu. Each opening checks that all eight
captions are present exactly once; a dispatcher-only invocation is not used.

| Sequential route | Source rows after operation | Distinguishing expected behavior |
| --- | ---: | --- |
| `edit/line/split/preserve` | 65 | Keep both original timing ranges; trim the independent Unicode fragments to `{\i1}café` and `東京 😀 Ω`. |
| `edit/line/split/estimate` | 66 | Retain the prior fragments and split the next source at literal 2000 ms, derived from the trimmed fragments' 10/14 UTF-8 bytes over 1000..3400 ms. |
| `edit/line/split/video` | 67 | Use the actually drawn CFR frame 50 **END**, 2020 ms, not its 2000-ms timestamp or START. |
| `edit/line/split/before` | 68 | Load alternating 40/80-ms VFR timecodes without changing video-source identity, then split at frame 50 **START**, 2960 ms. |
| `edit/line/split/after` | 69 | Continue from the just-created frame copy and split at the distinct **END**, 3020 ms. |
| `subtitle/insert/before/videotime` | 70 | Insert a fresh blank dialogue beside the active source, at 2960..4330 ms with configured 1370-ms duration. |
| `subtitle/insert/after/videotime` | 71 | Continue from the fresh inserted line; preserve the first insertion and the entire earlier chain while adding the second fresh row. |
| `edit/line/split/by_karaoke` | 73 | Replace one comment source by three fresh comment syllables at 3000..3300, 3300..3700 and 3700..5000 ms, retaining its metadata and unrelated extradata. |

For VFR frame 50 the independent raw timestamp is 3000 ms; neighboring
midpoints give START 2960 and END 3020. Insertion uses START plus the configured
duration, hence 4330 ms. These are separate contracts: the cursor-video cut
uses END, current-frame Before/After use their corresponding boundaries, and
video-time insertion uses START.

The actual-draw gate requires matching requested/current/displayed/drawn frame
numbers, upload/drawn revisions, accepted source generation and timing
revision, subtitle readiness and the visible owned native surface. Uploaded,
loaded or merely non-pending state alone is not presentation evidence.

Every operation compares the complete expected event list and separately
checks styles, Script Info, attachment payload, fold identities/projection,
foreign extradata, native grid timing labels/editor values, active/selected
source rows, anchor and canonical body selection. Cursor/frame/insertion
operations retain all unaffected source IDs and require fresh distinct clone
or insertion IDs. Karaoke additionally requires the replaced source ID to be
absent and only its fresh generated rows selected. Serialized `{=…}` extradata
references are not passed off as canonical native editor text.

## History, normal Save and Chinese continuation

Each operation has a complete one-step Undo and Redo comparison before the
next operation continues. This proves per-operation history boundaries while
retaining earlier results. It is **not** a deep traversal undoing all eight
operations back to the original 64 rows.

After all eight routes, normal Save persists the complete 73-row composition.
The original input hash must have remained unchanged before that Save. Undo
and Redo across the last operation then distinguish the dirty pre-save branch
from the saved checkpoint, while the on-disk saved hash remains unchanged.
The first process closes normally; the same profile changes only its language
to Simplified Chinese before the distinct second process opens the same file.

The second process must reopen all 73 rows with clean history, no Undo/Redo and
no implicitly loaded video. It checks complete persisted content and fresh,
unique process-local row IDs; runtime dialogue IDs are not a cross-process
persistence promise. The localized Karaoke menu works before loading video,
replacing a retained source at 6000..6400 and 6400..7200 ms to produce 74 rows.

The Chinese process then opens a new Dummy Video and seeks a newly drawn CFR
frame 25. Video-time After inserts a fresh row at START 980 ms through
2350 ms, giving 75 rows. It must not reuse the earlier process's VFR source or
presentation evidence. Both continued operations have their own complete
Undo/Redo checks. Final normal Save, saved-checkpoint Undo/Redo and exact disk
checks retain the whole first-session composition and Chinese continuation.
The supervisor verifies both distinct process phases exited normally with
typed integer zero codes after their owned native windows close.

## Bounded native gate and requirement evidence

The runner switch is `Edit08FamilyWorkflow`, scenario identity
`real-entry-edit08-family`, and CTest registration
`gacui_entry_edit08_family_http_smoke` on port 9023. It is serial and writes
unique receipts beneath the validation tree's `artifacts/entry-edit08-family/`.
The immutable scene deadline is 600 seconds, supervisor budget 610 seconds and
CTest cap 625 seconds. There is one initial unchanged attempt; any failure
remains a failure and must be diagnosed before a separately declared
changed-source or diagnostic execution. No retry loop, reset success counter
or timeout inflation can establish acceptance.

Acceptance requires the exact ordered 14-case string inventory, all eight
ordered command routes, an explicit empty failure array, Boolean normal-exit
confirmation, and two distinct positive process IDs with the exact
`edit08-family-first` / `edit08-family-second` phases and typed zero exit codes.
Case names below are the exact ordered inventory in the passed native result.
The receipt stores these names as strings, not separate per-case status objects.

| Requirement | Evidence |
| --- | --- |
| Complete initial source/folds/identities, all eight registered routes and no-video guards | `EntryEdit08FamilyInitialCompleteAssAllRoutesAndVideoGuards` |
| Same-session Unicode Preserve then independent byte-timed Estimate while retaining earlier fragments | `EntryEdit08FamilyPreserveStartsPersistentUnicodeFragmentChain`; `EntryEdit08FamilyEstimateRetainsPriorFragmentsAndIndependentByteTiming` |
| Actually drawn CFR END cursor split without losing the existing chain | `EntryEdit08FamilyCursorVideoUsesActualCfrDrawWithoutReplacingEarlierSplits` |
| Fresh VFR Before, then After on its just-created copy, with separate history and retained cursor results | `EntryEdit08FamilyBeforeFrameUsesFreshVfrBoundaryAndPreservesCursorResults`; `EntryEdit08FamilyAfterFrameContinuesJustCreatedCopyWithDistinctHistory` |
| Both fresh video-time insertion routes compose sequentially with the entire chain | `EntryEdit08FamilyVideoInsertBeforeUsesDrawnStartAndFreshDefaults`; `EntryEdit08FamilyVideoInsertAfterContinuesFreshLineAndRetainsWholeChain` |
| Karaoke completes all eight routes with exact comment metadata, fresh replacement IDs and generated-only selection | `EntryEdit08FamilyKaraokeCompletesEightRouteSessionWithFreshCommentMetadata` |
| Normal Save and saved-checkpoint history preserve all eight results and folds | `EntryEdit08FamilyNormalSaveAndHistoryRetainAllEightResultsAndFolds` |
| Same-profile Chinese restart opens the whole composition with clean history and no linked video | `EntryEdit08FamilyChineseRestartReopensEntireCompositionWithCleanHistory` |
| Continued localized Karaoke operates without video and has independent history | `EntryEdit08FamilyChineseKaraokeContinuesSavedCompositionAndHistory` |
| Continued insertion uses the newly drawn CFR source, inherited Style and fresh defaults | `EntryEdit08FamilyChineseVideoInsertUsesNewDrawnSourceAndInheritedStyle` |
| Final normal Save/checkpoint retains both sessions, followed by both supervised normal exits | `EntryEdit08FamilyFinalNormalSavePreservesContinuationAndBothNormalExits` |

## Complementary coverage and lifecycle evidence

The standalone cursor and frame workflows already compose their operations
with selected-fragment sorting, Recombine and direct timing; their exact cases
and executed receipts are documented in
[gacui-cursor-splitting.md](gacui-cursor-splitting.md#requirement-evidence) and
[gacui-frame-splitting.md](gacui-frame-splitting.md#requirement-evidence).
**Sorting, Recombine and direct timing are not performed by this final-family
scene.** Those prior workflows complement its all-eight-route chain; their
passes cannot replace this scene's actual execution.

The earlier [request rename / accepted-close / queued Controls investigation](gacui-entry-persistence.md#request-rename-accepted-close-and-queued-controls-lifetime)
located the two owning defects and their introducing commits: request reads
without delete sharing (`2471fe711d`) and HTTP shutdown only after the main run
loop returned (`6134f79ce7`). A controlled debugger interleaving proves that a
retained-DELETE request can fail the observer read, enter its fail-close path,
and let genuinely queued Controls reach the destroyed main native host and
terminate. The matching dump binds that null host to the actual main window.
The original accident has the same fatal signature, but its historical request
trigger cannot be uniquely reconstructed.

The [frame acceptance record](gacui-frame-splitting.md#acceptance-record) and
entry lifecycle document preserve unsuccessful diagnostics and distinguish the
same-process recovery transcript from a passing orchestration run. The real
observation regressions prove retained-DELETE consumption and canceled-close
continuation, **not deterministic scheduling of queued Controls after accepted
close**. Neither ordinary successful family shutdown nor these regressions is
claimed as a deterministic accepted-close race test.

## Execution record

The first and only unchanged final-family native attempt passes. Its receipt
is under
`build-gacui-preferences-validation/artifacts/entry-edit08-family/gacui-entry-persistence-3fa24396927b490ab38f44dd1a63eae9-profile Ω space/`.

`result.json` records `status=passed`, all 14 ordered assertion names, all eight
ordered routes, a present empty failure array and Boolean `normal_exit=true`.
Both process IDs and exit codes are typed integers, not strings:

| Exact launch phase | Distinct positive Int64 process ID | Int64 exit code |
| --- | ---: | ---: |
| `edit08-family-first` | 84228 | 0 |
| `edit08-family-second` | 87488 | 0 |

The result reports 68,428 ms. The separate supervisor reports 69,553 ms,
worker exit zero, `timed_out=false` and its unchanged 610-second budget. CTest
reports 70.01 seconds in
`build-gacui/artifacts/edit08-completion/family-native.log`. These are measured
whole-scenario durations, not inferred per-command latency. The 600-second
scene and 625-second CTest bounds remain unchanged. The supervisor also records
an isolated inactive desktop, no global input and no real clipboard.

The primary agent inspected the actual English
`EntryEdit08FamilyNormalSaveAndHistoryRetainAllEightResultsAndFolds.png` and
Chinese
`EntryEdit08FamilyFinalNormalSavePreservesContinuationAndBothNormalExits.png`
captures in that receipt. Their native data contains the expected 73 and 75
rows and complete saved state. Capture metadata binds them to PIDs 84228 and
87488, respectively, at DPI 120, logical 1920×1000 and physical 2400×1250. The
capture method is final-composition GPU readback, not redrawing a Controls tree
or reusing an earlier image.

The source baseline is
`008602ae74d9ce5ee1b1dcfe60d53424305fc072`, with the final family
scene/runner/CMake registration delta. There are no C++ changes in this final
composition gate. The existing validation tree's actual build completed with
exit zero, retained as
`build-gacui/artifacts/edit08-completion/family-build.log`. The component full
C++, focused, ordinary Gac/wx and static-analysis results remain separately
bound in their component acceptance records; they are not falsely counted as
new family executions.

`build-gacui/artifacts/edit08-completion/family-acceptance.json` is the final
acceptance index for the source delta, selected key executable/PDB
fingerprints, frozen binary pair, configuration, native reports and inspected
screenshots. The final atomic commit identity is recorded there after commit,
not as a self-referential hash in this document. No prior-stage executable
fingerprint is assumed to identify the newly built artifact.

Independent static correctness/assertion review found no blocking issue in
the final family scenario. The separate
`build-gacui/artifacts/edit08-completion/family-supervisor-schema-check.json`
records the exact 14-case/eight-route inventories and rejection of 14 malformed
report partitions by the extracted actual family supervisor block. This is
synthetic schema validation, not another native run or coverage of every
shared outer supervisor check.

That receipt also retains the initial temporary validation-harness syntax
error: the PowerShell parser hook rejected a malformed `foreach` separator
before command execution. Only the temporary harness syntax was corrected;
no native process had started and no scenario source was changed. It is not a
failed native family attempt and is not relabeled as a passing test. Earlier
component failures and lifecycle diagnostics remain in their linked records.
No additional unchanged GUI rerun was used or required to obtain this result.

## Explicit limits

This final scene checks each operation's one-step Undo/Redo and the saved
checkpoints, not deep Undo through the entire eight-operation history. It does
not perform sorting, Recombine or direct timing; those have the separately
identified prior composition evidence above. It does not deterministically
schedule the accepted-close/queued-Controls race. Karaoke's active-line-change
notification mutant remains unexecuted, and the affected wx command adapter has
build/static-comparison evidence rather than runtime invocation here.

The exercised native matrix is Windows x64 / RelWithDebInfo / 120 DPI, English
and Simplified Chinese, deterministic Dummy Video and explicit synthetic
timecodes. Other operating systems, DPI scales, real media decoders, OS IME,
physical devices and the default user profile require separate evidence.
Counts or successful compilation cannot certify unexecuted configurations.
