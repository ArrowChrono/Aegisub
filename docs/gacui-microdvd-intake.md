# Ordinary MicroDVD document intake (FILE-02)

## Selected scope and shared owner

This batch connects ordinary MicroDVD SUB through the same editor replacement
owner used by Open, Subtitle Recent and one startup filename. It does not treat
all `.sub` files as MicroDVD: the existing decoded first-line format probe must
accept the file before parsing. VobSub and unrelated SUB input remain unsupported.
Matroska extraction, explicit charset selection, recovery discovery, native drop
and multiple-document ownership are separate ledger boundaries.

The existing dirty decision precedes loading. No permits replacement only after
successful worker publication; cancelling the FPS choice keeps the old document,
draft, history, caret, selection, MRU and configuration. Yes intentionally saves
before loading and is not undone by a later cancellation. The importer remains
conversion-only in the editor: Save requests explicit ASS Save As and never
rewrites the original SUB. Imported timestamps use the existing Exact default;
ASS conversion uses its existing centisecond serialization/display contract.

## FPS semantics

The shared parser's first matching MicroDVD line has special meaning: if its
text parses as a numeric FPS, that line supplies CFR timing and is not an event.
This embedded rate takes precedence over available video timing and requires no
choice. This preserves the existing shared reader behavior; it does not invent a
new requirement that the header frame numbers must be `{1}{1}`.

Without embedded FPS, the existing shared FPS model offers its eleven standard
rates, with default index zero. A loaded current video/timecode framerate adds
From video as the first choice, including VFR. The choice is per operation, not a
new persisted FPS preference. The reader keeps its existing START/END midpoint
frame-boundary semantics: for example, frames 25 through 49 at 25 FPS produce
980 through 1980 milliseconds, not a naive 1000 through 1960 conversion. Pipe
line breaks become ASS `\N`; unrelated text/tag syntax retains the shared parser
behavior.

A new explicit snapshot reader returns false for FPS-choice cancellation and
true for a successful parse; malformed input, I/O errors and requested stop are
exceptions. The ordinary Gac document owner translates false to cancellation
before adoption. The
legacy virtual reader still ignores that boolean and preserves its existing
normal-return-on-cancel contract, rather than silently changing wx behavior in
this integration. Its historical default-only result on cancellation is not
claimed repaired for every legacy consumer.

## Complete snapshot and interaction lifetime

`MicroDVDImportSettings` owns a dialogue-free initialized AssFile seed and a copy
of the available video/timecode framerate. Capture happens before worker startup
using the existing default-file initializer and MicroDVD catalog lookup. Thus
resolution, catalog selection, actual style contents and video timing do not
change when app defaults, catalog files or live media change while FPS is being
chosen. The explicit parser copies the seed and does not reread global defaults.

The small Gac `SubtitleImportSettings` groups optional TXT/MicroDVD snapshots and
validates the format at loader and direct-document boundaries. Direct synchronous
load may capture current settings; the ordinary asynchronous loader always owns
them before creating its thread. External reload captures current settings and
video timing for that new operation; it does not persist original import choices
with the document. Style Manager imports use the same explicit MicroDVD snapshot
but preserve the established styles-only default-style offer after FPS
cancellation. It does not replace a document; worker stop still cancels that import.

The existing SingleChoiceDialog is reused. Its stop-aware worker bridge is shared
with Style Manager, owns each posted request/reply, and checks stop and weak owner
identity before showing UI. Queued expired owners settle cancellation; UI-show
errors are transferred to the worker instead of leaving it waiting. Owner UI
construction failure rolls back that owner's chooser/blocking state before
rethrowing. Cancellation and reply/error settlement must share one reply state so
unexpected late UI errors cannot be orphaned after the worker returns.

The editor owns the load chooser across native open and deferred-completion
pending. Commands and RequestClose remain blocked in both intervals. Cancel Load
requests stop before destroying the chooser; destruction also requests stop before
deactivating callbacks and resetting UI. The outer owner joins workers with
AppRuntime still installed. A queued stopped request cannot later reopen a modal
on the old owner. Open/Recent/startup keep the existing successful-adoption,
backup, MRU, selection/history reset and error-preservation code.

## Predeclared verification protocol

Baseline is source `89c53ccec`. Before implementation, one existing-API editor
case was built and failed at the unchanged SUB extension gate, run
`a1e08d7c3a914b1f82918327d8465ef2` (build exit 0, CTest exit 8). The original raw
report and test source snapshot are retained; this is feature-absence evidence,
not a parser failure.

The initial ceiling is three complete MicroDVD native CTest attempts, each with
one non-resettable scene deadline of 600 seconds, supervisor 610 seconds and
CTest 625 seconds. Three complete post-implementation directed attempts are also
bounded in advance. No failure is removed, no success counter is reset, and budget
exhaustion requires new authority before another complete run. All raw logs,
reports, exits, diagnostics and receipts live under `build-gacui/artifacts/microdvd`
and the corresponding test artifact directories.

Native composition uses one shared profile across Open/Recent, explicit ASS
conversion, embedded FPS bypass, startup cancellation/recovery and startup
accept/edit/save. It checks all events and raw millisecond field values against
independent literal PAL/NTSC oracles, original SUB bytes, complete cancellation
configuration, MRU, owned modal geometry and process lifetimes. No new observation
surface is added just to inspect selection: default index/request identity and
loaded-video CFR/VFR choices are component evidence; native labels, deterministic
keyboard selection and independent resulting timestamps prove the selected-rate
workflow.

Execution history below distinguishes failed attempts from accepted workflows.
## Retained failures and actual execution

No failed report has been replaced by a later success. The artifact root retains
both original and final source patches, all build/static-analysis logs, raw CTest
reports, worker reports, Controls requests, native receipts and captures.

| Execution | Actual result and diagnosis |
| --- | --- |
| Existing-API baseline red | SUB rejected by the ordinary extension gate; retained run `a1e08d7c3a914b1f82918327d8465ef2`, CTest exit 8. |
| Directed 1 | Workspace passed. Editor's exact-time oracle used the centisecond-rounding implicit `agi::Time` conversion; corrected to raw `GetMillisecond()` without changing expected values. Style Manager exposed a real new integration regression: translating the explicit reader's false into cancellation removed its established default-style offer. Restored its styles-only contract (introduced in `1eb77f4d46`), leaving ordinary document cancellation distinct. Both raw failures retained. |
| Directed 2 | All four MicroDVD model cases and Style Manager passed. The new bridge test incorrectly equated rethrown `exception_ptr` records; MSVC copies exception objects/records. Replaced this invalid oracle with exact final marker type, message and immutable shared-token identity, preserving error routing and no-selection assertions. |
| Directed 3 | Workspace and Style Manager passed. Three bridge cases passed; late-handler test failed because it checked the first callback batch, while `Executor::Post` forwards unexpected exceptions through a second main-queue callback. The original failure remains; the three-attempt directed budget is exhausted and another run requires authority. |
| Native invocation 1 | Nontrial build has no registered trial tests. CTest returned zero with “No tests were found”; zero app launches, not acceptance or a complete scene. Subsequent invocations require `--no-tests=error` and use the existing trial build. |
| Complete native scene 1 / invocation 2 | First four scenarios passed, then Recent's second FPS modal had a title but only one recycled list item and a zero-extent ancestor. Retained request 193 proves that list realization was incomplete. The existing five-second readiness wait now requires all eleven ordered labels and ancestor containment; native ownership and later full client geometry assertions remain strict. |
| Nontrial build 2 | Linker `LNK1116`, error 112 (disk full). Removed only regenerable incremental-link databases in the build tree, not binaries, symbols or failure artifacts. Subsequent final builds pass. |

The shared bridge's initial cancellation/error settlement race was found during
source review before native execution. Cancellation now settles the same reply
state; an already-settled error wins over a later stop, and an unexpected late UI
error is forwarded through the existing main-dispatch error path rather than
stored in an orphan reply. The deterministic late-handler case explicitly waits
for the worker to retire before throwing; the separate error-before-later-stop
case asserts the contract but is not independently deterministic old-code proof.

Final full C++ target: 2947 tests executed, 2925 passed and 22 skipped, exit 0.
Skipped renderer/Avisynth cases remain skipped; they are not MicroDVD acceptance.
Both trial and nontrial `AegisubGac` RelWithDebInfo builds pass. Every changed C++
translation unit receives separate-database clang-tidy; existing readability
warnings are retained and changed-line modernize/performance findings are checked
separately from included-header diagnostics.

## Accepted native composition and coverage limits

Complete native scene 2 (invocation `native-3`) passed the original CTest in
53.00 seconds, exit 0. Raw run `b917f80b5d56499e8b731a92c50519f7` has all nine exact
assertions, three distinct GUI processes with exit 0, two startup filename inputs,
one normally drained UIA client with exactly two dirty-prompt requests, and a
successful supervisor with no timeout. This consumes two of three complete-scene
attempts; the earlier no-tests invocation is separately retained, not counted as
a launched scene or a success.

| Requirement | Evidence |
| --- | --- |
| Open FPS cancellation retains dirty owner, invalid/pending state, caret, selection, history, MRU, complete configuration and source bytes | `EntryMicrodvdFpsCancelRetainsFullDirtyOwnerMruAndConfiguration` |
| PAL selection imports all multilingual events and independently specified raw millisecond frame boundaries | `EntryMicrodvdAcceptedPalFullEventsAndEveryRawFrameBoundary` |
| Explicit ASS conversion can cancel without loss, then writes all literal events without rewriting SUB | `EntryMicrodvdCancellableAssConversionPreservesSourcesAndFullDisk` |
| Actual Subtitle Recent reprompts and cancellation retains the complete owner | `EntryMicrodvdActualRecentRepromptsAndCancelRetainsCompleteOwner` |
| Recent alternate FPS changes every independent exact timestamp | `EntryMicrodvdRecentAlternateFpsChangesEveryIndependentTimestamp` |
| Embedded numeric FPS bypasses choice and adopts all content | `EntryMicrodvdEmbeddedNumericFpsBypassesChoiceAndAdoptsFullSource` |
| Startup cancellation preserves empty owner and persisted MRU/configuration, then ordinary ASS recovery works | `EntryMicrodvdStartupFpsCancelRetainsEmptyOwnerMruAndRecoversAss` |
| Startup acceptance adopts every fractional-FPS timestamp | `EntryMicrodvdStartupAcceptedFpsAdoptsEveryExactTimestamp` |
| Startup edit, ASS Save As, complete disk content and three normal process lifetimes compose | `EntryMicrodvdStartupEditAssSaveAndThreeNormalProcessesCompose` |

The parent inspected actual FPS and final ASS GPU captures. Modal receipts verify
PID/HWND/owner, disabled retained owner, actual client/DPI, full Controls bounds and
ancestor containment; resize evidence uses a fresh same-window snapshot. Key
binaries, production diff and raw native report/supervisor/CTest files are bound
by the small `native-acceptance.json` receipt, not whole-tree fingerprints.

Scope is Windows/MSVC RelWithDebInfo. Linux/macOS Gac hosts are not implemented or
tested here. Native uses the eleven no-video choices; loaded-video CFR/VFR and
configuration/catalog mutation during a pending choice are component/model
coverage, not claims of native real-video acceptance. External reload's current
settings/video snapshot policy is source-reviewed but not a separate native
scene. Destruction while a chooser is waiting is source-reviewed; explicit
Cancel Load, queued expiration and stop/wakeup have separate component cases.
Legacy wx cancellation behavior is preserved, not globally repaired. Matroska
track extraction and charset/recovery/drop/multiple-document ownership remain
separate missing consumers. Final component acceptance is recorded below.

## Final component acceptance

After directed 3 exhausted the original ceiling, the user explicitly authorized
one additional complete component combination. Directed 4 passed all three
original CTests, exit 0, total 39.83 seconds: `gacui_workspace_smoke` 29.58 seconds,
`gacui_editor_smoke` 5.02 seconds and `gacui_style_manager_smoke` 5.22 seconds. No
further production change occurred after the accepted native binary. The final
editor raw report `8fcb9a2d17dd4ba99b1ff6f3afcf8e10` contains 66 ordered PASS cases
and `STATUS passed`; this includes all eight new MicroDVD cases and all five
shared-bridge cases, not merely the truncated CTest console prefix.

| Requirement | Evidence |
| --- | --- |
| Embedded, standard and video CFR choices preserve independent exact boundaries and request/default semantics | `ModelMicroDvdHeaderImportRequiresExplicitAssSaveAs`, `ModelMicroDvdEmbeddedStandardAndVideoCfrFpsUseExactBoundaries` |
| Cancelled/invalid choices and foreign SUB never become an empty replacement owner | `ModelMicroDvdCancelledInvalidAndForeignSubNeverAdoptEmptyOwner` |
| Full defaults/catalog contents and VFR timing remain owned across changed configuration and reader reuse | `ModelMicroDvdSnapshotOwnsResolutionCatalogAndVideoVfrAcrossReuse` |
| Dirty owner, draft, caret, history, MRU and full configuration survive FPS cancellation | `EditorMicroDvdFpsCancelPreservesDirtyDraftCaretHistoryMruAndFullConfig` |
| Explicit Cancel Load releases waiting worker and owned modal | `EditorMicroDvdCancelLoadReleasesWaitingFpsWorkerAndModal` |
| Accepted video snapshot publishes only at guarded adoption; pending modal blocks commands/close | `EditorMicroDvdAcceptedFpsPublishesCapturedVideoSnapshotOnlyAtAdoption` |
| Pending draft commits only through explicit ASS conversion | `EditorMicroDvdSaveCommitsDraftThroughExplicitAssConversion` |
| Worker sees exact propagated handler failure | `WorkerChoiceHandlerFailureReturnsExactExceptionToWaitingWorker` |
| Expired queued owner and queued stop settle without UI | `WorkerChoiceQueuedOwnerExpirationSettlesCancelWithoutStopOrUi`, `WorkerChoiceQueuedStopWakesWorkerAndSuppressesLaterUi` |
| Cancellation cannot orphan a late UI failure or replace an already-settled error | `WorkerChoiceLateHandlerFailureSurfacesAfterWorkerCancellation`, `WorkerChoiceSettledHandlerErrorWinsOverLaterStop` |
| Styles-only FPS cancellation retains its existing default-style offer without document mutation | `StyleManagerImportAndClipboardUseOwnedChoicesAndOneTransaction` |

All failed directed runs remain failed in their original artifacts. The final
component budget is 4/4 including explicit additional authority; native remains
2/3 complete scenes plus the separate no-tests invocation. No retry budget was
reset, no case was removed and no time/timestamp tolerance was introduced.

A final post-green exact-file/changed-line clang-tidy aggregation identified three
new performance warnings in test code only (internal enum size, callback copy,
and diagnostic concatenation). Their equivalent cleanup changed neither product
nor assertions. The user separately authorized one targeted editor CTest, after
static analysis and build gates. `editor-final` passed 1/1 in 4.78 seconds, exit 0;
its raw report again contains all 66 unique ordered PASS cases and `STATUS passed`.
All seven changed C++ translation units have completed clang-tidy exit 0; no new
changed-line modernize/performance warning remains. Existing readability and
included-header warnings are not reported as a warning-free repository.

The final budget history is four complete directed attempts (three initial plus
one explicitly authorized), one separately authorized post-tidy editor-only run,
and two of three complete native scenes. All original failures remain retained.
`acceptance.json` binds the final editor report/binary and unchanged native-tested
production diff to the core, component and native results.
