# AegisubGac entry configuration and persistence

> Evidence availability: some historical artifact paths in this document are no longer present at their original locations. See the [validation artifact index](gacui-validation-artifact-index.md) for the checked paths and archive locations.

## Entry behavior

The GacUI process has two configuration modes. With no arguments it uses the
existing C++ `agi::Path` services and the platform's normal configuration
locations. On Windows, `?user` is `%APPDATA%/Aegisub`, `?local` is
`%LOCALAPPDATA%/Aegisub`, and `?data` is resolved beside the executable. The
[portable package](gacui-windows-portable.md) ships `?data/portable.txt`, which
selects `?data/profile` for `?user` and `?local`, with audio temporary files in
`?data/profile/temp`. The legacy portable layout with a root `config.json`
selects `?data` for `?user` and `?local`. Options and MRU are loaded from the
selected `?user` directory.

The root cause addressed here was that the Gac entry always created a temporary
`AutomationRuntimeProfile` and injected its path overrides, so its normal
startup never exercised the long-lived platform path services. Commit
`b1777b5a3` introduced that startup behavior. The entry now creates a profile
only when `--profile-dir <directory>` is supplied. This preserves the C++ path
services on ordinary launches while giving real-entry E2E runs a caller-owned,
isolated location.

For Automation trial builds, `--automation-port <port>` enables the local
control route and requires `--profile-dir`. The route is scoped to the
current process as `/Automation/AegisubGac-<PID>`. Invalid arguments fail
startup, and the process cannot silently fall back to the default user profile.
Profile directories are caller-owned and are retained after normal and failed
launches.

## Reproducing the real-entry E2E

Run from the repository root and use repository-relative build and artifact
directories. The runner creates its profile, a complete isolated Windows user environment, and
temporary directories under the selected artifacts directory; it does not
launch against the actual user's profile.

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-gacui-entry-trial/RelWithDebInfo/AegisubGac.exe `
  -ArtifactsRoot build-gacui/artifacts/entry-persistence
```

The scenario covers two normal launches that reuse the explicit profile,
configuration and hotkey persistence, MRU state, malformed/duplicate/out-of-
range argument rejection, and a no-argument portable-mode launch staged beside
a copied executable. The portable case verifies that an existing staged
`config.json` is loaded and persisted. This is coverage of normal path-service
selection and portable configuration; it is not a launch against a real user's
profile.

The base E2E drives the actual AegisubGac main window and its process-specific HTTP
route. It does not claim true Discord integration or Visual Tools support; the
separate `-VisualWorkflow` extension below covers a specific native Drag chain.
Validation results are retained in the bounded runner report and supervisor record.

## Preferences opening and actionable-layout readiness

The retained provider failure under
`build-gacui/artifacts/entry-observation-regression-subtitleproviderworkflow/`
failed before its first case: `Visible caption 'OK' was not unique (found 0).`
Requests 15 and 16 both contain exactly one Preferences window with the same
Controls identity and a positive 520-by-720 root. Each contains one OK, Cancel
and Apply label, but all three labels and their Button compositions have
zero-size bounds at `(7,36)`. The two Controls requests started about 1.125
seconds apart. There was no attempted OK click: semantic target lookup rejected
the zero allocation. The native inventory identifies the visible Preferences
HWND owned by the original disabled main window. The original instant has no
native client rectangle or screenshot; neither is inferred retrospectively.

### Root cause and correction

This is a **real-entry readiness-contract defect**, not evidence that a missing
caption, localization mismatch, coordinate offset or Preferences layout
algorithm caused the failure. Base opener commit `6134f79ce` introduced a
title/count-only predicate. The active visual/provider override in
`2471fe711` repeated it. That predicate accepted the first snapshot, while the
following click required positive child geometry that had not been established.

The framework's `GetOpening()` reports native visibility. Controls includes an
ordinary subwindow on that basis and serializes `GetGlobalBounds()` from cached
composition allocations. `DumpTreeAsync` queues serialization on the UI thread;
it is not a layout/render barrier. Native resize and render processing update
layout separately. The historical Controls values therefore faithfully expose
an unallocated footer; they are not a fabricated visible-caption observation.
The exact scheduler event delayed in that old run, and whether it would later
recover, remain unknown. No product or vendor change is justified by that gap.

Both openers now use `Entry-WaitPreferences`. One opening input is followed only
by bounded read-only observations. Before returning, the helper requires:

- one Preferences Controls window and one visible, enabled, same-process native
  HWND, owned by the actual disabled main HWND;
- stable Controls identity and native HWND throughout this opening;
- unique OK/Cancel/Apply labels with one actual Button ancestor each;
- positive label and Button allocations, completely contained in their own
  ancestor clip chains, the Controls window and the actual native client.

The observer reads the native client under a temporary per-monitor-v2 DPI
context, restores the original context in `finally`, and applies the existing
framework's integer native-size conversion. A Button is checked against its
ancestors, not against padded descendants surrounding its label. Foreign,
duplicate or replaced windows fail rather than being retried. Observation
failures remain errors. The original five-second wait, 40-ms read-only sampling
interval, three-second HTTP request timeout and finite scene deadline are
unchanged. There is no repeated opening/click, fixed startup delay, forced
layout or geometry tolerance.

### Bounded diagnostics and real-entry acceptance

The diagnostic budget was declared before launching: at most three entry
processes and four Preferences openings per process. All three launches and
their original failures are retained under
`build-gacui/entry-preferences-ready-evidence/` and the corresponding
`build-gacui/artifacts/entry-preferences-ready-diagnostic*` directories.

1. The first new native observer incorrectly read a DPI-virtualized client from
   the DPI-unaware PowerShell thread, then converted it again. It rejected
   completed layout and hit the unchanged five-second limit. This was an
   observation error in the new diagnostic, not a second product reproduction.
   The corrected per-monitor read obtains 650-by-900 physical pixels at 120 DPI,
   corresponding to the actual 520-by-720 logical client.
2. The second diagnostic observed zero footer geometry followed by fully
   allocated geometry in the **same HWND**, then completed six cases, including
   immediate clean and dirty/draft OK and font Apply/Cancel. A later Controls
   request after the Save As menu click timed out. The main process was alive;
   no native picker was in its failure inventory. That independent HTTP/native
   interaction failure remains **root cause unknown**, not fixed or reclassified
   as File.Replace 1175.
3. The final diagnostic added bounded CDB capture on failure before process
   disposal. It completed all eight cases and exited normally, so CDB was not
   invoked and no debugger stack or dump is claimed. Its first opening again
   records zero-size footer labels followed by allocated labels under the same
   HWND, plus the real Preferences final-composition image. This does not erase
   the second diagnostic's unrelated failure. No further diagnostic entry was
   launched.

The independent `-ObservationWorkflow` now requires these two cases before the
six mailbox/font/editing cases documented below:

| Requirement | Evidence |
| --- | --- |
| First real opening reaches actual native-contained footer targets, accepts OK immediately, and preserves clean full ASS/history in the same main/grid | `EntryObservationFirstPreferencesReadyAcceptsImmediateOk` |
| Reopen and immediately accept OK while retaining dirty Unicode history, pending End-time draft, complete ASS, selection and UTF-16 bookmark | `EntryObservationReopenedPreferencesOkPreservesDirtyDraftHistory` |

`preferences-readiness.jsonl` retains each sampled Controls sequence, native
HWND/owner, DPI, physical/logical client, footer allocations and ancestor bounds.
The original full Controls responses remain available beside it. The evidence
directory also contains the original-failure replay (old title predicate true,
new geometry predicate false on both snapshots), source/runtime identity,
build logs, diagnostic analyses, independent review resolution and run index.
The final immediate-OK cases queue input directly from the opener's returned
Controls tree, without a capture or another Controls snapshot in between. In
the final scene, sequence 9 rejects `(7,36)-(7,36)`, sequence 10 accepts the
allocated footer in the same HWND, and sequence 11 queues the actual OK click.
The dirty/draft reopening similarly accepts sequence 29 and clicks at 30.
The Preferences capture belongs to the later font-edit opening, not an
incidental settling step before the immediate-OK checks.

The tested native runtime was rebuilt from committed product source
`52d1f7a39`, not reused from the older frozen grid runtime. Configuration is
Windows x64 `RelWithDebInfo`, Automation trial and CSRI enabled, at 120 DPI
(125%). `runtime.json` binds the executable to its key binary fingerprint and
build log. This task changes only the client scripts and documentation; no
C++ source, product behavior, option defaults or vendor files change. The
final helper also has an independent source review with its ancestor-ownership
finding corrected before final validation.

| Actual runner scene | Result | Worker duration |
| --- | --- | --- |
| `-ObservationWorkflow`, final returned-tree immediate OK, font/draft/history, continued editing, full save and normal exit | **8/8 passed** | 20.685 s |
| `-SubtitleProviderWorkflow`, actual provider/render/edit/save/restart chain | **12/12 passed** | 49.785 s |
| `-VisualWorkflow`, existing visual/edit/save/restart chain | **24/24 passed** | 66.315 s |
| Base entry persistence | **31/31 passed**, including 13 expected CLI startup rejections with exit 2 and no visible window | 63.843 s |
| `-GridWorkflow` | **Failed after 8/10 cases**; not rerun unchanged | 34.604 s |

The grid failure occurs after the complete Save As/history case, on returning
from another document to the saved ASS. Its fresh `grid-58-saved-reopened.json`
already reports the correct document path, event list and 320 rows, but the
native body and `grid.fields.body.text` still contain the earlier text without
the appended Unicode, and the body is disabled. Controls 270/271 agree with
that body. The existing path/row-count wait has returned before the expected
editor state is available. There is no Preferences opening at this boundary.
Whether this represents a transient incomplete document binding or a product
defect is **not established**; its root cause remains outside this fix. The
failure, full state and original requests remain indexed, and the scene is not
repeated to replace it with a green result. Consequently, **the related
regression batch is not all green** even though the focused Preferences
acceptance and the other three final regressions passed.
That is the historical Preferences-closeout result; the subsequent binding
investigation below resolves this grid test's insufficient readiness boundary
without replacing or removing the failed run.

All eleven task runs, including three diagnostics, pre-review checks and final
checks, are retained in `run-index.json`. Review-driven final validation is
separate from the diagnostic budget; no fourth diagnostic entry was launched.
No failures were removed, deadlines widened or assertions weakened. The
independent File.Replace 1175 stability issue remains reproduced with unknown
root cause and untouched. Other platforms and DPI settings, arbitrary native
window races, and the separate document-binding/HTTP failures are not claimed
validated or fixed. No full C++ unit gate or clang-tidy run is claimed for this
script-only change.

## Retained Save As HTTP timeout: bounded phase investigation

The Save As HTTP failure retained from the Preferences-readiness batch is
**unresolved**, not a repaired save defect or an established test-readiness
defect. In `build-gacui/artifacts/entry-preferences-ready-diagnostic2/`, menu
input request 99 is followed by Controls request 100, which hits the existing
three-second HTTP timeout. The destination is absent and the original main
window remains visible, enabled and dirty. The failure inventory has no visible
native picker, but does not establish whether that picker previously opened
or whether its native API had returned. There is no failure-time stack or dump.

An earlier retained Controls timeout in
`build-gacui-preferences-validation/artifacts/entry-external-conflict-fixture/`
also follows the Save As menu operation (requests 228/229). Its already-existing
saved file cannot establish the outcome of the later failing operation.
Neither retained snapshot establishes a common root cause. Historical/current
`Entry-Picker` function-body comparison in
`build-gacui/entry-save-stability-triage/http-boundary-source.json` establishes
that the observation failure's Controls request follows the picker helper,
rather than proving that the picker never opened.

A separate investigation based on `7eda1f659` predeclared a maximum of **two
diagnostic launches**, with no new File.Replace runs. Temporary read-only
instrumentation recorded the native dialog call/return, editor Save entry,
document SaveAs entry, staging write, rename, saved-signal return and final
editor refresh. The isolated runner retained the original HTTP and scenario
timeouts and would capture owned-process CDB thread stacks and a dump before
disposal on failure. It added no product fallback, input retry or settling delay.

| Actual diagnostic scene | Result | Worker duration |
| --- | --- | --- |
| Existing `-ObservationWorkflow`, including font Apply/Cancel, Unicode history, timing draft, Save As and continued editing | 8/8 cases, normal exit; timeout not reproduced | 19.821 s |
| Distinct existing `-VisualWorkflow`, including real media, Drag, full ASS save/history and cross-process continued editing | 24/24 cases, both normal exits; timeout not reproduced | 59.359 s |

These are **instrumented diagnostic results, not acceptance of a fix**.
The second scene's native accept-call return precedes the native dialog API
return by about 31 ms for the accepted recovery save, and the destination is
still absent at accept-call return. Thus native button-input completion is not
save completion. The observed successful recovery save then reaches staging,
rename and the final editor refresh; its tick values do not establish
zero-duration file operations. This timing evidence does not explain the
retained three-second stall and does not justify changing a readiness predicate
or increasing the HTTP timeout.

The complete plan, exact case names, request/response counts, phase records,
runner, instrumentation patch and matching diagnostic executable/PDB are
indexed under `build-gacui/entry-save-phase-investigation/`; raw runs are under
`build-gacui/artifacts/entry-save-phase-diagnostic1/` and
`build-gacui/artifacts/entry-save-phase-diagnostic2/`. Both runs had empty
failure inventories, so CDB was not invoked and no dump was generated. All
owned target processes exited. Temporary source instrumentation was removed
and the original native target rebuilt; no product or test-contract fix is
included. `conclusion.json` retains null root-cause and introducing-commit
fields, and `restored-runtime.json` distinguishes the rebuilt uninstrumented
runtime from the diagnostic runtime. The restored runtime was not launched
again to obtain another passing result.

The two-launch budget is exhausted. Further work needs new failure-time
evidence that distinguishes native-dialog teardown, save execution, UI queueing
and HTTP response delivery, not another unchanged successful replay. The
independent managed ExternalChanges `File.Replace` 1175 remains reproduced
with an unknown root cause; this investigation neither reruns nor resolves it.

### Opt-in failure capture and correlated follow-up

The follow-up based on `912c22feb` retained the preceding attempts and declared
three additional diagnostic launches or 900 seconds of cumulative scenario
runtime, whichever came first. All three launches were used, totaling about
113.438 seconds; none reproduced the original Save As HTTP timeout. This does
not change its unresolved status or establish an introducing commit.

The entry runner now accepts an optional `-FailureDebugger` executable. For
example, when CDB is available on PATH:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-gacui-entry-trial/RelWithDebInfo/AegisubGac.exe `
  -ArtifactsRoot build-gacui/artifacts/entry-save-with-failure-capture `
  -ObservationWorkflow -FailureDebugger (Get-Command cdb.exe -ErrorAction Stop).Source
```

On scene failure, the runner preserves the original error and script stack,
then captures the owned live process before native-window inventory or disposal.
It does not send another HTTP request or repeat application input. The collector
checks the executable identity, records process/start-time and last request
sequence, and retains all-thread stacks, matching-module information, debugger
output and a full dump. A completed capture requires a zero debugger exit,
the dump file, the debugger's complete-dump marker and its detach marker;
file presence alone is insufficient. Capture errors remain secondary to the
original scene failure, including failure to write the script-stack artifact.

The capture budget is at most 45 seconds, further bounded by the supervisor's
absolute monotonic deadline with a three-second reserve. That deadline is passed
to the worker before its setup, rather than inferred from a later worker clock.
Existing request, worker and supervisor timeouts are unchanged. `-pd` protects
against normal debugger-exit termination of the target; it is not a claim that
a forcibly interrupted collector always leaves the target runnable. An
interrupted collector reports unknown target execution state and leaves final
cleanup to the session owner, without resume, application-input or capture
retries. The credential-bearing `-LiveDebug` combination is rejected. Dumps are
local, potentially sensitive runtime artifacts, not files to commit or upload.

Request start/response records now include monotonic elapsed/tick timestamps.
The response timestamp is taken after the body is received and before writing
the response artifact; the interval also includes pre-request logging/window
validation, so it is not a pure network-latency measurement.

| Actual follow-up launch | Result |
| --- | --- |
| Observation workflow with an explicitly injected failure after independently verified Save As | Expected failed scene, six completed cases; original error preserved, CDB dump/detach completed before inventory. This is collector integration validation, not a reproduced product failure. |
| Existing real-media visual workflow with correlated save/HTTP records and failure capture armed | 24/24 cases, two normal exits, 60.435 seconds; original timeout not reproduced. |
| Observation workflow with request-ID-correlated CDB HTTP tracing | Seven cases completed, then **failed** at the original five-second process-exit wait; it is not an 8/8 pass. All 133 client requests received responses. |

The native trace resolves the actual built HTTP adapter and optimized lambda
against the matching PDB, without editing vendor code. Its 861 phase events
bind 132 native request IDs to the sequential client requests after bootstrap:
83 Controls and 49 IO requests, each with its complete expected phase chain and
zero native send status. Controls sequence 103, immediately after Save As
acceptance, reached queue, UI callback, dump completion and successful native
send, with a recorded inclusive client-observation interval of 140 ms. That
diagnostic interval includes response-artifact handling; the final recorder
separates that boundary. These are observations from
this debugger-influenced run, not evidence about the old failure's phases.

That trace's exit failure belongs to the diagnostic setup: CDB's default final
image-run-down breakpoint was not disabled. The process later reported exit 0,
but the scene remains failed. The retained trace setup now uses `-G`; its final
breakpoint behavior was verified on an owned native fixture, not by rerunning
the Aegisub scene beyond its budget. The final-breakpoint option is documented
in [Microsoft's CDB command-line reference](https://learn.microsoft.com/en-us/windows-hardware/drivers/debugger/cdb-command-line-options).
Separately, an abnormal-collector fixture
failed a stronger expectation that killing CDB at its attach breakpoint would
permit normal target completion. A bounded diagnostic confirmed that target
remained live, even after another diagnostic attachment, until owner cleanup.
That failure is retained: no automatic resumption is promised or implemented.

`build-gacui/entry-save-correlated-investigation/` retains the plan, launch
ledger, injected-capture validation, native phase/request bindings, trace-exit
failure, abnormal-detach failure, review resolutions and final collector
validation. The final collector's complete dump/detach/correlation behavior was
verified on an owned hidden native fixture; the completion-marker truth table
also rejects incomplete output despite a zero exit and existing file. The
normal capture, absolute-deadline rejection, stack-write-error preservation and
final-breakpoint checks have separate evidence from the failed forced-detach
probe. No aggregate all-green regression claim is made.

Temporary C++ phase instrumentation was removed and the unchanged product target
rebuilt. No product/readiness fix is included, no File.Replace runs were added,
and no further dedicated Aegisub reproduction was launched. The diagnostic runs
preceded the final collector hardening; a final full application rerun is not
claimed. The opt-in collector can accompany subsequent ordinary real-entry
validation so a naturally recurring timeout has a retained failure-time stack.

## Real-entry long-document and adaptive-grid workflow

The independent `-GridWorkflow` mode runs the real entry with one profile,
window and grid instance. It carries a 320-row Unicode ASS through offscreen
maxima deletion/history, native multirow actor/style edits, a genuine timing
draft, manual splitters, bounded resize and font/time-format changes, normal
Save As, full saved-history traversal, document replacement/reopen and further
Unicode editing/Save/normal exit. The runner requires ten exact ordered cases,
an explicitly empty failure inventory and one normal process exit.

The [grid acceptance record](gacui-grid-column-layout.md#real-entry-workflow-acceptance)
contains the case matrix, reproduction, source-bound final results and raw
evidence, including the reproduced numeric-label clipping correction and an
font-sequence observation, subsequently diagnosed below. The new read-only `grid`
observation scope is opt-in; existing observation clients remain compatible.
This scene adds neither column-width persistence across processes nor save
exception branches. The old twenty-four-case save/recovery and twelve-case
provider chains remain independent regressions, not ever-growing grid cases.

### Document replacement and editor-binding readiness

The Preferences-closeout grid failure retained under
`build-gacui/artifacts/entry-preferences-ready-grid/` occurs after eight complete
cases, on returning from `other.ass` to the saved 320-row document. The model
already exposes the correct path, events and clean history, but the actual
body still contains the preceding document's text without the appended Unicode,
and the body/metadata controls are visually disabled. Controls 270/271 agree
with the field readback. This was not evidence of a corrupted saved ASS.

Commit `11e82ac281` introduced the workflow's insufficient precondition:
`Grid-Wait` accepted `!document.loading` plus the target path and row count,
then immediately asserted the native body/bookmark. Those conditions describe
model availability, not a completed, editable native binding.

The product source explains why these are different boundaries:

1. `SubtitleLoader::Start` posts its completion to the UI thread and clears its
   parsing busy flag before invoking the consumer. `IsLoading()` does not
   promise completion of consumer UI binding.
2. `EditorWindow::Open` calls `document.Adopt`, which publishes the incoming
   path/events/selection and emits document notifications before the explicit
   grid refresh and body reload.
3. `SubtitleGrid::RefreshDocument` updates its provider/view/selection, then
   invokes `SelectionChanged`. The editor calls `LoadEditor` with the full
   `document.ActiveText()`, restores timing/bookmark state, and refreshes input
   enablement through `RefreshState`/`RefreshMetadata`.

This consumer chain is synchronous within the posted completion, not a newly
discovered background editor-binding job. The exact framework/native reentry
that let an intermediate or internally mixed observation become visible was
not established. In particular, the observer captures grid/editor data before
the document/ASS fields, so a torn observation must not be ruled out merely
because both were serialized on the UI thread. No product defect is inferred
from that unresolved scheduling detail.

Two diagnostic entry launches were used against a predeclared maximum of three,
with one replacement/return cycle per process:

- Diagnostic 1 preserved the original input sequence and continued only fresh,
  read-only observations under the existing wait budget. At workflow sequence
  58, the old predicate was true but the body was stale and disabled. At 59,
  the same process/window/grid/path and document revision 28 had the exact new
  body and enabled controls, without intervening input or a new document edit.
  The observation times were 342 and 697 ms into this wait; these are sample
  times, not a measured 355-ms binding latency. The remaining editing,
  Undo/Redo, full save and normal exit completed, giving ten cases.
- Diagnostic 2 temporarily recorded before/after binding state and captured
  UI stack addresses around grid observation. All 64 observations had equal
  before/after binding state, and the saved return was already ready in its
  first sample. That does not disprove the earlier intermediate/torn state.
  Conditional noninvasive CDB symbolization/failure capture was prepared but
  not triggered; no debugger stack or dump is claimed. The observation-only
  header patch and matching diagnostic EXE/PDB are retained as evidence, then
  removed from the final source and runtime. No third diagnostic was launched.

The confirmed correction belongs to the **test readiness contract**. There is
no demonstrated permanent product binding failure in these runs. The grid
scene now uses `Grid-WaitDocumentBinding` at initial load, replacement and saved
return. It requires the requested document and row count, a stable revision,
active row and row identity, enabled body/actor/style/end controls, full body
and metadata matching the active ASS event, and one matching visible native
multiline document. The original owned native main HWND must also be enabled.
The existing process/window/grid identity checks still apply.

The independent fixture/edit oracle runs immediately after this boundary;
matching a wrong model and wrong editor cannot make the scenario pass. Clean
history, saved checkpoint, columns, complete ASS and UTF-16 bookmark assertions
remain unchanged. Missing/duplicate native identities and unprompted revision/row
changes fail visibly. The helper sends no input and adds no sleep, forced
layout, filename retry or geometry tolerance. It retains the original nominal
20-second polling budget, checked between completed observations, plus the
existing finite request/scene/supervisor limits; it is not represented as a
strict 20-second wall-clock return guarantee.

| Requirement | Existing exact case evidence |
| --- | --- |
| Initial long document is actually bound and usable before grid interaction | `EntryGridLongDocumentAndOffscreenMetadata` |
| Other-document replacement and return preserve same grid, reset history/bookmark and recompute automatic columns with the correct native body | `EntryGridReplacementAndReturnRecomputeAutomaticColumns` |
| Immediately continue Unicode editing, Undo/Redo, full Save and normal exit after the return | `EntryGridReopenedUnicodeUndoRedoSaveAndNormalExit` |

Raw evidence is retained under `build-gacui/entry-binding-ready-evidence/` and
`build-gacui/artifacts/entry-binding-*`. `binding-transitions.jsonl` records the
diagnostic's old-predicate versus actual binding state. Final runs retain
`document-binding-readiness.jsonl`, full workflow observations, Controls,
images, saved ASS, profile and supervisor records. The offline replay rejects
the original stale/disabled sample and accepts the naturally settled sample
using the final predicate. Neither diagnostic result substitutes for the
uninstrumented, final-source acceptance.

The final uninstrumented run again exposed the intermediate state rather than
merely missing it: initial-load sequence 1 was rejected and 2 accepted; saved
return sequence 59 was rejected and 60 accepted. Both saved-return samples
retain the same document revision/active-row identity, native main and grid,
with the main HWND enabled in both. The editor fields and native body change
from disabled/stale to enabled/correct before the helper returns. The original
immediate body/bookmark assertion then passes, followed by genuine further
Unicode editing, Undo/Redo, complete Save and normal exit. Thus the prior
failed boundary is exercised and excluded by the new contract, not hidden by
an incidental capture or a successful unchanged rerun.

Final validation used the restored, uninstrumented product/observer sources at
`21a97296d`, Windows x64 `RelWithDebInfo`, Automation trial and CSRI enabled,
120 DPI (125%). The native entry was rebuilt after removing the temporary
observation patch. Its key binary identity, source patch, all seven task runs,
supervisors and exact cases are indexed in the binding evidence directory.
Each final scene ran once and exited normally:

| Actual final runner scene | Result | Worker duration |
| --- | --- | --- |
| `-GridWorkflow` | **10/10 passed** | 37.765 s |
| `-ObservationWorkflow` | **8/8 passed** | 19.665 s |
| `-SubtitleProviderWorkflow` | **12/12 passed** | 50.520 s |
| `-VisualWorkflow` | **24/24 passed** | 66.590 s |
| Base entry persistence | **31/31 passed**, including 13 expected CLI rejections with exit 2 and no visible window | 64.232 s |

The final patch changes only this scenario's readiness and these documents;
product and observation-producer code remain unchanged. Independent source
review found no actionable issue in the predicate/oracle split, native owner
check or original finite polling budget. Other platforms/DPI settings and the
exact reentry mechanism are not claimed verified. The older independent
Save As HTTP timeout and reproduced File.Replace 1175 stability issue remain
root-cause-unknown records, not repaired or erased by these passes. There are
no new save-exception branches, column-width persistence, visual tools or
vendor changes, and no full C++ unit gate/clang-tidy result is claimed for the
final script-only patch.

## Observation mailbox ownership after font Apply/Cancel

The unexpected **Unsaved subtitle changes** dialog retained from the grid batch
is an observation-protocol defect, not a demonstrated font Apply/Cancel product
defect. Commit `2471fe711` introduced both sides of the incompatible lifecycle:
the trial entry atomically replaces `workflow.result`, while its client keeps
opening that same previous result during the next request's publication window.
The grid observer later reused this behavior.

### Trigger chain and evidence

The original `d660ff7d...` failure retains a successful published sequence 37
and a **complete, successful sequence 38** in `workflow.result.tmp`, already
reporting the applied font size 20. Thus the font application and observation
construction finished; the next publication did not. That original artifact
does not contain the native publication error code or a debugger stack, and
those missing fields have not been invented retrospectively.

One controlled real-entry reproduction held the old result open using the
original `File.OpenRead` sharing contract across native font Apply/Cancel and
the next observation. It reproduced the HTTP timeout and the exact owned
unsaved dialog. Noninvasive CDB with the matching frozen executable/PDB showed
`EditorWindow::ConfirmDiscardChanges`, the editor's `WindowClosing` callback,
native `BeforeClosing` and `MessageBoxW` on the UI thread. This is a real main
window close transaction, not Preferences Cancel asking to discard the file.

The source completes the chain: failure of the observer's `MoveFileExW`
publication throws; the existing trial capture timer catch reports the failure
and calls the main window's `Close`; a dirty document then legitimately enters
its normal unsaved-changes confirmation. The native modal blocks Controls
service progress, causing the client's original three-second request timeout.
The ordinary UI font consumer, Cancel handler and ASS writer are unchanged.

A separate bounded native filesystem experiment reproduced failed
`MoveFileExW(REPLACE_EXISTING | WRITE_THROUGH)` publication with an open old
result and successful publication with no reader. The observed error was **5**,
not an inferred 32 or 1175. A predeclared two-by-four matrix also rejected a
sharing-only candidate: on the tested NTFS volume, adding delete sharing did
not make replacement of the open destination succeed. The final correction
therefore fixes ownership, rather than relying on broader sharing flags,
retries or ignoring publication errors. These are observation-file probes,
not new ASS-save failure branches.

That experiment concerns replacement while an old destination is open. It
does not cover opening the newly renamed result before the publisher closes
its native rename handle; that separate reader contract is described below.

### Corrected single-consumer handoff

`Entry-SubmitWorkflowObservation` is shared by the visual/provider and grid
clients. Before publishing a new request, it reads and closes the completed
previous result, verifies its sequence/process/window identity, and consumes
that mailbox file. A result left by the preceding process is accepted only
when that exact PID has a recorded normal exit; a live/unknown foreign owner
is rejected. Only then does it publish the next request. Once a result
appears, the client requires the exact current sequence; a stale or foreign
result now fails immediately instead of being polled while the producer tries
to replace it. Each accepted observation is still archived as case evidence.

The handoff is the same ownership principle already used by native capture
requests: one outstanding request, no old mailbox reader during publication,
and no partial result accepted. It is not an extra delay, a retry, a swallowed
error or a change to save/close protection. `workflow-handoffs.jsonl` records
the retired sequence and actual result-path absence before every request.
The trial producer's fail-fast publication and shutdown policy remain intact.

### Fresh-result reads during native rename completion

The EDIT-08 affected-regression run completed nine cursor-split cases, then
failed in `Grid-Observe` while opening the current `workflow.result` with
`ReadAllText`: Win32 sharing violation 32. The target was still alive and was
subsequently terminated by failure cleanup, not a normal exit. Commit
`2471fe711d` introduced this atomic-publisher/reader pairing; `0222bebc2`
corrected the old-result handoff but retained the fresh-result reader.

A Windows rename can expose the new name while its internal `DELETE` handle
is still open. The result is complete, but an otherwise valid reader must
permit delete sharing to coexist with that handle. Microsoft documents this
ordering in [Renaming a file is a multi-step process](https://devblogs.microsoft.com/oldnewthing/20211022-00/?p=105822).
`Entry-ReadWorkflowObservation` uses read access with
`FileShare.Read | FileShare.Delete`, without write sharing, and disposes the
reader and stream before handoff. All seven mailbox reads share this helper;
their JSON depth, sequence/process/window/native-main guards and
retire-before-submit ownership remain unchanged. No retry, delay, producer
error suppression or timeout increase is added.

The deterministic `gacui_workflow_mailbox_contract_smoke` extracts the actual
`Grid-Observe` and handoff functions. It closes the writer, performs a real
Win32 rename primitive and retains its `DELETE` handle. Before the reader
change, `WorkflowResultReaderAllowsPublishedResultDuringRenameDeleteWindow`
fails with error 32; afterward it reads the exact owned multilingual JSON.
`WorkflowResultReaderClosesNativeStreamsBeforeOwnedResultHandoff` checks
exclusive reopening, exact next-request contents and unchanged ownership
receipts. This is a controlled rename-primitive experiment, not a direct
trace of `MoveFileExW` internals. Red, fixture-failure and green receipts are
retained under `build-gacui/artifacts/edit08-frame/mailbox-{red,green}/`.
The first green attempt exposed an uninitialized variable-size rename-fixture
buffer; its failure is retained, and the fixture now supplies explicit UTF-16
termination and the exact byte length without loosening assertions.

That result-reader correction alone did not explain or repair the separate
frame-workflow native fail-fast. The subsequent request/close investigation
below establishes a reproducible causal chain; native frame acceptance and
affected workflow reruns remain separate evidence.

### Request rename, accepted close and queued Controls lifetime

The request side had the same Windows publication boundary as the result
side: `Entry-SubmitWorkflowObservation` closes a complete temporary file and
renames it to `workflow.request`, but `ProcessWorkflowRequest` opened the
visible name with `std::ifstream`, which does not grant delete sharing.
Commit `2471fe711d2bdff53ec31587d21d4120a9023f3a` introduced that producer,
reader and timer hook together. A retained publisher `DELETE` handle is
compatible with the immutable complete request, not an incomplete-write
condition and not a reason to retry.

The failure has two owning boundaries:

1. The request open fails before `consumed` becomes true. The observer
   rethrows; the entry timer catches, stops itself, reports the read failure
   and calls `GuiWindow::Close()`. A dirty document can first show its real
   unsaved-changes modal, starving queued HTTP observations. A clean document
   proceeds to native destruction.
2. HTTP shutdown originally occurred only in the scope guard after
   `GuiApplication::Run()` returned. That ordering was introduced by
   `6134f79ce73b0e0b74320d1ca48d921ad74ef73d`. Native dispatch destroys the
   window and clears its native host, then executes queued async tasks before
   the run loop returns. An already queued Controls task can therefore call
   `DumpControlTreeInternal` while the application still exposes its main
   `GuiWindow`, but that window has no native host. `GetNativeWindowId`
   correctly rejects the null host with `vl::Error`; the HTTP callback's
   catch calls `std::terminate()`, reaching `ucrtbase!abort`, exception
   `0xC0000409`, subcode `7` (`FAST_FAIL_FATAL_APP_EXIT`). It is not evidence
   of stack-cookie corruption or stack exhaustion.

The frozen executable/PDB pair has CodeView GUID
`DD829407-5B3C-43CF-9393-03130A30857D`, age 124. The controlled experiment
under `build-gacui/artifacts/edit08-frame/request-rename-diagnostic/controlled-queue3/`
retains the exact publisher receipt, CDB transcript and two `/ma` dumps. CDB
reports one unreadable mapped page, so these are not a claim that every
address was captured. It publishes one real renamed request while retaining its `DELETE`
handle, stops at the timer's actual read-error report, freezes only the UI
thread, admits one real Controls HTTP request, observes its async enqueue,
then resumes the UI. The same process records native `Destroying`, a null
native argument from the queued MainWindow dump, the HTTP catch's terminate
caller and the final fatal exception. Debugger scheduling is intentional;
application data and exception handling are not patched. The separate clean
no-post-fault-Controls experiment also records the read failure and exit 2.
Read-only inspection of the matching null-native dump binds the application
main window to the observed `Destroying` interface subobject, with
`calledDestroyed == true` and `hostRecord.nativeWindow == nullptr`; it is not
an assumption inferred only from a hidden or disabled window.

Every unsuccessful diagnostic remains a failure: sandbox desktop denial,
proxy-enabled client transport failure, exclusive CDB-log read, duplicate
debugger pipe and the automated terminate-marker deadline are retained.
The last experiment's orchestration receipt is not rewritten as a pass;
its `recovery/` logs record continuation of the same stopped process, not a
new scene attempt. The original frame attempt's smaller dump independently
has the same null-native/HTTP-terminate signature, but cannot retrospectively
prove which request publication triggered it. This distinction is preserved
rather than claiming that the controlled interleaving traced historical
rename internals.

The minimal repair grants read/write/delete sharing to the Windows request
open, keeps the bounded 129-byte read and closes its RAII handle before
consuming the path. Other open/read failures still propagate with the native
error; malformed consumed requests still return their explicit failed result.
There is no retry, delay, exception suppression or timeout increase.

The entry also stops HTTP at `WindowReadyToClose`, after cancellation is no
longer possible but before native destruction. `WindowDestroying` is the
last pre-detach fallback, and the original scope guard remains the exceptional
exit fallback. The same idempotent stop cancels queued reads using the
framework's existing stopped gate; event connections are detached while their
captured owners remain alive. Canceling an unsaved-changes prompt does not
stop the service. No invariant in the framework is weakened.

The real observation scene adds
`EntryObservationRetainedDeleteRequestPreservesDirtyDraftAndFreshControls`
and `EntryObservationCancelledCloseKeepsHttpAndCompleteEditorState` to its
exact ordered inventory. They retain the publisher handle through a genuine
native observation and fresh Controls response, compare complete source,
draft/history/bookmark state, continue an ordinary handoff, and cancel an
owned native dirty-close prompt before continuing the same session.

The post-fix `gacui_entry_observation_workflow_http_smoke` completes all ten
ordered cases, no failures and one typed normal exit. Its native directory is
`build-gacui-preferences-validation/artifacts/entry-observation-workflow/gacui-entry-persistence-ea7b881ea53248a6a7da2e43a28a43fe-profile Ω space/`.
The retained-DELETE receipt records the same process/window and sequence
`6 -> 7`, the still-open publisher handle, consumed request and unchanged
complete editor state. The canceled-close native/UIA receipt and subsequent
observation retain the same owner, pending draft and history. The five-test
focused CTest report is `artifacts/request-fix-focused.xml` in that build
tree. Native result files, rather than the wrapper's shortened stdout, record
34 document, 40 editor, 15 media-command and 52 workspace cases. This Windows
x64 / RelWithDebInfo evidence is not Linux/macOS or other-DPI acceptance.

A separate single post-fix queued-close diagnostic retains its **failed**
overall receipt under `request-rename-diagnostic/controlled-close-green/`.
It freezes the UI at an already accepted close, queues one real Controls
request, then observes `StopWindowsHttpAutomationService` before native
`Destroying`, with no null-native or terminate breakpoint before the process
ends. Its copied diagnostic helper incorrectly calls the finite native wait
with a zero-millisecond budget, so it fails to record a native exit code.
This is useful stop-ordering evidence, not a passing E2E or an independently
recorded normal-zero exit. It is not rerun to manufacture a green receipt.
The ten observation cases do not deterministically schedule this race;
normal-zero exits are established by their own formal workflow receipts.

### Real-entry acceptance and bounded diagnostics

The independent `-ObservationWorkflow` scene retains dirty Unicode/non-BMP
history and a genuine End-time draft through native font Apply/Cancel, then
checks Cancel-only configuration preservation, continued editing, Undo/Redo,
normal Save As/Save and normal exit. At the mailbox closeout it required these
six exact ordered cases; the readiness closeout above prepends two more,
and the request/close closeout adds the two explicit cases above:

| Requirement | Evidence |
| --- | --- |
| Real dirty history, pending timing, complete ASS and UTF-16 bookmark | `EntryObservationDirtyDocumentAndOldSnapshot` |
| Apply font 15, Cancel Preferences, receive a fresh result in the same main/grid without losing draft/history | `EntryObservationFontApplyCancelUsesFreshHandoff` |
| Retire the prior sequence before the next request, preserve an independently archived old snapshot and read the fresh live mailbox | `EntryObservationRetiredSnapshotAndFreshMailboxStayDistinct` |
| Cancel a further unapplied font edit without changing applied font, profile bytes or editor state | `EntryObservationCancelOnlyPreservesDraftAndProfile` |
| Apply retained timing, save full ASS, continue Unicode editing and Undo/Redo/Save without premature disk changes | `EntryObservationContinuedEditUndoRedoSave` |
| Normal process exit, final complete ASS and original input byte preservation | `EntryObservationNormalExitAndSourcePreservation` |

The final fixed scene passed **6/6 in 18.110 seconds**, with supervisor exit 0,
no timeout and one normal entry exit. Raw evidence is under
`build-gacui/artifacts/entry-observation-accepted-observationworkflow/gacui-entry-persistence-1fc62119d4ab461cbe6127c619bf2e50-profile Ω space/`.
It includes the mailbox trace, retired snapshot, sequenced grid observations,
native Controls/input/capture records and complete saved ASS snapshots.
The evidence index is `build-gacui/entry-observation-evidence/acceptance.json`.

| Related regression | Actual result |
| --- | --- |
| `-GridWorkflow` | 10/10, 40.277 seconds, normal exit |
| `-VisualWorkflow` | 24/24, 63.015 seconds, two normal exits |
| `-SubtitleProviderWorkflow` | 12/12, 50.225 seconds, two normal exits |
| Base entry | 31 recorded cases, 57.992 seconds, normal exit including the portable branch |
| `-GridFont` | Complete existing font scenario, 24.417 seconds, normal exit |

The final mailbox traces contain 14, 64, 83 and 77 requests for the new,
grid, visual and provider chains respectively, with no old result present
before any next request. The two restart chains each include one explicitly
verified exited-owner handoff, not an allowance for arbitrary foreign PIDs.

The diagnostic budget was **three entry launches**, with no reset or unforced
repeat-until-pass loop. Launch 1 reproduced the defect and captured CDB stacks.
Launch 2 failed before its first case because live debugger attach delayed a
Controls request. Launch 3 reached the dirty-state case but its debugger-log
reader conflicted with the live log writer; its readiness barrier expired.
A same-PID continuation found that target already gone and did not launch a new
target. Those two debugger-instrumentation failures remain failures, not product
reproductions or passes. No further diagnostic entry was launched. The rejected
sharing-only experiments and all debugger logs also remain in the evidence
directory; the later acceptance is a distinct post-correction run.

An intermediate visual regression reached 19 cases and then rejected the
preceding normally exited process's final result. The first identity guard
was too strict for the existing shared-profile restart contract; the final
guard above preserves that boundary while still rejecting unknown owners.
An intermediate provider run stopped before its first case because Preferences
had no visible `OK` caption at the sampled readiness point. That separate
readiness failure is retained and is not claimed fixed by mailbox ownership;
its later investigation and correction are documented in the readiness section
above.
After the protocol correction the complete final provider chain passed; it
does not prove that the earlier readiness observation cannot recur. The first
six-case pass (18.272 seconds) and earlier regression results remain indexed,
rather than being substituted for the final source-bound batch.

Related regressions use the same frozen Windows x64 `RelWithDebInfo` runtime
from the parent grid batch and the corrected client scripts. No C++ source or
binary was changed for this fix; concurrent product edits in the working tree
are excluded from its validation and commit. The tested environment is 120 DPI
(125%); other platforms, DPI settings and arbitrary multi-consumer access to
this single-consumer trial mailbox were not validated. The independent
`File.Replace` Win32 1175 issue remains outside this correction, reproduced with
unknown root cause.

Reproduce from the repository root with the configured trial entry:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/AegisubGac.exe `
  -ArtifactsRoot build-gacui/artifacts/entry-observation-workflow `
  -Port 9010 -ObservationWorkflow
```

The registered serial test is `gacui_entry_observation_workflow_http_smoke`.
The existing 300-second worker, 310-second supervisor, three-second HTTP and
325-second CTest deadlines are unchanged.

## Real-entry subtitle-provider editing workflow

The independent `-SubtitleProviderWorkflow` mode exercises live subtitle-provider
replacement together with editing, Save As and a second real entry process. It
does not add branches to the existing twenty-four-case `-VisualWorkflow` mode.
Both modes reuse the same bounded, isolated real-entry infrastructure.

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/AegisubGac.exe `
  -ArtifactsRoot build-gacui/artifacts/entry-subtitle-provider-workflow `
  -SubtitleProviderWorkflow -Port 8999
```

The runtime must contain an actual matching-architecture CSRI renderer in its
`csri` directory. Missing choices or fallback to libass fail this scenario.
The trial-only read-only observation separates configured and actually installed
provider identities, renderer/frame/upload/drawn revisions, and the complete ASS
event/style/Script Info sequences with stable row IDs. ASS content is exported
in a separate `ass` object, preserving the legacy `document` observation contract.
There are no new workspace mutation commands or production behavior changes.

See [advanced media preferences](gacui-advanced-media-preferences.md#real-entry-provider-edit-save-restart-workflow)
for the twelve-case contract, current evidence and limitations. This workflow
keeps the OpenGL compositing backend unchanged; it is not another startup-only
OpenGL/libplacebo preference test.

## Real-entry visual workflow extension

The `-VisualWorkflow` mode runs
`tests/smoke/gacui_entry_visual_workflow_http_scenario.ps1` against the actual
`AegisubGac` executable, not a preferences/workspace fixture. It addresses the
real-entry restart acceptance gap left by the same-workspace batch in
`c0e1ea1cc`. The initial eleven-case extension is recorded in `2471fe711` and
the thirteen-case edited-filename cancellation/retry extension in `d0a91339a`.
The fifteen-case replacement-failure/retry extension is recorded in `c70abcdd7`.
The twenty-case external-conflict/recovery batch is recorded at `e795cbcde`. The
current test-only follow-up adds an End-time draft applied by close/save, real
replacement failure after application, continued editing and retry. It does not establish
a new product defect or change the earlier enabled-state defect history in `1f481f5e44`.

Process A opens a multi-event ASS and real generated video, starts an old-directory
spell checker, applies dictionary/editor-height/renderer preferences, cancels a
later draft and proves continued old-engine traversal. A native Drag commits one
transaction. After its Undo/Redo, the scene edits the native Save As filename
and cancels, continues Unicode editing, and checks another Undo/Redo while the
visual result remains unsaved. The next Save As accepts native overwrite but
fails when replacing a destination held without delete sharing. After the real
error, continued editing and Undo/Redo, releasing that handle permits retry of
the same target. Three Undos and three Redos traverse the saved checkpoint
without changing disk bytes or introducing a failed-save transaction. The scene
then introduces distinct local/external edits, declines reload and overwrite,
rechecks an external replacement during close/save and cancels another close.
It continues editing, recovers with Save As to a new file and traverses all five
editing transactions. A genuine End-time draft then remains uncommitted until
close/save applies it; a locked destination forces real replacement failure.
The applied timing survives, continued text becomes a separate transaction and
unlocked Ctrl+S plus seven-history traversal finish before process A exits.
Process B reuses the same
isolated profile, opens the recovered ASS, consumes libplacebo at construction time and the
new dictionary in a fresh spell-check session, then reopens the ASS, continues
Unicode editing and performs Undo/Redo and ordinary Save before normal exit.
The exact twenty-four ordered assertions and their limits are recorded in
[workflow acceptance](gacui-workflow-acceptance.md).

### Edited-filename cancellation and retry

Before the first successful Save As, the real native picker changes `input.ass`
to the nonexistent `cancelled visual Ω😀.ass`. The helper validates the owned
dialog, original main-window owner and filename Edit control, then performs one
bounded `WM_GETTEXT` read into a fixed 32,768-unit UTF-16 buffer. The read is
limited to one second; a result filling its available text capacity or a mismatch
between the returned count and string length is rejected. There is no separate
length-query/read interval and no retry before the changed filename is accepted
as evidence.
After native Cancel, that dialog must close and the same original main owner
must be visible and enabled within the existing five-second limit.

The fresh workflow observation compares the complete document JSON, including
path, revisions, dirty/history flags and bookmark, with its pre-dialog state.
The same native owner, source generation, frame revision and actual-drawn image
must survive with no pointer capture or visual interaction pending. The
cancelled candidate and retry destination must remain absent, and the original
ASS bytes must remain untouched.

Native typing appends ` Ж😀`; one Undo restores the still-dirty visual result,
not a clean checkpoint, and one Redo restores the edit. The original
thirteen-case batch then saved that body and traversed two history entries.
The current scenario retains those checks and inserts the failure/recovery
boundary below before a successful save. The cancelled candidate must remain
absent through final exit.

The cancellation batch closed only the edited-filename cancellation path, not
overwrite confirmation/cancellation or a real write failure. Its historical
results are not used as evidence that the new failure boundary passed.

### Real destination-replacement failure and same-target retry

After the post-cancel edit, the scenario creates `combined-visual.ass` in the
same artifacts directory with known sentinel bytes and opens it using
`FileAccess.Read` plus `FileShare.ReadWrite`, deliberately excluding delete
sharing. This permits reading and staging the ASS while making the final
Windows destination replacement fail. It does not simulate failure in a fake
writer, force picker cancellation or delete the destination to avoid recovery.

The actual Save As picker reads back the complete target path and presents its
own overwrite confirmation. UIA supplies the semantic Yes/No button identities
and target filename; native child HWND/ancestry and owner checks bind those
identities to the owned prompt. The harness queues the native Yes-button click,
then requires both prompt and chooser destruction. Only then may it accept the
application-owned `AegisubGac` error dialog as writer-failure evidence. Read-only
UIA must expose one visible message and one enabled acknowledgement button;
that button's HWND must match the unique visible, enabled native Button directly
owned by the error dialog, excluding nonclient title-bar buttons. Dismissal uses
its observed native control ID, not a guessed ID or localized caption, and must restore the same visible, enabled main
owner within the bounded error wait.

After the error, the complete observed document JSON must match its pre-save
state: original path, revisions, dirty/history flags and UTF-16 bookmark. The
baseline here contains committed edits and no pending editor draft. This does
not change the existing contract that accepting Save may apply a valid draft
before I/O; a subsequent write failure must not undo that application. The
source generation, renderer, applied configuration bytes and drawn subtitle
image remain protected. Sentinel destination bytes and original input bytes
must be unchanged; the earlier cancelled candidate stays absent. The document
writer's `.aegisub-gac-save-*.ass` staging files must be cleaned up. These are
ordinary document Save As temporaries, not export artifacts governed by an
export-retention policy.

While the destination handle is still held, native typing appends ` 界😀`.
One Undo restores the failed-save body/image and one Redo restores the complete
edit, with destination/input bytes and staging cleanup rechecked at each step.
The handle is then released, and the same target is chosen again with native
overwrite confirmation. Three Undos and three Redos after successful Save As
must traverse the post-cancel body, visual-only body and original body, then
return to the clean fully edited checkpoint without changing saved bytes. This
retains the earlier history coverage and rejects a spurious failed-save history
transaction.

The fifteen-case batch required exactly one filesystem error from
`agi::fs::Rename` with `system:32`, ordered between two document staging writes:
failed replacement first and successful retry second. The twenty-case extension
retained a third staging write for conflict-recovery Save As. The current timing
extension adds its failed/successful writes and a second Rename error, with no
additional write for rejected/raced saves. Each error's message must match its observed
native error text; `save-failure-proof.json`
records their association. A generic error dialog, locked-file setup or absent
temporary file alone does not establish the failure stage.

The replacement/retry boundary reaches saved ` Ж😀 界😀` content and an
independent end bookmark of `prefix + 43`, after `prefix + 35` at cancellation
and `prefix + 39` after the post-cancel edit. The current conflict/recovery chain
below extends that body before process B reopens it. This is a specific
sharing-violation replacement/retry scenario with committed unsaved document
text, not coverage of overwrite
cancellation, write/flush failures before replacement, other filesystem errors,
I/O failure after applying an uncommitted editor draft or crash recovery. Its
historical result alone does not establish external-conflict handling.

### External conflict, close protection and Save As recovery

After the successful original save and its three-transaction history check,
process A appends local ` Δ😀` to the first event. The test independently derives
two valid external ASS versions from the saved bytes by appending only
` External author first Ω😀` or ` External author second Ω😀` to the unique
complete second event. Thus local and external edits concern distinct
rows and are not interchangeable. The external writer replaces
`combined-visual.ass` atomically from a sibling file; it does not edit the
document through the application or synthesize watcher state.

The native external-change reload prompt is declined. Native Ctrl+S then reaches
the external-overwrite warning, also declined. At both boundaries the complete
local document JSON, first-row body, path, dirty/history flags, UTF-16 bookmark,
native owner and actual-drawn image must remain unchanged, while exact external
and original-input bytes remain intact. Applied configuration bytes and the
current process's source generation remain protected by the existing observers.

The next native close request chooses Save. While the external-overwrite
confirmation is still open, the test atomically installs the second external
version, then chooses Yes. It requires the application error stating that the
file changed while the save was pending and no file was written, plus one new
external-version reload prompt which is declined. Exactly one of each prompt
must appear; their scheduling order may differ, but duplicate or missing
prompts fail. The original main window must stay open, return to its enabled
state, and retain the same complete local document and image. The second
external version must survive without a staging write or abandoned temporary.

A subsequent close request chooses Cancel. Native typing then appends ` Λ😀`;
one Undo/Redo preserves the retained local version and restores the continued
edit without changing either external file bytes or document ownership. Save As
chooses the previously nonexistent `recovered-visual.ass`, leaving
`combined-visual.ass` as the external author's second version. An independent
ASS comparison verifies all recovered events, Info, Styles and linked video;
the recovered second event remains the local original, not the external text.

Five Undos and five Redos traverse the local conflict edit, pre-conflict saved
body, post-cancel body, visual-only body and original body, then return to the
clean recovered checkpoint. Each stage checks full body/image, history flags,
the recovered path, independent bookmarks where defined and stable saved bytes.
The external second version, original input, cancelled candidate absence and
staging cleanup are rechecked throughout. Refusing reload/save or close must not
create a history entry.

Process B opens the recovered ASS with all ` Ж😀 界😀 Δ😀 Λ😀` edits, consumes
the persisted libplacebo renderer and new dictionary, reopens the recovered file,
then adds ` Ω😀` and completes its existing Undo/Redo/Save chain. UTF-16 end
bookmarks relative to the serialized `MMMM` prefix are 47 after local conflict
editing, 51 after continued process-A editing/recovery and 55 after process B's
final edit in that twenty-case batch. The timing extension below inserts another
process-A edit before process B; the second external version remains unchanged
through final exit.

The twenty-case process-A log retained one Rename `system:32` failure and three
document staging writes in order: failed replacement,
successful original-target retry and recovered Save As. The declined overwrite
and close/save race must produce no additional staging write. This validates
the specified refusal/revalidation/recovery chain only, not accepting an
external reload or a stable external overwrite, merging changes, unrelated
filesystem failures or recovery after a crash.

### Pending timing draft, failed close/save and retry

After the existing five-edit recovery checkpoint, the native End textbox is
changed from `0:00:00.99` to `0:00:00.87` without Enter. The oracle identifies
the actual three visible single-line controls by their common row and left-to-right
Start/End/Duration order. Before close, Start is zero, End shows `.87` and
Duration still shows `.99`; the document remains clean with identical revisions,
history, body/bookmark, saved bytes, owner and frame-zero image, except that the
draft flag is true. This is not a precommitted timing edit presented as a draft.

A read handle denying delete sharing protects `recovered-visual.ass`. Native
close followed by Yes applies the valid timing draft before the real Rename
failure. After the owned error is acknowledged, the same main window stays open;
the draft is cleared and exactly one timing transaction remains applied/dirty.
Both End and Duration now show `.87`, while destination bytes still contain `.99`
and the body/bookmark remains unchanged. Undo reaches the previous clean `.99`
checkpoint; Redo restores dirty `.87`. External-version bytes, source/configuration
and the unchanged frame-zero subtitle image remain protected.

Native body input appends ` Ψ😀`. Two Undos/two Redos separately traverse that
text edit and the applied timing while the destination remains locked. After
unlocking, ordinary Ctrl+S persists the full ASS with an explicit `.87` end-time
oracle; the oracle defaults to `.99` for earlier scenes rather than deriving
expected timing from application state. Seven Undos/seven Redos then cover the
original five edits, timing and continued text, with native timing controls,
history flags, body/bookmark, images and saved bytes checked at every stage.
The timing draft/application keeps bookmark `prefix + 51`; the extra text moves
it to `prefix + 55`, and process B's existing ` Ω😀` edit ends at `prefix + 59`
(77, 81 and 85 when the serialized prefix is 26). Process B must open and reopen
with End/Duration `.87`, the complete body, fresh history and persisted renderer
and dictionary; all later saves retain that timing.

The final process-A evidence must contain five staging writes and two matching
Rename `system:32` errors in exact order `S0 E0 S1 S2 S3 E1 S4`: initial failed
replacement/retry, conflict-recovery Save As, then timing-draft failure/retry.
The two native errors must match their respective log records. No failed-save
history transaction or abandoned staging file is accepted.

This adds timing-only acceptance, not a product semantic change. Metadata and
Duration fields retain their explicit Enter-commit contract; Save is not
redefined to consume those drafts. See [UI alignment](gacui-ui-alignment.md).
Invalid timing drafts, metadata/Duration draft application, other filesystem
failure classes, crashes and additional platforms remain separate boundaries.

### Reproduction

Run from the repository root against an existing trial-enabled build with
Hunspell and the required renderers available:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-gacui-entry-trial/RelWithDebInfo/AegisubGac.exe `
  -ArtifactsRoot build-gacui-entry-trial/artifacts/entry-visual-workflow `
  -Port 8995 -VisualWorkflow
```

CTest registers `gacui_entry_visual_workflow_http_smoke` only when
`AegisubGac`, `BUILD_TESTING` and `AEGISUB_GACUI_AUTOMATION_TRIAL` are enabled,
with both `WITH_HUNSPELL` and the optional `AEGISUB_GACUI_LIBPLACEBO_SMOKE`
gate enabled. The existing validation build keeps
`AEGISUB_GACUI_LIBPLACEBO_SMOKE=OFF`; the new scene is therefore invoked directly
with the runner without changing that build's options, not reported as a
registered CTest pass. The mode retains the 300-second worker budget,
310-second supervisor budget and 325-second registered CTest timeout. Five-second
fresh-observation and twenty-second asynchronous wait limits remain subordinate
to the worker's non-resetting total deadline.

### Observation and image evidence

A separate trial-only read-only workflow observer uses existing document and
video getters. Its requests are restricted to the process's actual main window
and report document revisions/history/bookmarks, current source generation,
renderer, actual-drawn frame/revision and display-host geometry. The scenario
matches each response sequence with its request and validates the process,
window ID and owned HWND; it also obtains a fresh HTTP Controls tree, rather than
accepting a stale file as evidence that the UI still responds. The observer does
not provide a document mutation route or substitute fixture state for native UI
actions. The original final-composition capture path remains separate.

The natural 320 × 180 RGBA export is an offscreen frame capture associated with
the actual-drawn source/frame/revision, whose identity is checked again after
export. Comparing those bytes verifies expected subtitle-image changes and
restoration within each renderer; it is not direct pixel proof of the presented
native video host, nor a cross-renderer byte-equality assertion. Existing native
final-composition BMP captures separately retain process/window identity, DPI
and physical client dimensions for inspection. Neither observer changes vendor
code or establishes coverage of physical multi-monitor DPI or other drivers.

Each isolated run below the selected artifacts root retains `result.json`,
the supervisor record and logs, ordered case evidence, `observation-*.json`,
`native-drag-oracle.json`, `applied-config.json`, input/saved ASS snapshots and
the isolated profile. Its `profile/artifacts/workflow-frame-*.rgba` files retain
the natural frame exports; the native capture requests/results and BMP files
remain separate artifacts. Generated local paths are runtime evidence, not
versioned scenario configuration.

### Current post-integration validation: `4db8ba7d9`

The six targets were rebuilt from clean isolated source
`4db8ba7d94de8c2a0c888355f4c65d38e840a4ff` plus this batch's test changes in
376.458 seconds with exit 0. The canonical script then ran from the original
checkout against that isolated build, not against the original checkout's
unrelated dirty product code. All twenty-four cases passed in 69.778 seconds,
with an empty failures array, the same isolated profile and two distinct entry
processes exiting 0. The supervisor completed in 76.463 seconds with exit 0;
the 300/310-second worker/supervisor limits and three-second HTTP request limit
were unchanged. This is a direct visual-workflow result, not a CTest pass.

The following artifact path is relative to the original checkout:
`build-gacui-preferences-validation/artifacts/entry-timing-draft-integrated/gacui-entry-persistence-2f400c50db4344a083a9e798cb2a8aad-profile Ω space`.
Its five staging writes are 49/53/63/74/83, with Rename `system:32` errors at
50/75 in the required order. Observation 52 records a clean draft at revisions
40/38 and bookmark 77; observation 53 retains exactly one applied timing
transaction at revisions 41/39, dirty with no draft, in the same owner at
bookmark 77. Observation 61 is the clean retry at 81, observations 62–75 cover
seven Undos/seven Redos, and final observation 85 is clean at bookmark 85.

Six actual native full-composition captures were inspected: pending End `.87`
with Duration/grid `.99`; applied failure at `.87`/`.87` with dirty state;
continued ` Ψ😀` and clean retry; and clean process-B reopen/final ` Ω😀` save
with timing retained. These remain distinct from offscreen RGBA comparisons.
The fresh integrated regression run passed all five serial CTest targets in
111.435 seconds under a 600-second outer deadline, with no failures, skips or
timeouts. Its native suites matched 17 runtime, 33 editor, 52 workspace and 14
document-ops cases in exact order (116 total). The baseline matched 31 raw
assertions in exact order; all 13 intentional CLI rejections returned exit 2
with zero visible windows, both ordinary launches exited 0 and the portable
launch exited 0. Binary hashes remained unchanged across these runs. This is
not a full C++ unit gate, and the twenty-four-case workflow remains a direct
runner result rather than one of those CTest targets.

Regression paths are relative to the isolated worktree:
`build-dir/artifacts/entry-save-integrated-regressions-20261020-003001/verified-results.json`,
with the sibling JUnit, log and supervisor files and linked raw child reports.
The integrated artifact directory in the original checkout contains
`verified-summary.json`, binding the exact cases, binary/script hashes, profile,
native observations, errors, log and disk evidence. Independent raw review found
no actionable issue in the new cases after checking 592 HTTP records, 99 runtime
records, 20 new history input actions, 14 seven-transaction observations, seven
prior and fourteen new disk snapshots, and complete ASS/configuration matches.
These are evidence counts, not additional test passes. The three PowerShell
dependencies were byte-identical across checkouts. The isolated fixture differed
only by CRLF versus LF; the executed input matched the original-checkout fixture
bytes. The integrated canonical scenario ran once and passed.

Recorded evidence applies only to the clean isolated source/binaries and
current scripts; it does not validate the original checkout's unrelated dirty
C++ changes. The independent File.Replace findings remain bound to the earlier
`e795cbcde` investigation, not a claimed fix in this revision.

### Prior isolated timing-draft/retry validation: `e795cbcde`

The prior validation used the isolated worktree based on
`e795cbcde66c53e74a37ddb1ae2c915fc9d78100`, built with Visual Studio 18 x64
`RelWithDebInfo`, trial/Hunspell/libplacebo enabled and the optional libplacebo
smoke-registration gate OFF. The initial build completed in 433.4 seconds with
exit 0, without changing configuration. The first runtime attempt failed at
initial presentation after 23.512 seconds, before any case completed, because
the isolated deployment omitted ignored libass runtime files. Its retained run is
`build-dir/artifacts/entry-timing-draft-first/gacui-entry-persistence-b6ed390e8deb4136a807f0b3be5a241d-profile Ω space`.
The existing deployment's six runtime DLLs and CSRI directory were then copied;
`build-dir/runtime-deployment.json` records the matching libass hash and confirms
that configuration was unchanged and no binaries were rebuilt for this deployment
correction. This is not a product fix or a passing first attempt.

After correction, the diagnostic-copy run completed all twenty-four cases in
56.389 seconds with two entry processes exiting 0; no CDB trigger fired. It is
retained in
`build-dir/artifacts/entry-timing-draft-deployed/gacui-entry-persistence-a16ea8ce3a6b4401bb1e585ebbd9ed69-profile Ω space`.
The canonical direct run then passed all twenty-four exact ordered cases in
53.881 seconds with an explicitly empty failures array, normal exit and two
distinct zero-exit entry processes. Its fourteen-request UIA helper exited
normally, and 23 native captures were retained. The supervisor completed in
54.902 seconds. The canonical run is
`build-dir/artifacts/entry-timing-draft-final/gacui-entry-persistence-f8a45fa74aad4a0c87e407c859bfcefb-profile Ω space`.
The smoke-registration gate remains OFF, so this is a direct runner result, not
a registered CTest pass. The diagnostic and canonical passes are bounded
observations, not a stability guarantee.

The canonical `save-failure-proof.json` records staging writes
108/134/200/255/300 and Rename `system:32` errors 109/256 in the required
`S0 E0 S1 S2 S3 E1 S4` order, with both native error texts matching their log
records. Observation 51 shows revision 40 / committed revision 38, clean state,
draft true and bookmark 77. Observation 52 shows exactly one applied timing
transaction: revision 41 / committed revision 39, dirty state, draft false and
the same owner/bookmark 77. Observation 60 is the clean retry at bookmark 81;
process B's final observation 83 is clean at bookmark 85.

Six actual native full-composition captures were inspected: the four new timing
cases, fresh process-B reopen and final Save. Their 1,600 × 1,000 physical pixels
at 120 DPI show pending End `.87` with Duration/grid `.99`, applied/failure
End/Duration/grid `.87`, dirty state before retry and clean state after retry
and restart, with ` Ψ😀 Ω😀` retained at completion. This remains separate from
the actual-drawn-identity-linked natural RGBA comparisons; it is not a claim of
cross-renderer byte equivalence or broader DPI coverage.

The canonical run's `verified-summary.json` binds the base source, executable
and key script hashes, runtime deployment, shared profile and exact ordered
case list to the draft/applied/retry/final states, both native errors, five
staging writes, seven-transaction history and inspected captures.

Fresh regression validation in the same isolated trial-ON configuration passed
5/5 CTest targets serially in 166.642 seconds, with no failures, skips or
timeouts and a 600-second outer deadline. The four native suites matched all
116 exact ordered cases: runtime 17, editor 33, workspace 52 and document-ops
14. The real-entry baseline matched all 31 raw assertions in exact source order;
its 13 expected CLI rejections returned exit 2 with zero visible windows, both
ordinary entry launches exited 0 and the portable launch exited 0. Expected
rejection records are not failed test cases.

The four native targets' build completed in 79.9 seconds with exit 0; its log is
`build-dir/build-native-regressions.log`. The regression evidence directory is
`build-dir/artifacts/entry-save-regressions-20261019-232441`, containing
`verified-results.json`, the reproducible `verify-results.ps1`,
`ctest-junit.xml`, `stdout.log`, `ctest.log`, `supervisor.json` and links to the
child raw reports. These results bind the recorded isolated source, binaries,
scripts and deployment; they do not validate separately modified product files
in another checkout. The five CTest passes are not a full C++ unit-test gate,
and the twenty-four-case visual workflow remains a separately invoked direct
runner result. This timing-only extension changes tests and documentation, not
product C++ or metadata/Duration commit semantics.

The independent File.Replace investigation is complete; its evidence paths in
this paragraph are relative to the original checkout, not the isolated worktree
used for the canonical timing run. The final report is
`build-gacui/entry-replace-owner-final-investigation.json`. Its explicitly revised
finite budget allowed three total attempts, all retained rather than resetting
the count:

- Scene 1 failed in 24.350 seconds at the original managed `File.Replace`, with
  Win32 1175 / HRESULT `0x80070497`. The same-method capture took 12.503 ms and
  queried 1,127 fixture and 646 worker handles without finding a queryable
  ASS name. Failed duplicate/name queries were not counted; transient handles,
  other processes and filters remain unobserved. This does not prove absence of
  an interfering handle or identify its owner.
- Scene 2 failed during diagnostic startup in 2.430 seconds: `ReadAllText`
  collided with an active redirected-log writer, so no fixture/business scene
  ran. CDB subsequently saw the worker terminating. The diagnostic reader was
  corrected to use `FileShare.ReadWrite | FileShare.Delete`; a live-writer
  contract check passed in 5.399 seconds under a ten-second cap before the
  explicitly authorized third attempt.
- Scene 3 completed under native instrumentation in 89.480 seconds with normal
  exit and all 43 exact ordered cases. Its trace pairs all 58
  `NtSetInformationFile` entries/returns with success, including 57
  `ReplaceFileExInternal` call chains. Debugger timing was altered and the
  original failure did not recur: this is not an ordinary untraced-pass claim,
  stability guarantee or product fix.

The blocking owner and failing native NTSTATUS remain unknown. Mixed small-probe
and matrix results are retained and do not establish a `FILE_READ_ATTRIBUTES`
root cause. Commit `65ae9211fe16b602c318b56c80f80faa617d0059` introduced the
fixture's Replace operation, not a proven defect origin. The investigation made
no tracked product/vendor change or system-wide capture; all owned PIDs closed.
Its successful instrumented attempt does not repair or invalidate any preserved
failure.

### Prior external-conflict/recovery batch: `e795cbcde`

That batch's canonical Windows x64 `RelWithDebInfo` direct run passed all twenty exact
ordered cases in 51.031 seconds. `result.json` has an explicitly empty failures
array, normal exit and two distinct `AegisubGac` processes exiting 0. Its
twelve-request UIA helper exited normally with code 0, and 19 native captures
were retained. The supervisor completed in 52.132 seconds within its unchanged
310-second limit; individual HTTP requests retain their three-second timeout.
Evidence is in
`build-gacui-preferences-validation/artifacts/entry-external-conflict-final/gacui-entry-persistence-132be249e3b841d7a5c150c4acf3d9cf-profile Ω space`.
The optional libplacebo smoke gate remains OFF; this is a direct runner pass,
not a registered CTest pass.

The final `save-failure-proof.json` contains staging writes at indices 111, 137
and 203, with the unique `agi::fs::Rename` `system:32` failure at 112 matching
the native message. Thus the refused overwrite and raced close/save add no
staging write. `conflict-raced-prompt-order.json` records the actual sequence as
the application error followed by the new-version reload prompt, which was
declined. Recovered-file and external-version byte checks remain part of every
history checkpoint and process-B save. The recovered bookmark is 77
(`prefix 26 + 51`), and the final process-B bookmark is 81 (`26 + 55`).

Six actual native full-composition captures were inspected: external reload
declined, raced close/save with owner retained, close-cancel continued edit,
recovery after five Undos/Redos, process-B reopen and final Save. They show dirty
`combined-visual.ass*` with the expected local suffixes before recovery, clean
`recovered-visual.ass` after recovery/reopen and the final
` Ж😀 界😀 Δ😀 Λ😀 Ω😀` body. Each inspected main capture has 1,280 × 800 logical
client dimensions and 1,600 × 1,000 physical pixels at 120 DPI. This is native
composition inspection alongside the separately identity-linked natural RGBA
checks, not a cross-renderer pixel-equality claim or multi-monitor DPI coverage.

The canonical run's `verified-summary.json` binds base source `c70abcdd7`, the
unchanged executable hash and this batch's key script hashes to the exact case
list, shared profile, prompt/staging evidence, full local/external/recovered
state checks, history, bookmarks, inspected captures and regression reports.
This validation applies to that recorded binary and script revision, not to
later unrelated parallel edits in the working tree.

The preceding diagnostic run also completed all twenty cases with two zero-exit
processes in 48.273 seconds, with a 49.340-second supervisor record. It did not
fail and no CDB debugger was attached. Its directory is
`build-gacui-preferences-validation/artifacts/entry-external-conflict-diagnostic/gacui-entry-persistence-30ce716341ae4cf2bf804664faddfa07-profile Ω space`.
These two successful runs are bounded observations, not a stability guarantee
or resolution of the retained failures:

- The initial 39.883-second attempt completed nine cases, then failed a fixture
  assumption requiring a four-W suffix although the independent second fixture
  row contains three Ws. The corrected scenario appends the external marker to
  that complete identified row rather than guessing its body. The failed run is
  `build-gacui-preferences-validation/artifacts/entry-external-conflict/gacui-entry-persistence-cd6e5968f3f64815b92b2401de4772c2-profile Ω space`.
- The next 33.322-second attempt completed eight cases, then its Controls HTTP
  request hit the existing three-second timeout. The root cause remains unknown;
  no product fix or timeout increase is claimed. Its evidence is
  `build-gacui-preferences-validation/artifacts/entry-external-conflict-fixture/gacui-entry-persistence-dedae82db9294412a2c2d218f311f165-profile Ω space`.
- The existing independent ExternalChanges scenario failed at `File.Replace`
  after 13.644786 seconds, before reporting any completed assertion. The error
  stated that the destination file could not be removed. Its root cause remains
  unknown after the single bounded diagnostic replay below. The failed artifact is
  `build-gacui-preferences-validation/artifacts/entry-external-conflict-regression/gacui-preferences-http-3653037adcf9436c84e6977edadaf6bd`.

That diagnostic replay also failed at `File.Replace`, at the later call on line
2067. It reached 34 ordered stages of 43 planned, ending at
`DisabledAutomaticOverwriteRemainsPromptFree`; these are stage artifacts, not
34 passing assertions. It produced no final assertions or fixture-result pass.
Runner/worker exit was 1 with normal exit false: 53.440 seconds for the outer
runner and 51.3367908 seconds for the result, including diagnostics. The sole
noninvasive CDB attachment matched the live worker PID and exited 0 in 7.2777
seconds under a 40-second cap. Its 40 File handles had no Name data, so it did
not establish whether an `input.ass` handle existed or was absent. The 94
post-error thread stacks likewise cannot identify the owner or root cause.
The diagnostic copy, with instrumentation removed and newlines normalized,
matches the `c70abcdd7` runner; the fixture executable hash was unchanged before
and after. This is a completed bounded investigation with an unknown cause,
not a fix or pass; no further replay is planned. Artifacts are retained in
`build-gacui/artifacts/entry-external-conflict-diagnostic/gacui-preferences-http-a1edbf1f50de4d17be367e769e36e249`,
with the verification record at
`build-gacui/entry-external-conflict-diagnostic-verified.json`.

That batch's trial-off native regressions passed 4/4 through CTest in 53.036 seconds:
runtime 17, editor 33, workspace 52 and document-ops 14 exact ordered cases.
All 116 cases matched their contracts, each supervisor exited 0 without timeout
and each suite reported `STATUS passed` without unexpected lines. The complete
inventory is `build-gacui/entry-external-conflict-native-regression.verified.json`.
The independent baseline `gacui_entry_persistence_http_smoke` passed through
CTest in 54.24 seconds (54.26 seconds total), with 31 unique assertions, 13
expected CLI rejection records and both entry processes exiting 0. Its raw
reports are `build-gacui-preferences-validation/entry-external-conflict-baseline.log`
and `build-gacui-preferences-validation/entry-external-conflict-baseline.junit.xml`.
Those expected CLI rejection records are not failed test cases; the separate
ExternalChanges failure above is not included in this passing baseline.

This batch changes no product C++ or vendor code, confirms no product defect and
claims no new full C++ gate result. Neither historical results nor successful
subsequent runs close the two currently unexplained failure causes.

### Prior write-failure/retry batch: `c70abcdd7`

That batch's final fifth Windows x64 `RelWithDebInfo` direct attempt passed all fifteen
exact ordered cases in 41.386 seconds. `result.json` records an explicitly empty
failures array, normal exit and two distinct `AegisubGac` processes with exit 0;
the five-request UIA helper also exited normally with code 0. Evidence is retained
in
`build-gacui-preferences-validation/artifacts/entry-save-failure-final/gacui-entry-persistence-c75b33f3f7ef4b5ab4a6b1f4a3436b64-profile Ω space`.
The existing optional libplacebo smoke gate remains OFF, so this is a direct
runner pass, not a registered CTest pass.

`save-failure-proof.json` records the unique `agi::fs::Rename` `system:32` error
at log index 112 between document staging writes 111 and 137. Its message
exactly matches the owned native application error. Both
`first-overwrite-picker-1.json` and `first-overwrite-picker-2.json` name the same
`combined-visual.ass` destination, record queued/completed native confirmation
and show both prompt and chooser closed. The passing assertions additionally
verify sentinel preservation, document staging cleanup, unchanged failure-state
document/history/bookmark/source/configuration, continued editing, same-target
retry and the three-Undo/three-Redo saved checkpoint.

Four native captures were inspected: after failure, `input.ass*` remains dirty
with ` Ж😀`; post-failure editing remains dirty with ` Ж😀 界😀`; process B
reopens clean `combined-visual.ass` with the complete saved text; its final save
is clean and contains ` Ж😀 界😀 Ω😀`. These are inspected native compositions,
supplementing the actual-drawn-identity-linked offscreen RGBA comparisons, not
a strict cross-renderer pixel-equality test.

The run's `verified-summary.json` binds base source `d0a91339a`, the current
executable hash matching both launch records, the shared isolated profile and
four key script hashes to the exact fifteen-case list. It also records unchanged
complete applied configuration bytes, failure-stage and same-target-retry proof,
the four inspected native captures and both independent regression groups.

The preceding four failed attempts remain retained. The first stopped after
six ordered cases in 29.656 seconds because the harness
used UIA Invoke on a Windows button, which called SendInput on an inactive
desktop. The native overwrite was not accepted and the document writer was not
entered, so this is neither the expected replacement failure nor a product
defect. The failed run is retained in
`build-gacui-preferences-validation/artifacts/entry-save-failure/gacui-entry-persistence-a1924c7b6ae1430eab76c96214f128ed-profile Ω space`.
The harness now uses semantic observation plus owned native-button dispatch for
that confirmation.

The second attempt failed in 32.539 seconds after native overwrite was accepted
and both chooser and overwrite prompt were destroyed. The application-owned
error dialog existed, the original main owner was disabled and the sentinel
destination remained unchanged. Its retained directory is
`build-gacui-preferences-validation/artifacts/entry-save-failure-native/gacui-entry-persistence-54c0d64b7302444c9f83f7049b72a01d-profile Ω space`.
The third attempt failed in 32.731 seconds and retained all native error-dialog
children in
`build-gacui-preferences-validation/artifacts/entry-save-failure-semantic/gacui-entry-persistence-547bdf44a7df4936a3bd083f98732ad2-profile Ω space`.
That evidence establishes the shared second/third-attempt harness root cause:
the helper required acknowledgement-button ID 1, but the unique actual button
had ID 2. The sharing-violation message was present in the native Static control;
missing Static text was not the cause. Neither attempt dismissed the error and
completed the subsequent workflow or final log flush, so neither establishes
the required complete failure-stage/retry proof.

The fourth attempt failed in 28.477 seconds after correctly identifying the
native acknowledgement button: its semantic query also counted the nonclient
title-bar Close button, whose native HWND was zero. That run remains in
`build-gacui-preferences-validation/artifacts/entry-save-failure-owned/gacui-entry-persistence-63b99bb0bd874859a27d605f3f9841a9-profile Ω space`.
The observer now maps the semantic acknowledgement specifically to the already
verified native direct-child HWND and clicks its actual ID; it does not count
the title-bar control as another acknowledgement. All four attempts remain
failures, not product defects or passes. The fifth attempt completed the unchanged
unique-owned-error and final `agi::fs::Rename` `system:32` requirements and the
remaining recovery workflow. Corrections addressed the newly added test helpers,
not product behavior; this is one final pass after four failed harness revisions,
not five repeat passes or proof of every possible save-failure path.

Independent Windows `RelWithDebInfo` native regressions for that batch passed
4/4 through CTest in 48.384 seconds with the existing trial-off configuration:

| Target | Exact ordered cases |
| --- | ---: |
| `gacui_runtime_smoke` | 17 |
| `gacui_editor_smoke` | 33 |
| `gacui_workspace_smoke` | 52 |
| `gacui_document_ops_smoke` | 14 |

All 116 cases matched their ordered contracts; each supervisor recorded
`STATUS passed`, worker exit 0 and no timeout. The verified inventory and
per-suite artifacts are recorded in
`build-gacui/entry-save-failure-native-regression.verified.json`.
The separate HTTP regressions also passed 2/2: `gacui_preferences_uia_http_smoke`
in 76.72 seconds and `gacui_entry_persistence_http_smoke` in 60.93 seconds,
137.67 seconds total. Their log and JUnit report are
`build-gacui-preferences-validation/entry-save-failure-http-regression.log` and
`build-gacui-preferences-validation/entry-save-failure-http-regression.junit.xml`.
These regression passes supplement rather than replace the combined fifteen-case run.
No product C++ or vendor code has changed, and no new full C++ gate result is
claimed.

### Prior cancellation/retry batch: `d0a91339a`

That batch's first Windows x64 `RelWithDebInfo` direct run passed all thirteen
exact ordered cases in 40.876 seconds, with an empty failures array and two
distinct zero-exit `AegisubGac` processes. Its artifacts are retained in
`build-gacui-preferences-validation/artifacts/entry-cancel-retry/gacui-entry-persistence-ee0d7c5c07744118ba38f6e2d37c58ea-profile Ω space`.
`first-edited-cancel-picker.json` records the original `input.ass`, exact changed
Unicode filename readback, closed dialog and same restored visible/enabled main
owner. Ordered case JSON, workflow observations, native captures and saved ASS
snapshots retain the cancellation, post-cancel edit and retried checkpoint
evidence. Four native captures were inspected: cancellation retains the unchanged
visual result and dirty `input.ass*`; continued typing shows ` Ж😀` while still
dirty; process B opens the clean saved ` Ж😀` result; its final save contains
` Ж😀 Ω😀`. The picker proof records the original disabled owner becoming the
same enabled HWND after Cancel. These are native-capture inspection and owned
window evidence, not cross-renderer byte equivalence.

Independent review then identified a theoretical prefix-truncation race in the
initial helper's separate filename-length query and text read. The helper now
uses the single fixed-capacity read described above; this was not a reproduced
runtime failure or product defect, and no retry or deadline was added. The
40.876-second pass remains evidence for the initial helper version. The
final-helper run passed all thirteen exact ordered cases in 39.787 seconds, with
both distinct entry processes exiting 0, an empty failures array and normal UIA
helper shutdown. Its retained directory is
`build-gacui-preferences-validation/artifacts/entry-cancel-retry-final/gacui-entry-persistence-000a5c00e4864b6c88a95fa64af3b649-profile Ω space`.
The four corresponding native captures from this final run were also inspected;
they confirm the same dirty/cancelled, post-cancel, reopened and final-save
outcomes described above. `verified-summary.json` binds the exact case list,
native filename/owner evidence, shared profile, binary and key script hashes.
These two runs exercised different helper revisions, not repeated attempts to
obtain a pass for an unchanged version. No runtime failure occurred in this batch.

Related regressions for that batch passed through CTest:

- `gacui_runtime_smoke`: all 17 ordered cases, including native Save cancellation
  and overwrite rejection/cancellation/confirmation.
- `gacui_editor_smoke`: all 33 ordered cases, including
  `ModelFailedSaveRetainsPathDirtyHistoryAndSourceBytes`,
  `EditorFailedCloseSavePreservesUnsavedAndExternalData` and
  `EditorSaveAsCancelAndRecoveryPreserveCurrentDocument`.
- `gacui_workspace_smoke`: all 52 ordered cases. These three native suites passed
  3/3 in 40.580 seconds; complete inventories and supervisor records are retained
  in `build-gacui/saveas-cancel-retry-native-regression.verified.json` and the
  adjacent log/JUnit files.
- `gacui_entry_persistence_http_smoke`: 1/1 in 58.81 seconds, with 31 assertions
  and 13 expected CLI rejection records. The validation build retains
  `entry-cancel-retry-baseline.log` and `entry-cancel-retry-baseline.xml`.

The actual entry and affected smoke targets were rebuilt with their existing
configurations. That batch changed tests and documentation, not product C++ or
vendor code; it had no new full C++ gate result.

### Prior initial real-entry batch: `2471fe711`

That batch's final Windows x64 `RelWithDebInfo` direct run passed all eleven
exact ordered cases in 42.150 seconds, with an empty failures array and two
distinct `AegisubGac` processes exiting with code 0. Evidence is retained in
`build-gacui-preferences-validation/artifacts/entry-visual-workflow-final/gacui-entry-persistence-01569c0898064f4986f91943319ccb4b-profile Ω space`.
Configuration bytes remain exact after Apply through both exits, source
generation is pinned within each process and saved ASS bytes are checked through
the saved checkpoint and final exit. This is not a CTest registration pass and
does not reuse the earlier base-entry/workspace results as its evidence.

Two final confirmations were planned. The first failed the newly added harness
assumption that a blank popup caption uniquely identifies its native window.
After using the capture request's exact Controls window ID to HWND mapping and
checking the target again, the second passed. These are one failed and one
passed final attempt, not two repeat passes. Earlier integration attempts retain
four harness failures (DPI coordinate round-trip expectations, premature popup
geometry, a rejected Return input token and an unfocused keyboard command) plus
one complete 31.986-second pass under
`build-gacui-preferences-validation/artifacts/entry-visual-workflow`.
All failed runs remain evidence; no product defect was confirmed in that batch.

The retained native captures inspected for this run are
`EntryVisualSaveAsPreservesCompleteAssAndSavedCheckpoint`,
`EntryVisualFreshProcessConsumesNewRendererAndSavedSource`,
`EntryVisualContinuedUnicodeEditUndoRedoAndSave`, `old-session-after-apply`,
`fresh-session-new-dictionary` and `renderer-popup`. Inspection confirmed
the intended placement before/after restart, the continued ` Ω😀` suffix in the
native video and text/grid, old-session `wrng` versus fresh-session `typo` with
English selected, and the two ordered OpenGL/libplacebo popup rows. This is
visual inspection, not a strict cross-renderer pixel-equality test.
`verified-summary.json` binds the final run to the same executable and
profile, stable per-process source generations and OpenGL-only process A versus
libplacebo-only process B observations; the two-request UIA helper also exits 0.

That batch's trial-off `AegisubGac` and `gacui-workspace-smoke` build completed
with exit 0. The fresh `gacui_workspace_smoke` CTest passed 1/1 in 33.725 seconds,
with all 52 exact ordered PASS markers, no SKIP markers and worker exit 0.
Its verification record is
`build-gacui/entry-visual-workflow-trial-off-workspace.verified.json`; the complete
case output is retained in
`build-gacui/artifacts/gacui-workspace-fee1882d4b9f4ada9eb497eba69fe800/workspace-result.txt`.
Related regressions for that batch passed 4/4 through CTest in 83.68 seconds:
`gacui_entry_persistence_http_smoke`, `gacui_spell_checker_http_smoke`,
`gacui_dictionary_preferences_http_smoke` and
`gacui_preferences_dictionary_process_e2e`. Their complete output and JUnit
report are retained as `entry-visual-related-regressions.log` and
`entry-visual-related-regressions.xml` in the validation build directory.
The fresh base-entry report contains 31 unique assertions and its 13 expected
CLI rejection records; those records are not failed test cases.
That batch's full C++ gate records 2,889 discovered cases, 2,867 passed, 22 skipped
and zero failures in
`build-dir/artifacts/entry-visual-workflow-cpp-final`. This gate is separate from
the historical base-entry C++ result below and is not a fresh run for the
later follow-ups. The eleven-case batch covered normal shutdown/restart but not
Save As cancellation; the thirteen-case batch added edited-filename cancellation
and retry. Those historical results do not validate the current twenty-four-case
timing-draft/retry scenario. Detached-host restart, additional visual
tools and automatic ASS highlighting remain outside its scope.

## Validation boundaries

The Automation port is compiled into the real entry only in an automation-trial
build and binds the existing native HTTP service to localhost. Port-enabled entry
runs replace the native clipboard service with the existing process-local fake
and use a private Discord IPC pipe derived from the child process ID. Ordinary
startup retains the normal native services and does not open an HTTP route.

The harness creates the complete isolated Windows Roaming and Local AppData
folders, Documents and Desktop before launching a child. The AppData folders are
necessary because the existing path
service queries platform defaults before applying explicit profile overrides.
Documents and Desktop provide the native file picker with isolated shell locations.
It does not modify the path service or bypass configuration initialization.
The no-argument case also waits for the existing C++ startup lifecycle. The
workspace queues Automation initialization after its window opens; autoload and
local script loading each run through the native progress dialog, including
when the isolated profile has no scripts or document. A visible main-window
title or a synchronous responsiveness ping is not proof that those modal tasks
have finished. The harness observes both owned startup dialogs and their normal
completion before issuing its single native close request. The observer performs bounded compiled native sampling instead of processing the complete desktop inventory in a PowerShell loop; it filters by the candidate PID, visibility and window class before reading window details. It does not suppress
script initialization, bypass a cache, retry close, or extend the exit deadline.

Malformed entry arguments and caller-owned profile files are checked before
configuration fallback, and their supplied contents must survive unchanged.
Automated image artifacts use the existing native final-composition capture
helper through a trial-only request in the explicit profile's artifacts folder.
The helper reads the actual Direct2D/D3D11 render surface before presentation;
it does not redraw a Controls tree or sample the foreground desktop. Requests
are restricted to live native windows of the current process, and capture
observations expose only native window identity, geometry and pixels, not
configuration or workspace fixture state. The capture timer stops before HTTP
and workspace teardown. The no-argument portable case uses ordinary native
startup and persisted files; it has no automation route or pixel-capture claim.
Capture validation distinguishes native physical pixels from Controls logical
coordinates. It requires bitmap dimensions to match the owned HWND's physical
client size, then uses that HWND's actual DPI and the vendor's integer
`native * 96 / dpi` conversion to compare logical bounds. A nonzero capture API
return or nonblack color count alone is not accepted as window identity proof.
## Recorded base-entry validation

The Windows RelWithDebInfo validation uses the actual `AegisubGac` entry,
not the preferences fixture as a substitute for the main executable.

| Requirement | Evidence |
| --- | --- |
| Real-entry persistence and consumers | `gacui_entry_persistence_http_smoke` passed through CTest; 27 named assertions include two independent entry launches, cross-page Apply/Cancel, shortcut replacement, actual grid font and inserted-line duration, Timecodes loading/Recent/MRU, 13 rejected CLI partitions, and the ordinary no-argument portable branch. |
| Isolated profiles and retained caller files | Each run creates a Unicode-and-space profile plus isolated Windows folders; both normal entry launches and portable close return 0. Rejected entries return 2 with no owned visible window, and caller-owned sentinel bytes survive. |
| Production build excludes the control port | A separate trial-off executable rejected the port with exit 2, retained the caller sentinel, and created no configuration files in its isolated environment. |
| Shared C++ gate | `test-aegisub`: 2866 tests from 287 suites, 2843 passed, 23 skipped, zero failed. |
| Native pixels | Eight real final-composition BMP/PNG captures per successful entry run; owned identity, DPI and dimensions are checked. The ordinary portable branch has no pixel-capture claim. |
| Additional generic preferences E2E | The repaired runner passed all thirteen groups in 83.62 and 94.30 seconds with its original 110-second worker deadline and assertions unchanged. The earlier two ten-group timeout runs remain failed artifacts. See the bounded-scene diagnosis in `gacui-preferences-port.md`. |
| Static analysis | Changed entry C++ files were checked using a separate compile database. Existing included-header/readability warnings remain; no owned new modernize/performance warnings were observed. |

The production entry was built with the existing trial-off CMake configuration.
The separate trial entry was compiled and linked against the matching successful
production libraries and resource objects, with its private trial definition and
capture include path; this was not a claim of a fresh full trial dependency-graph
build. Runtime DLLs and exact executable/script hashes are retained with the
validation artifacts. The additional generic fixture was compiled with the current host's complete feature definitions and SDK include paths to avoid stale capability metadata; its runner and assertions were not changed.

CTest can reproduce the registered real-entry scene after the trial executable
has been built:

```powershell
ctest --test-dir build-gacui-entry-trial -C RelWithDebInfo `
  -R '^gacui_entry_persistence_http_smoke$' --output-on-failure
```

Failed runs and bounded CDB diagnostics remain artifacts rather than passing
results. No pre-change counterfactual run was performed, and compilation or old
artifacts are not used as substitutes for the completed behavior runs. Neither
real Discord activity nor Visual Tools is part of that base-entry change.
## Startup observer race found during the regression rerun

The first follow-up real-entry CTest passed twenty-six assertions but failed
portable readiness. The first observed Automation HWND was still visible with
owner zero, the main window was already enabled, and no owner-verified modal had
been recorded. `GuiWindow::ShowModal` clears the native parent and enables the
owner before hiding the modal, so this was a closing-stage sample, not proof of
an invalid startup window. The PowerShell observer introduced in `6134f79ce`
had missed the short owner-bound interval and correctly refused to invent it.

The observer now performs the bounded sampling loop in the existing compiled
native helper. It filters the owned desktop by PID, visibility and window class
before reading window details and samples every millisecond. This removes
PowerShell pipeline work and irrelevant hidden-window reads from the sampling
path. It still rejects a previously unseen modal whose owner is not the actual
main window. Each of exactly two distinct Automation HWNDs must first be seen
with that owner and later disappear; only the unique enabled No document main
window may remain. The five-second readiness limit, remaining 300-second scene
budget, responsiveness check, single close request and five-second exit limit
are retained. No application startup work is suppressed or delayed for the test.

The first compiled-observer full CTest passed all twenty-seven assertions in
34.42 seconds. Its portable record shows two different owner-bound HWNDs,
subsequently closed at 820 and 896 ms, with readiness complete at 896 ms. The
initial observer failure remains a failure artifact, not a pass or an accepted
unverified window. The final rerun passed the complete twenty-seven-assertion entry scene through CTest in 42.52 seconds with the remaining total-scene budget enforced inside the observer as well.
