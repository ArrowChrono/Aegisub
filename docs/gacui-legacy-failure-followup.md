# Legacy failure follow-up

This follow-up was explicitly requested after the CLI/Recovery batch. It does
not reopen deferred feature work or implement wx-like middle-seek behavior.
The user confirmed `exp-probe-gac` as the integration destination and required
preservation of all existing uncommitted work. No push is authorized.

## Save As picker readiness: diagnosed and repaired, 2026-10-27

This follow-up addresses the new **initial readiness** failure in the canonical
`ExternalChanges` fixture. It is not the old production native-picker-return
Controls timeout and is not a reproduction of managed `File.Replace` 1175.
The fixture replaces the native dialog service with GacUI `FakeDialogService`;
the shipping Windows dialog normally uses a different `GetSaveFileName` route.
wx-like remains deferred and unchanged.

### Root cause and actual asynchronous chain

The observer directory was 190 UTF-16 units, but a real existing child named
`external-AutomaticOverwriteModalSecondChangeRetainsNewAuthorAndDirty-state.json`
made its complete path 270 units. The SDK enumerates all directory entries before
applying the selected file filter, so an unshown JSON entry can affect an ASS
picker. A short directory alone does not establish that its children fit.

The first, unmodified-business invocation reproduced the original five-second
ready failure without a continuously attached debugger. Its failure-only full
dump showed the UI thread still observing the modal window, while the actual
`FileDialogViewModel` had `isLoadingFiles=true`, `loadingTaskId=1`, and its queue
had `executing=true` with zero queued tasks and no active enumeration worker.
The main asynchronous task queue was empty; its remaining delays were ordinary
Gac UI timers, not a pending file-enumeration completion.

A later breakpoint on the original binary's verified rejection branch recorded
`GetFullPathNameW` requiring **271** characters for that **270**-unit input, while
the SDK supplied a fixed **261**-character buffer. The failure branch constructs
and throws `ArgumentException`; this was a pre-throw branch observation, not a
captured application exception record. The final directed trace supplied the
actual caller chain:

`ThreadPoolQueueFunc` -> `FileDialogTaskQueue::Execute` worker ->
`FileDialogViewModel::RefreshFiles` worker -> `WindowsFileSystemImpl::GetFiles`
-> `FilePath::operator/` -> `FilePath` constructor ->
`WindowsFileSystemImpl::Initialize` capacity rejection.

Source inspection completes the ownership chain: the exception leaves the
worker before it queues its UI completion; the SDK thread-pool wrapper catches
and discards it. The dialog queue never reaches its normal empty-queue reset,
and the UI completion that clears `isLoadingFiles` is never posted. The Save As
filename/accept steps therefore cannot begin. This is not slow subtitle saving
or a demonstrated deadlock in the UI thread.

The fixed-buffer implementation entered Aegisub with native-host commit
`6fe4ea06c404e22682ea45d2a1ca8b2288787ea7`, whose pinned SDK already contained it
and whose runtime compiled `VlppOS.Windows.cpp`. The packaged SDK implementation
is traceable to import commit `c4302be57721ef2da67bbcd907871497d71c536d`.
`5aac6279f` is a later SDK upgrade, not this defect's Aegisub introduction.

### Repair boundary

The existing fingerprint-checked CMake adaptation now prepares a build-local
`VlppOS.Windows.cpp`; it does not edit the pinned submodule. Only
`WindowsFileSystemImpl::Initialize` changes: current-directory, full-path,
short-name and long-name queries allocate the capacity returned by the API,
accept only a complete successful fill, and construct strings from the written
length. Short/long-name lookup may still return zero for a nonexistent Save As
target; the already resolved full path remains valid in that existing case.

No path is shortened, no larger fixed limit or new extended-path prefix is
introduced, and no scenario, assertion, timeout, file filter, playback policy
or general thread-pool exception policy is changed. This removes the observed
normalization exception, not every possible cause of a worker exception.
Other SDK filesystem operations and general asynchronous error propagation
remain outside this repair; it is not a claim of universal Windows long-path
support, UNC/drive-relative redesign or cross-platform acceptance.

### Five-invocation budget and retained failures

The newly authorized allowance was **at most five runtime invocations**. Each
retained the original 190-second business, 200-second canonical supervisor,
five-second HTTP and five-second ready waits; the external limit was 300 seconds
including at most 60 seconds cleanup. Failure capture was at most 45 seconds,
also bounded by the original supervisor's remaining time. The arm phase of the
three breakpoint diagnostics was separately limited to 15 seconds within those
same deadlines. All five invocations are consumed; earlier budgets are not reset.

| Invocation | Actual outcome and evidence limit |
| --- | --- |
| 1 | Same readiness failure; failure-only capture completed and detached successfully. Full hang dump and all-thread stacks retained. No continuous debugger before the failure. |
| 2 | Diagnostic failure: global C++ EH filtering first caught a Windows input-method component exception, not the candidate defect. HTTP timed out before Save As opened; nested command path escaping caused dump error 123. No dump; not a picker-hang reproduction. |
| 3 | Exact SDK capacity-rejection branch hit: existing input length 270, required capacity 271, actual capacity 261. A CDB conditional-command syntax error stopped the later stack/dump commands. Partial evidence only; forced debugger detach and the original scenario failure are retained. |
| 4 | Exact caller stack and a memory dump obtained at that same branch, with actual detach and live target afterward. One memory page was skipped; CDB then failed with a nested-script error and debugger access violation. The collector remains **failed**, not a complete successful capture. The diagnostic pause itself affects the ready-wait observation. |
| 5 | Actual repaired integration fixture: original complete `ExternalChanges` workflow **43/43 passed**, normal exit, no timeout. Business/worker report 57.671 seconds, canonical supervisor 59.046 seconds, outer 59.642 seconds, outer cleanup 28 ms. Failure-only collector configured but not invoked. |

All owned processes and the fixture listener were cleared. The last invocation
used an output directory of 198 UTF-16 units; the corresponding previously
failing child is **278** units and exists. It did not evade the failure by moving
to a shorter path or deleting long-named evidence. The original named checks
include `SaveAsNativeBasenameResolvesExactOutputDestination`,
`SaveAsStopsWatchingPreviousTarget`, `NewRetiresPreviousWatchResult` and
`LoadRetiresPreviousTargetWatch`; acceptance is the full unchanged workflow,
not just observing `file_loading=false`. Recorded snapshots show the loading
state becoming ready about 708 ms after the click receipt, within the unchanged
five-second condition wait; this is one scenario observation, not a benchmark.

### Version-bound build and analysis

Executed source: base `3e23c05df19ee49483a0ae02380cfb5818d754db` plus
`cmake/Gacui.cmake` blob `ab16ef40f846bc7321de2b343f39e728f2416081` and
`cmake/GacuiAsyncDelay.cmake` blob `bffe90378dbda7683ad2268bfa10e9cc4bc8e8e8`.
The later documentation reconciliation does not change the tested code.
Windows x64 / RelWithDebInfo is the validated configuration. Native/logical
client dimensions show approximately 1.25x scaling; no direct DPI field was
retained, so this run does not independently establish a numeric DPI value.

| Actual validation | Result |
| --- | --- |
| `gacui-preferences-http-smoke` build | Exit 0, 59.497 seconds after the retained configuration correction |
| Separate no-wx `AegisubGac` build | Exit 0, 28.646 seconds; existing configuration preserved |
| Full `test-aegisub` | Exit 0, 43.698 seconds; XML: 2986 cases = 2946 completed + 40 skipped, zero failures/errors |
| Independent fresh compile database | Runtime entry selected, not gacgen; patched source matches both actual builds; generated DB unchanged |
| Full baseline/current clang-tidy | Both exit 0, no printed errors; zero new modernize/performance diagnostics; three added readability diagnostics retained (complexity and two integer-to-bool conditions) |

The actual fixture SHA-256 is
`C6A66B9F6BB345A8829B5AF380483BCB09898C3E24E4776F88349A6EB0E19D8A`;
the separately built no-wx product SHA-256 is
`1E908F3A6068287B2599292E74971350ACB6E242CF9BF63C3E608F8175C642BE`.
Both generated project files compile the patched SDK source, not the original
vendor TU. Only the previously approved third-party libass DLL was staged for
the final fixture; no product binary was borrowed from the diagnostic worktree.
The full-C++ run preceded that deployment step and retains its own 40 skips.

The first configure failure is retained: a preparatory .NET text read removed
the source BOM while CMake preserves it. The expected source fingerprint was
corrected using an actual CMake read/hash; the guard was not weakened. The first
tidy environment-preparation quoting failure is also retained; corrected
preparation used the original fixed phase deadline, not a new analysis allowance.

Budget, freezes, all five summaries, build/full-C++ results, tidy logs and final
merge receipts are under `build-dir/artifacts/picker-readiness-20261027/`.
Raw invocations 1-4 remain in the `gac-font-cli` worktree under
`build-gacui/replace-native-diagnosis/picker-20261027-01` through
`picker-20261027-04`. Raw final integration output is under
`build-gacui/replace-native-diagnosis/picker-20261027-05/artifacts/gacui-preferences-http-fac75cbc6dc0449f8baddd4a5ae01859/`.
The retained runtime script/arguments reproduce the scenario but do not grant
another run after the exhausted allowance.

This closes the specifically diagnosed fixture readiness failure in the named
configuration. A1, the old production Save As Controls timeout, historical 1175
and original VIDEO-002 retain their separate unknowns. No new CLI, Recovery,
shipping native-chooser GUI, physical-audio or other-platform acceptance is claimed.

## Earlier bounded repetitions and observer repair, 2026-10-27

The newly approved repeat batch allowed at most two runs per line / eight total
within 30 minutes including cleanup, without relaxing each scenario's limits.
**Six ran (four passed, two failed); two further runs were cancelled without
starting after the first failure on their line.** All runtime ended before the
fixed batch deadline. No product changes were made during that batch, and no old
budget was reset.

| Line | Actual new result | Conclusion |
| --- | --- | --- |
| A1 Export filename guard | Two Recovery runs, each 6/6; original 211-UTF-16 filename path preserved | Guard not reproduced; root cause still unknown. These use the A workline's `316a1dc1a` binary, with equivalence checked only for the relevant ASS-only picker path, not a current full-product regression. |
| Save As / HTTP Controls | Two Observation runs, each 10 checks and 142/142 HTTP responses, normal exit | Old timeout not reproduced; failure-only collector armed but not invoked. |
| Managed File.Replace 1175 fixture | First run failed; second cancelled | Not 1175: the old 45-row boundary completed, then Save As initial readiness remained `file_loading=true` in the last published state. Failure preceded filename input and acceptance; it is distinct from the old post-picker Controls timeout. |
| Video Next workflow | First run failed; second cancelled | Controls timed out after the VFR reverse input; frame 99 exists at path length 259, frame 100 is absent at 260, and an unsaved-changes modal is visible. This exposed a separate test observation-output defect, not an established decoder failure. |

At the end of that earlier batch the fixture picker stall remained unresolved;
the later diagnosis and repair above supersede that status. The original state
alone could not distinguish enumeration, completion or publication failure.
Its CDB error blocks had zero hits, no dump was captured, and 4219 CLR
first-chance notifications are retained as possible timing perturbation.
The full batch summaries are in `build-dir/artifacts/bounded-reproduction-20261027/`;
the original A, C and video workline artifacts are retained, not replaced by
successful integration results.

A separately authorized **one-run repair verification** then passed the same
259-to-260 observation-file boundary and the complete video workflow on the
actual integration build: seven IDs, 13 records, 64 checkpoints, 42 independently
checked drawn frames, two normal same-profile lifetimes. The observation helper
now normalizes each complete artifact path through the existing native-path
adapter; no video/playback policy, retry, scenario or timeout was changed.
Introducing commit: `2471fe711d`. Exact source/binary identity, raw results,
full-C++ skips, the failure-chain evidence limit and the exhausted **1/1**
allowance are recorded in the [video follow-up](gacui-video-leftovers.md#integrated-repair-acceptance-2026-10-27).

That observer-only repair did not close A1, the old save timeout, 1175, the new fixture picker
stall or the original VIDEO-002 report. wx-like remains deferred, not implemented.
The earlier acceptance below retains its original version binding and is not a
claim that those earlier tests were rerun after this observation-only repair.

## Earlier combined-version acceptance, 2026-10-27

The two newly reproduced defects are repaired and accepted in the named Windows
configuration. **This is not a claim that every historical leftover is fixed.**
A1, the old Save As Controls timeout, independent managed File.Replace 1175,
and the exact historical VIDEO-002 cause retain their unknowns below.

| Change | Origin / integration |
| --- | --- |
| Shared Touch native path and original-error repair | exp `40fa5786422b782c697da3e2f4d9509769ee2e38` -> Gac `220918b44` |
| Paused, unfocused visible-frame intent repair | video workline `632516c9ae7becd3e908bef134f3fbd00055a50e` -> Gac `bf0264a11` |
| Explicit wx-like deferral | `d2600fdfb`; no playback-policy implementation |

That earlier executed source is `bf0264a112c73563b92faf18be6cc0a25009cbf4`,
tree `df88223d1f827663db7ee171403574014cdbe6aa`. Its immediate reconciliation changes
only documentation. Windows x64, RelWithDebInfo and 120 DPI are the GUI scope.
The no-wx product is rebuilt in this integration worktree, not borrowed from B.
Its SHA-256 is
`87F21485FCB3150AC9F30FA348164A19AD35117AF7A95FFAADFA3CDE77842005`.

| Actual final validation | Result |
| --- | --- |
| `AegisubGac`, `Aegisub`, `test-aegisub` build/full test target | Exit 0 in 99.473 s; 2986 total = 2946 passed + 40 skipped, no failures/disabled; Plugin Bridge OFF |
| Separate no-wx `AegisubGac` build | Exit 0 in 39.379 s; original build configuration preserved |
| Separate font CLI equivalence | 13 pairs / 26 processes, passed; scenario 11.772 s, outer 12.214 s; 180 s total and 15 s per process |
| Final real-entry video/editor/profile workflow | Seven exact case IDs, 13 records, 64 checkpoints including 42 drawn; 42.725 s business + 1 ms cleanup, outer 44.199 s; two normal lifetimes, exit 0 |
| Primary pixel review | All 42 actual RGBA files independently decoded; maximum RGB error 1 under the unchanged limit 4; native CFR/VFR endpoint screenshots inspected |

CFR visible-arrow burst goes from 51 to 63; VFR goes from 44 to 56. Frame input,
accepted/displayed/uploaded/drawn identities and independent barcodes agree.
The two real cache paths are 270 and 271 UTF-16 units; the fixed artifact-root
choice guaranteed 262-271 before launch, without selecting hashes or shortening
paths. Media paths are 230 units, and both use the real FFmpegSource provider.
Complete ASS/document/history/selection and the separate timing draft survive
all inputs. Rebind discards only the timing draft; Undo restores the source
content, followed by normal close and a second lifetime using the same profile.

| Requirement | Evidence |
| --- | --- |
| Track geometry and actual frame delivery | `EntryVideoTrackClickDrawsIndependentFrameBarcode` |
| Individually drawn visible steps and accumulated burst intent | `EntryVideoVisibleFrameSpinnerDrawsEverySequentialFrame`, `EntryVideoVisibleFrameSpinnerBurstRetainsLatestIntent` |
| Separately configured canonical Next/Previous routing | `EntryVideoConfiguredNextCommandBurstAndReverseRetainSource` |
| Typed draft versus step, Enter and focus loss | `EntryVideoFrameInputDraftStepEnterAndBlurStayDistinct` |
| First/last boundary and complete dirty-document/draft ownership | `EntryVideoBoundaryInputPreservesDirtyDocumentAndTimingDraft` |
| Source bytes, Undo and two normal same-profile lifetimes | `EntryVideoSameProfileRestartPreservesSourceFilesAndClosesNormally` |
| Shared Touch content/time, creation and original error | `lagi_io.touch_long_windows_paths_updates_time_without_changing_contents`, `lagi_io.touch_creates_long_windows_paths_and_missing_parents`, `lagi_io.touch_reports_the_original_file_open_failure` |

This consumes the separately declared final video **post-fix 1/1** allowance;
B's directed **3/3** remains exhausted with B1/B2 retained. It is not a reset of
the earlier CLI/Recovery batch. CLI remains separate-process evidence, not part
of the same GUI lifetime. No new Recovery, CLI-startup GUI, middle-seek, active
playback, other-provider, physical-audio or other-platform acceptance is claimed.
The 40 optional/configuration skips are not passes. Earlier accepted Recovery
and startup results retain their own source/binary bindings.

Final receipts are under `build-dir/artifacts/legacy-resolution/`, including
`final-source-freeze.json`, `final-binary-freeze.json`, `final-unit.xml`,
`final-cli/report.json`, `final-video-outer.json`, `final-video-summary.json`,
and `final-primary-pixel-review.json`. Raw GUI output is under
`build-dir/artifacts/video-leftovers-integration-native-touch/gacui-entry-persistence-3cd3369694a94731947f242c4ea257ec-profile Ω space/`.
Failure artifacts and the independent A/B/C worktrees are retained because
several historical failures still need their original evidence. No scratch
native diagnostic harness is presented as a production repair.

## Evidence status, not blanket closure

| Item | Established result | Remaining boundary |
| --- | --- | --- |
| Visible frame-arrow intent | Reproduced and repaired: twelve paused, unfocused visible-arrow clicks from frame 51 used to request/draw 54 instead of 63. Both workline and final integration now reach exact independent pixels. | See the [video follow-up](gacui-video-leftovers.md) for repair and actual version-bound acceptance; it is not proof of the historical VIDEO-002 cause. |
| GAC-VIDEO-001 | The blank-track adapter gap has an established introducing commit and local repair; current representative track coverage is recorded separately. | The original report never recorded a media identity. No unspecified original video is owed by the user. |
| GAC-VIDEO-002 historical report | The old report and later representative tests are retained. | Its original environment and introducing defect remain unknown; do not assign the later visible-arrow defect to that earlier report. |
| A1 native filename guard | One new full Recovery run passed its six named checks; the original 211-UTF-16-unit Export path was retained. | The guard did not recur. Root cause and introducing defect remain unknown. Failure-only observations were not exercised. |
| Save As / HTTP Controls timeout | One new Observation workflow passed 10 checks and all 140 HTTP responses, including saved bytes/state. | The retained timeout did not recur and was not fixed. The native collector did not execute. |
| Shared cache Touch boundary | B2 exposed an existing FFMS index cache of 260 UTF-16 units; B1 had 259. Tests-first and the actual native test binary confirmed a separate shared `Touch` long-path/error-reporting defect. | The exp-first repair and post-fix application acceptance are recorded with the video follow-up; this does not explain the independent historical 1175 failure. |
| Managed File.Replace 1175 | One deployment failure was retained; after staging the missing third-party runtime, the full canonical ExternalChanges workflow passed all 43 checks under CDB. | No native error block was hit; the failing NTSTATUS, blocking owner and root cause remain unknown. This is the fixture's external-write operation, not product Save As. |

A passing run is not a repair for an unreproduced historical failure. Unknown
introducing commits remain unknown instead of being replaced by the first
commit that happened to contain a test operation.

## Save As timeout: what the retained evidence actually shows

The two old failures occur at the first HTTP Controls request after the native
picker helper returns. The helper only establishes that the chooser is hidden;
it does not establish that synchronous `GetSaveFileName` returned, nor that
`EditorWindow::SaveDocument` reached its Save As callback. The expected saved
file was absent in Observation, while Visual retained its original destination
sentinel; neither contained evidence of a newly completed save.

The Observation failure occurred after the workflow handoff repair and contains
successful sequence 1-8 retirement receipts. Its failing Controls request precedes
the next workflow publication. Therefore the old mailbox-owner bug cannot be
assigned as this timeout's root cause without further evidence. The historical
EXE hashes survive, but the artifacts did not record enough source/script identity
to bind those failures to an exact source commit.

The current failure-only collector is armed before failure inventory collection.
A native all-thread stack and dump can distinguish a blocked common dialog,
Save As owner/staging/rename, and Controls main-thread execution if the fault
recurs. It does not reconstruct preceding phase timings. No added product seam,
inflated HTTP timeout, or speculative save fix was justified by the new pass.

New allowance use: **1/2**, with the remaining invocation reserved for an
evidence-based diagnostic correction rather than an unchanged retry. The fixed
total bound is 400 seconds including at most 60 seconds cleanup; HTTP remains
three seconds. Evidence lives in the integration worktree at
`build-dir/artifacts/legacy-save-followup/`, including `freeze-run1.json`,
`run1-summary.json`, `findings.json` and the raw `run1` directory.

## File.Replace 1175: native evidence and limitations

The retained failure is `External-Write -> System.IO.File.Replace`, HRESULT
`0x80070497` / Win32 1175, before the next Reload prompt. Source/destination
lengths were 162/153 UTF-16 units; it was not the independently repaired long
path case. The historical handle scan found no matching *queryable* handle,
not proof that no owner existed. `65ae9211fe16b602c318b56c80f80faa617d0059`
introduced that fixture operation, not a proven defect.

Actual loaded KERNELBASE `10.0.26100.9711` disassembly identified four 1175
error blocks. One has both allocation-failure and negative
`NtSetInformationFile` predecessors; its marker alone cannot establish a
failing NTSTATUS. The directed harness stops at those native error blocks,
retains raw registers/stack and only then attempts an identity-bound owner
snapshot. None was hit in the two formal runs.

Scene 1 failed because libass was missing, after nine partial stages. This was
a deployment failure, not 1175. Only the verified third-party `ass.dll` was
staged; the fixture EXE/PDB and reviewed scripts were unchanged. Scene 2 passed
43 exact canonical assertions in 65.090 seconds; its outer elapsed time was
67.319 seconds. It exited normally, with no remaining owned process or listener.
The attached debugger recorded 3,883 CLR first-chance notifications. Debugger
timing perturbation is explicit, not dismissed as harmless logging.

New allowance use: **2/3 directed**, **0/1 repair acceptance**. Canonical HTTP
5 seconds, worker 190 seconds and supervisor 200 seconds remained unchanged;
the diagnostic outer bounds were 600 seconds work plus 60 cleanup. No unchanged
third retry was performed. Calibration/transport failures and successful
corrections are retained separately and are not product invocations.

Evidence remains in the `gac-font-cli` worktree under
`build-gacui/replace-native-diagnosis/`: `final-summary.json`,
`scene1-summary-and-preflight.json`, `scene2-summary.json`,
`deployment-libass.json`, and the complete scene directories. Diagnostic
instrumentation remains an ignored experiment, not a product patch.

## A1 and deferred wx-like policy

The [Recovery follow-up](gacui-lua05-recovery-followup.md#native-picker-follow-up-a1-remains-open)
records the additional A1 run and why its original failure remains open.
The failure-only helper draft is retained together with its caller on the
scratch worktree; it is not relabelled as a verified production repair.

[wx-like middle-seek](gacui-middle-seek-current-diagnosis.md#product-decision-defer-wx-like-behavior)
is explicitly deferred. It means a possible future wx-style click/drag and
playback-continuation contract, not a Windows theme or a framework dependency.
Current Gac restart-gated active seek, START/EXACT distinctions, actual draw
freshness and matching audio acknowledgements are unchanged. A future choice
must define press/preview/commit/cancel, natural completion versus explicit Stop,
and same-target behavior together. This session does not select that contract.

## Shared Touch evidence and diagnostic supervision failure

The FFMS cache name contains a decimal hash. B1 and B2 had equal run-root
lengths, but their cache basenames differed by one digit: the complete existing
index paths were respectively 259 and 260 UTF-16 units. Both indexes were
855 bytes. FFMS indexing completed, then `agi::fs::Touch` failed before the video
source could be published. B2 never reached the repaired spinner behavior.

Three necessary regression tests were written before production edits. The
unmodified production binary failed all three tests; its first existing-file
assertion stopped at the 260-unit ordinary absolute path, so the red run did
not execute all later path-form combinations. Actual CDB observation of that
binary showed unprefixed `CreateFileW` returning `INVALID_HANDLE_VALUE` with TEB
last-error 3, followed by `SetFileTime` returning false and replacing it with 6.
The unchecked implementation is an ancestor change from
`1e0f08c0ed8e857e2d251cc93d80dbc77d9a4968`; the earlier mapping/access/Copy
repair did not modify this independent Touch operation.

The CDB session also had a **diagnostic supervision failure**. Its watchdog
compared a JSON-decoded DateTime with an ISO string and exited on a false
identity mismatch instead of supervising the owned session. Actual elapsed
time was 456.118 seconds against the 300-second bound. The owner then verified
the process handle's creation ticks and image path and terminated only the
owned CDB tree; cleanup receipts record no remaining owned processes. This is
not a normal exit or a bounded successful diagnostic. The raw native observations
remain valid evidence, but do not erase that supervision failure. No CDB retry
was performed, and the failed watchdog is not shipped as part of the repair.

Exp evidence is retained under `build-dir/artifacts/touch-longpath/`, including
`tests-before-fix.json`, `red.xml`, `red-summary.json`, and `native/server.log`,
`native/watchdog-result.json`, `native/closeout.json`,
`native/cleanup-verification.json`. Subsequent verification uses owned process
handles and fixed `WaitForExit` deadlines rather than that JSON identity check.