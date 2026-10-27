# VIDEO-02 causal observation and selected acceptance

## Status and scope

The selected **B1–B7 real-entry diagnostic passed in run-12**, against the
combined source based on `43bfe1484`, Windows x64 RelWithDebInfo at 120 DPI.
The owned process saved its complete ASS checkpoint and exited normally with
code 0. Business time was 56,370 ms; separate cleanup was 2 ms.

This is selected diagnostic acceptance, not unrestricted VIDEO-02 completion.
The result deliberately remains `acceptance_status=partial`: capture-loss was
not driven, physical screen/audio behavior was not measured, other platform/DPI
configurations were not exercised, and GAC-VIDEO-001/002 remain separate reports.
Run-09's hidden subtitle-picker stall is an unresolved retained failure, not
proven fixed by later successful launches.

The first additional five-invocation allowance and the second additional
five-invocation allowance are both exhausted. The second allowance had four
failed entries followed by run-12's success. All earlier failures, matching
binary identities, raw reports and negative offline cases remain retained.
The historical sections below describe failed intermediate versions; the latest
selected acceptance and remaining limitations are summarized in the final section.

The user explicitly deferred wx-like behavior. This candidate retains Gac's
immediate press seek, routed held-move/release behavior, START mapping,
restart-gated active seek, source freshness, actual draw gate and matching
audio acknowledgement. It does not change the player policy or close the
separate historical GAC-VIDEO-001/002 reports.

The current binary and source evidence are Windows x64 / RelWithDebInfo only.
Physical input, screen scan-out, physical audio continuity/latency, other
platforms/DPI and the real-entry capture-loss route are not accepted here.

## Owned observations

- `AudioWaveform` records actual press, held move, release and cancellation,
  with a stable per-gesture ID and an explicit cancellation cause. The workspace
  adapter records its actual existing milliseconds-to-START-frame result.
- `PlaybackController` records Begin/Seek/phase/Finish/Stop and the audio command
  issuance boundary. Phase records describe the pre-transition state and
  `next_phase`; they are not post-transition snapshots. Stop/Finish copy owned
  range, source generations, expected audio ID and actual sampled audio state
  before retiring ownership. Untyped external Stop callers remain `External`;
  the actual video Stop command is separately identified.
- `AsyncVideoProvider::RequestFrame` returns the submitted delivery tuple from
  the existing pending-request lock. This is submission identity, not a promise
  that a later worker consumes it unchanged after coalescing/content updates.
  The session exposes its existing accepted tuple rather than reconstructing it.
- Every surface upload retains that packet's tuple, including source-texture
  reuse. An observation at the existing `DrawBitmap` submission binds the
  rendered tuple to the drawn revision. It does not represent parent Present or
  physical display. Raw-source uploads without a packet keep a missing tuple.
- The entry-only sink is opt-in through `profile/artifacts/video02.trace-enable`.
  It reserves 32,768 typed records, uses one UI-thread sequence and steady-clock
  timestamps, and marks overflow explicitly. Callbacks copy values without file
  I/O or re-entry. Serialization occurs in a workflow observation; callbacks are
  removed before the workspace is destroyed.

The actual delivery order is request → upload consumer → accepted publication
→ draw, not request → acceptance → upload. Cached acceptance reuse has a
separate event. Snapshot `submitted_version=null` after request retirement is
not fabricated as a zero tuple.

## Diagnostic driver and invariants

The dedicated selector is `-Video02Workflow` in
`tests/smoke/run-gacui-entry-persistence-http-smoke.ps1`.
The intended stages remain B1 paused, B2 active held/same-frame/reverse/release,
B3 natural completion, B4 explicit Stop, B5 endpoints, B6 Escape cancellation,
and B7 save/normal teardown. Their implementation is not evidence of execution.

The owned CFR/AAC fixture has 80 video frames at 25 fps; the selected FFmpegSource
audio timeline has 165,088 samples at 48 kHz. The scenario creates a four-row ASS,
an actual text/history edit and an independent timing draft. It records the
waveform-focus transaction separately before establishing its baseline. The
baseline covers full observable ASS/row IDs, selection/bookmark, fields/draft,
revision and undo/redo availability, not the inaccessible full undo-stack data.

SDK IO `MiddleUp` delivers a held `MouseMove` before `MouseUp`. Consequently B1
uses an owned-window native middle down/up pair to express stationary release;
B2–B6 must account for the actual IO event sequence. Neither is physical input.
Logical/device coordinate conversion follows the observed DPI contract, not
trial offsets. Fresh Controls/native owner and ancestor/client containment
remain mandatory.

## Retained execution results

Artifacts are under `build-dir/artifacts/video02-observation/`.

| Invocation | Actual result | Evidence and consequence |
| --- | --- | --- |
| Initial entry 1/2 | Failed before B1, 5,297 ms business / 122 ms cleanup | Native FFmpegSource runtime was missing. `run-01` retains the explicit loader error. `provider-staging-correction.json` and `provider-load-probe.json` identify the added existing runtime; subsequent invocations loaded the media. |
| Initial entry 2/2 | Failed before B1, 5,214 ms business / 141 ms cleanup | The scenario incorrectly required one same-bounds CustomControl. The real display wrapper and waveform input control form a strict ancestor chain with the same allocation. |
| Additional selector repair 1/1 | Failed before B1, 17,445 ms business / 136 ms cleanup | Media and owner selection succeeded, but body-history setup expected replacement after select-all followed by a leading `{`. Existing editor behavior wraps the selected text. `run-03` retains the actual text, input requests and script stack. |

The original allowances are exhausted. Each entry retained the 180-second business,
15-second cleanup, 3-second HTTP, 200-second supervisor and 205-second outer
limits. There was no automatic retry or deadline relaxation. Owned-process and
listener absence were checked after the failures. New continuation invocations
are counted separately by `continuation-five-budget.json`; old counters and raw
reports are not rewritten. Cross-invocation limits do not belong in scenario
result metadata; the obsolete hardcoded value in run-04 remains preserved.

The selector repair has offline red/green evidence in
`build-dir/artifacts/video02-selector-offline/`: the real strict wrapper chain
fails the old rule and passes the corrected unique-owner-chain rule; a sibling
duplicate remains rejected. The third invocation also crossed that selection
boundary, but this is not a B1 pass.

The body setup now uses focus → select-all → Delete → a fresh empty-body guard
→ full Type, rather than typing a leading brace over a nonempty selection.
The existing `subtitle_edit_ops.autoclose_wraps_selected_text_with_braces` test
and the retained actual input/text establish that selection wrapping is intended
product behavior. Offline protocol tests in
`build-dir/artifacts/video02-body-setup-offline/` changed from 2 failures / 1 pass
to 3 passes, including a negative case that forbids Type when Delete did not
clear the body. Runs 04 and 05 crossed the corrected body setup in the real GUI. Both selector
and body-setup mistakes originated in this uncommitted scenario, not an existing
product commit.

Independent review found no new source-level blocker in that replacement
sequence. The offline stub proves the input protocol, not native editor success;
it must not be reported as a passed real-input stage.

The ASS position prefixes were also checked as literal code points. All six
contain one U+005C; the apparent doubled slash in a JSON rendering was not a
source bug. The position tags and pixel oracle were not changed to obtain a pass.

## Continuation failures and causal boundary

| Invocation | Actual result | Evidence and consequence |
| --- | --- | --- |
| New five-invocation budget 1/5 (`run-04`) | Failed at B1 preflight, 10,293 ms business / 152 ms cleanup | The scene rejected every popup. The retained popup was a same-owner passive Tooltip containing only a Label. Body-history setup and the independent timing draft succeeded. |
| New five-invocation budget 2/5 (`run-05`) | Failed at B1 exact target assertion, 9,581 ms business / 136 ms cleanup | Native middle down/up retired the verified passive Tooltip, delivered Press then Release with no HeldMove, and caused exactly one paused seek. The actual target was 1,287 ms / frame 33 instead of 800 ms / frame 20. |

The Tooltip correction admits only an empty-title Tooltip with exactly one Label
content control and verified current PID, distinct HWND and direct main owner
and parent. Menus and interactive Tooltip contents remain rejected. A fresh
post-pair observation must contain no popup. Offline retained-tree red/green
changed from 1 failure / 4 passes to 5 passes; run-05 confirmed actual retirement.
This preflight mistake originated in the new uncommitted scenario.

The run-05 sender encoded device point (802,210), while its computed logical
roundtrip was (641,168). The trace instead implies logical client x=802.
The retained device client 2000x1250 versus logical client 1600x1000 and SDK
conversion source exclude the raw-pixel hypothesis. The native helper restores
the caller DPI context after querying bounds, then calls cross-process
PostMessage. SDK HTTP IO converts and invokes the listener within the process.

The third continuation invocation was a two-process hidden-window transport
probe, charged to the same five-invocation allowance. Its fixed limits were
20 seconds business, 5 seconds cleanup and 30 seconds outer supervision.
The same native LPARAM (802,210) arrived as (1003,263) under an Unaware sender
and unchanged as (802,210) under PMv2. Both phases retained the same sender thread,
receiver PID/HWND/thread, 120 DPI and verified restored caller context.
Applying the existing SDK conversion to these raw values gives exactly the
run-05 observed 1,287 ms / frame 33 versus intended 800 ms / frame 20.

This is controlled evidence for sender-context-dependent native coordinate
transport and supports a scoped PMv2 fix in the new test helper, not a player or
SDK coordinate change. The run-05 historical caller context and receiver raw
lParam remain unobserved; they are not filled in from this later experiment.

The probe itself remains failed: the receiver encountered Access denied in its
publication path and exited 1 without normal close. All four raw messages were
retained, but their useful local evidence does not turn the whole probe green.
The error omitted a native/managed stack, so the exact publication sub-operation
is not claimed. Both owned processes were subsequently confirmed absent.
See `build-dir/artifacts/video02-native-dpi-offline/causal-conclusion.json` and
`native-dpi-continuation-3-cleanup.json`. The original failed result and raw
messages are unchanged. No player policy defect is established by these
setup/transport failures.

## First continuation results and retained boundary

| New allowance slot | Actual result | Evidence |
| --- | --- | --- |
| 3/5: native transport probe | Overall failed; 965 ms outer / 31 ms cleanup | Controlled Unaware/PMv2 raw-message contrast retained; publication AccessDenied and receiver exit 1 remain failures. |
| 4/5: `run-06` | Failed at B2; 26,154 ms business / 135 ms cleanup | Scoped-PMv2 sender restored correctly and B1 passed at 800 ms / frame 20. B2 routed input and final release draw/audio-ack gate succeeded, but playing snapshots were pending or uploaded-before-draw. |
| 5/5: `run-07` | Failed at B2; 30,872 ms business / 129 ms cleanup | B1 passed again. The post-render candidate produced strict Playing/current-drawn samples, but the later dedicated checkpoint started after natural completion. |

Slots 1/5 and 2/5 are recorded above. All four real entries kept the original
180/15/3/200/205-second business/cleanup/HTTP/supervisor/outer limits. No counters,
old reports, assertions or timeouts were reset. All owned PIDs and port 8993 were
verified absent after termination. Failed cleanup is not normal B7 teardown.

### Corrected native sender boundary

`PostEntryMiddlePair` now borrows the actual owned target's PMv2 context for both
native posts and restores the exact returned token in finally. It records actual
before/effective/restored context, preserves partial Down/Up receipts, and reports
both primary and restoration failures. The device conversion and independent
SDK roundtrip oracle are unchanged. This defect originated in this task's new,
uncommitted helper; there is no historical introducing commit.

Offline actual-method tests in `build-dir/artifacts/video02-native-dpi-helper-offline/`
changed from 0/5 to 5/5: `BothPostsUseTargetPmV2`, `RestoreAfterDownFailure`,
`RetainDownAndRestoreAfterUpFailure`, `RejectNonPmV2Target`, and
`PreservePrimaryAndRestoreFailures`. The complete injected ResizeProbeDesktop
class compiled without instantiation or native calls. Runs 06/07 establish the
specified real-input correction, not a cross-platform or physical-input claim.

### Sampling candidate and duplicate checkpoint defect

The 100 ms workflow timer can run in the same async batch after a playback request
or accepted/uploaded frame, before the next normal render. In run-06, sampled
requests were only 2.2–3.6 ms old, or a matching draw followed the observation by
11–18 ms. This is a sampling-phase issue, not proof that current draw is impossible.
The measured trace-processing optimization was not implemented: its 22–58 ms
saving did not explain the full 291–397 ms observation cadence.

The opt-in candidate in main.cpp uses the existing host InvokeAfterRendering
point after StopRendering/RedrawContent, with one pending keyed request, a normal
RequestRender only for an existing workflow request, and an expiring activation
scope. Exceptions are reported outside the render stack. Non-VIDEO02 workflows
retain their prior timer sampling. No player state, strict presentation guard,
audio gate, timeout or snapshot identity contract changed.

Historical timer integration was introduced by
`2471fe711d2bdff53ec31587d21d4120a9023f3a`, using the capture-timer foundation from
`6134f79ce73b0e0b74320d1ca48d921ad74ef73d`. Those older checkpoint workflows were
not established as defective; this task's uncommitted strict live-playing
scenario exposed the mismatch.

Run-07 grid26/frame46 and grid27/frame58 both have Playing/audio id 5, no pending,
current_frame_drawn=true, matching accepted/uploaded/drawn tuples and valid RGBA.
Root independently called the original Delivery/Pixels functions on both; the
strict causal chain and barcode checks passed. This read-only replay did not
change result.json or create a B2 stage pass. See
`entry-07-retained-delivery-offline.json`.

The scenario obtained grid27 for its final-release audio gate, then discarded it
and started another Drawn observation. Grid27 preceded natural Finish by
600.681 ms; the next sample arrived 635.534 ms later, already Finishing. This
explains the remaining failed predicate without treating it as missing video.
The precise 635.534 ms was not profiled per function, so it is not all attributed
to PowerShell serialization.

The final scenario correction may validate that same initial sample using the
unchanged complete Playing/current/pending predicate and original Delivery/Pixels
checks; only an ineligible sample enters the existing bounded wait. It never
combines fields across snapshots or retroactively changes run-07. This correction
is offline-validated only (11/11 cases, from a retained 8 pass / 3 fail baseline).
`ReuseQualifiedInitialWithoutWait` covers reuse;
`InitialWrongTupleIsNotHiddenByFallback` and
`InitialBadPixelIsNotHiddenByFallback` prevent a good later sample from hiding
bad initial evidence. Pending/stale/not-Playing and strict fallback cases remain
covered in `build-dir/artifacts/video02-initial-sample-offline/`.
B2 completion, B3 natural completion while held, B4
explicit Stop while held, B5 endpoints, B6 Escape and B7 save/normal close still
require a newly authorized real-entry invocation. Capture-loss remains unrun.

## Other validation and limits

- The post-render AegisubGac build succeeded (`build-04-postrender.receipt.json`).
  The earlier missing direct header include failure remains in `build-01`.
- The new full `test-aegisub` run completed 2,986 cases: 2,950 passed and 36
  skipped, no failure (`unit-03-postrender-summary.json` and its console/receipt).
  This invocation did not request XML; the earlier `unit-02-final.xml` remains.
- Final `gacui_waveform_smoke` and `gacui_playback_smoke` passed their existing
  10 and 8 checks. These controlled component suites do not replace B1–B7.
- All ten changed translation units have baseline/current clang-tidy evidence.
  Final reviewed additions contain no new modernize/performance diagnostics or
  clang-analyzer candidates. Existing diagnostics and readability candidates
  remain. The generated-include analysis failure and preparation failures are
  retained; no check was disabled. See
  `tidy-prep/run-01/diagnostic-selection-postrender01.json` and
  `tidy-prep/run-01/reviewed-modernize-performance-postrender01.json`.
- The first two failed entries' matching EXE/PDB were preserved in
  `pre-tidy-binary/` before the metadata-layout/style rebuild. Runs 03–06 matching
  EXE/PDB are preserved in `pre-postrender-binary/`. The current binary is bound
  by `entry-07-freeze.json`; the final scenario-only correction postdates run-07.

Compilation, static analysis and offline replay alone were not acceptance.
The selected real-input stages were subsequently completed by run-12 below.

## Second five-invocation continuation: selected acceptance

| Slot / global run | Actual result | Retained consequence |
| --- | --- | --- |
| 1/5, run-08 | Failed after B1–B5 passed; 48,999 ms business / 126 ms cleanup | B6 sent the unsupported `Escape` key token. SDK's canonical input token is `Esc`; the product cancellation cause remains `Escape`. B4's metadata also incorrectly reported initial owner 9 instead of the actual UserStop owner 11. |
| 2/5, run-09 | Failed in setup; 15,612 ms business / 279 ms cleanup | An owned subtitle-picker HWND existed but was hidden while its main owner was disabled. No stack from this failure was captured. The exact native root cause is unknown; picker visibility/readiness was not relaxed. |
| 3/5, run-10 | Failed in B3; 28,251 ms business / 4,769 ms cleanup | HeldMove was delivered 361 ms after natural Stop, because separate full observations consumed the short playing interval. It was a valid paused seek, not a completed active-held test. CDB captured stacks and a normal minidump in 4,563 ms and detached. |
| 4/5, run-11 | Failed before the first B3 group IO; 22,805 ms business / 4,120 ms cleanup | The new group's local rectangle named `client` shadowed the HTTP client through PowerShell dynamic scope. Actual Entry-Request therefore attempted Rect.PostAsync. CDB completed in 3,968 ms; this was a script fault, not a native crash. |
| 5/5, run-12 | **Selected B1–B7 passed**; 56,370 ms business / 2 ms cleanup | Exact ordered stages, same owned process/window, complete saved checkpoint and normal exit 0. No further run was started. |

The Esc protocol and metadata corrections have offline 4/4 coverage. B3 now
sends the same real Press/HeldMove commands as a compact group, with fresh
Controls and independently checked native identity/geometry before each command,
plus complete observations before and after the group. Receipts explicitly mark
shared workflow observations and independent HTTP sequences; no stale state is
presented as a fresh snapshot. The trace still requires actual active phases,
exact mapping/restart range, final audio acknowledgement and natural Finish/Stop.
The run-10 late-move counterexample remains rejected. B4 additionally rejects a
UserStop that only arrives in Finishing, while accepting legitimate waiting
phases with audio owner 0. Both causal validators have 9/9 offline coverage.

The local rectangle is now named `nativeClientBounds`; the common HTTP helper
was not changed. `ActualEntryRequestUsesHttpClientAfterNativeBoundsRead` executes
the actual nested helper chain with fake HTTP/native boundaries, reproduces the
old failure and verifies both actual POST method calls after the rename. These
new-scenario faults have no historical introducing commit: they were corrected
before the scenario's first formal commit.

Failure-only diagnostics are opt-in through `-FailureDebugger`. For VIDEO-02,
thread-stack collection and one ordinary `/m` minidump share an at-most-eight-
second collector plan inside the original 15-second cleanup, with a six-second
main wait and seven seconds reserved for target disposal and staging. All waits
share absolute deadlines; insufficient remaining time skips attach. Only the
retained owned PID/path/start time may be used. Legacy environment-variable
collection remains forbidden for this selector. The generic 45-second `/ma`
path is unchanged. Twelve offline cases and the actual run-10/run-11 collection
receipts cover this mode; partial outputs remain explicitly partial.

The run-10 dump was collected after its B3 assertion. Its initial breakpoint was
CDB's attach thread, not an application crash. A bounded offline expansion of
the UI stack reached GetMessageW and the application message loop below system
hook frames. This neither establishes a deadlock nor explains run-09's different
picker failure. Do not substitute these dumps for the missing picker-time stack.

### Actual run-12 coverage

| Stage | Actual evidence |
| --- | --- |
| B1 paused | One native Press/Release seek, no HeldMove/release seek or audio start; frame20 tuple and pixels. |
| B2 active held | Initial actual Playing press; same-frame and reverse motion; five restart-gated delivered phases; final target17 draw/audio ack; qualified current Playing checkpoint frame30. |
| B3 natural completion | Compact real Press/HeldMove while Active; same held gesture crosses final acknowledged range completion; Finish1295 → Stop1301 → Release1312; final73 then paused18. |
| B4 explicit Stop | Real active UserStop, correct original source/range and audio owner11 retirement; held release does not resurrect transport. |
| B5 endpoints | Exclusive end2960 ms retires range; displayed frames74 → source-clamped79 →20 →21 remain paused. |
| B6 Escape | Real `Esc` command emits one `Escape` cancellation for gesture6; late release changes neither issued seek identity nor frame30 draw. |
| B7 save/teardown | Actual Ctrl+S commits the draft and writes the exact four-row ASS/style checkpoint; original source/media unchanged until explicit Save; owned normal close exits0 and disposes. |

Eleven current-delivery checkpoints retain exact source/provider/content/request,
upload/draw revision, guarded RGBA and frame-distinct barcode evidence. Complete
post-focus ASS/document/selection/bookmark/field/history-availability state is
preserved through B1–B6. This is not inspection of an inaccessible full undo stack.

Reproduction uses the existing runner's `-Video02Workflow` selector against a
freshly built `AegisubGac`, a unique ArtifactsRoot, and the owned fixture
`tests/fixtures/media-seek/cfr-aac.mp4`. Every future run still requires an explicit
bounded allowance; these exhausted ledgers do not authorize repeated runs.

The executable/PDB identity remains the post-render build bound by
`entry-07-freeze.json`; `entry-12-freeze.json` binds the final scenario and
failure-diagnostic scripts. The C++ inputs did not change during this second
continuation. The full unit/build/tidy results above remain tied to those inputs.

**Remaining work:** investigate the retained run-09 hidden subtitle picker with
failure-time native evidence if it reappears under a newly authorized diagnostic.
Do not treat that unknown as fixed, infer wx-like parity, or close unrelated
historical video reports because this selected workflow passed.

### Retained run-09 picker investigation

A separate allowance of five invocations was consumed without resetting any
previous ledger. Each retained the 180-second business, 15-second cleanup,
200-second supervisor, 205-second outer and three-second HTTP limits. Failure
collection remained bounded to eight seconds inside cleanup, using only the
owned process and preserving its stacks and ordinary minidump.

| Invocation | Result | Subtitle picker readiness |
| --- | --- | --- |
| 1 | Setup completed; failed the B2 first-press active/audio-owner gate; stacks and dump captured | 303 ms |
| 2 | Setup completed; failed the same B2 gate; stacks and dump captured | 288 ms |
| 3 | Picker-only diagnostic completed with normal exit0 | 319 ms |
| 4 | Picker-only diagnostic completed with normal exit0 | 260 ms |
| 5 | Picker-only diagnostic completed with normal exit0 | 284 ms |

`-Video02Workflow -PickerReadinessDiagnostic` runs the unchanged video, audio
and subtitle setup, verifies the original four-row document binding, and closes
normally before B1. Its report is explicitly `diagnostic_only`, not VIDEO-02
acceptance. The full B1–B7 assertions remain unchanged. VIDEO-02 picker calls
retain owned top-window visibility/enabled/owner samples throughout the original
five-second readiness wait; hidden dialogs are still ineligible. The separate
report validator checks the three real picker routes, completed media/document
binding and normal owned exit. Offline checks reject a full-acceptance claim,
nonzero exit and missing setup assertion; the existing run-12 full report still
passes its unchanged validator. Revalidating that report is not a new GUI run.

Source tracing establishes a synchronous file-dialog chain:
`FileDialogService::RequestOpenFile` → `SelectFiles` → main-thread `Invoke`
(or synchronous `MainInvoke` from another thread) → GacUI `ShowFileDialog` →
Win32 `GetOpenFileName`. Native selection returns before document loading and
editor binding complete. This does not establish a lost asynchronous callback.
The service was introduced by `b1777b5a3`, but that historical origin is not
evidence that the commit introduced the hidden-picker failure.

Run-09 was not reproduced in this allowance. Its root cause and introducing
commit remain unknown; no speculative product fix was made. The two new B2
failures remain failures and their dumps cannot explain the old picker stall.
Future investigation still requires a newly authorized failure-time capture of
that specific stall. wx-like behavior remains deferred.


### Current session disposition

The user accepted closing the retained run-09 investigation after three further
bounded setup-only repetitions did not reproduce it. This is administrative
acceptance, not a proven root-cause repair; historical failures remain retained.
See [native picker diagnostics](gacui-native-picker-diagnostics.md) for the
cross-thread native bridge, capture boundaries and final allowance results.
