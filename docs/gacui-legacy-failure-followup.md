# Legacy failure follow-up

This follow-up was explicitly requested after the CLI/Recovery batch. It does
not reopen deferred feature work or implement wx-like middle-seek behavior.
The user confirmed `exp-probe-gac` as the integration destination and required
preservation of all existing uncommitted work. No push is authorized.

## Final combined-version acceptance, 2026-10-27

The two newly reproduced defects are repaired and accepted in the named Windows
configuration. **This is not a claim that every historical leftover is fixed.**
A1, the old Save As Controls timeout, independent managed File.Replace 1175,
and the exact historical VIDEO-002 cause retain their unknowns below.

| Change | Origin / integration |
| --- | --- |
| Shared Touch native path and original-error repair | exp `40fa5786422b782c697da3e2f4d9509769ee2e38` -> Gac `220918b44` |
| Paused, unfocused visible-frame intent repair | video workline `632516c9ae7becd3e908bef134f3fbd00055a50e` -> Gac `bf0264a11` |
| Explicit wx-like deferral | `d2600fdfb`; no playback-policy implementation |

The final executed source is `bf0264a112c73563b92faf18be6cc0a25009cbf4`,
tree `df88223d1f827663db7ee171403574014cdbe6aa`. Later reconciliation changes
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