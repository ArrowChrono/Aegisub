# Video track / Next follow-up

## Historical media identity correction

The first repository record of GAC-VIDEO-001 and GAC-VIDEO-002 is
`dafd239660e56479ba5aeae09ef31e539e261caa`, in the original
`docs/gacui-probe-progress.md` lines 207-223. It records two symptoms:
clicking the seek slider does not seek; repeated Next updates the number but
leaves the picture unchanged. It records **no media filename, hash, provider,
attachment identity or reproducible media selection**.

`15dfca317` later added the words "original media" and a distinction between
the earlier report and the then-new owned long-GOP regression. It did not add
the missing media identity. The original workspace's local host-probe reference
also supplies no association between these report IDs and a video. Audio timing
fixtures present in the original Git tree are not linked to the reports and must
not be relabelled as their inputs.

Consequently, **the historical media identity was not recorded**. This is an
evidence limitation of the old record, not a request for the user to supply an
unspecified video they were never told to retain. The follow-up uses named,
repository-owned representative media and reports exactly that scope. It does
not claim to reconstruct an unidentified old environment.

The known GAC-VIDEO-001 blank-track adapter gap was present in the first
VideoWindow integration, `476a425ea4e1a9cbe2126788cd7dd8eefce4ce68`, which
connected HTracker PositionChanged but not blank-track clicks. The local repair
is `a7c9722177b83e4404ace590fc8433e47a7d0ace`. GAC-VIDEO-002 still has no
established defect root cause or introducing commit from the historical record.

## Current preparation and fixed scope

Preparation base: `222b7bf7ee0f555e1cf3588f846b1a3596064de4`.
This work does not implement wx-like middle-seek behavior. The
[separate contract discussion](gacui-middle-seek-current-diagnosis.md) remains
a product decision, not a prescribed fix for these two reports.

The new real-entry scenario is
`tests/smoke/gacui_entry_video_leftovers_http_scenario.ps1`, selected through
`run-gacui-entry-persistence-http-smoke.ps1 -VideoLeftoversWorkflow`.
It reuses the actual AegisubGac entry, isolated profile/private desktop,
AutomationService/HTTP input and owned native chooser handling. No controller
method is invoked in lieu of track or Next input. All decode, upload and
freshness gates remain unchanged; no vendor change or production diagnostic API
is introduced. The entry-only test header serializes existing seek/button
bounds, enabled state, extent, frame count, pending flag and error getters.

New authorization is separate from the previous VIDEO-02 budget: at most
**three diagnostic invocations and one post-fix acceptance invocation**. Each
has a fixed **600-second business deadline**, **60-second cleanup allowance**,
**665-second supervisor limit**, and **700-second outer guard**. Startup is
included; input and observation share the original deadline. HTTP request
timeout stays three seconds. There is no retry-until-green behavior.

### Independent fixture oracle

The existing fixtures under `tests/fixtures/media-seek` are used unchanged:

| Input | Video | Independent expected picture |
| --- | --- | --- |
| `cfr-aac.mp4` | 80 frames; 25 fps; H.264, 48-frame closed GOP and actual B frames | Eight frame-index bits at `(20 + 40*i, 60)`, dark 32 / light 224; source stripe `(160, 140)` is 96 |
| `vfr-opus.mkv` | 64 frames; repeating 20/60/40/80 ms intervals; same GOP structure | Same frame-index bits; source stripe is 160 |

Natural frames must be exactly 320 by 180 RGBA. Every sampled RGB channel must
match the fixture's pre-existing four-level maximum error; no new tolerance is
introduced. The committed fixture SHA-256 identities are checked before staging.
There is no audio playback in this workflow. The file's audio codec does not
make this an audio/Opus-preroll acceptance run.

### Required cases

Both sources run through the actual FFmpegSource provider in separate normal
process lifetimes using one profile, without reseeding between lifetimes.
Other providers and physical presentation/audio are not covered by this matrix.

The current XML workspace hides the old `videoNext` / `videoPrevious` probe
buttons. Its visible frame arrows are `videoFrameUp` / `videoFrameDown`, which
call `JumpToInputFrame`; they are not the same input consumer as the canonical
`video/frame/next` command. The scenario exercises both: real arrow clicks and
fixture-configured F9/F8 input to the canonical commands. This is configured
hotkey coverage, not a claim about default hotkey parity. F8's default assistant
preview bindings are in unrelated assistant contexts; neither assistant is open.
The slider Controls theme is `HTracker`, not a `Scroll` type-name guess.

| Case | Assertions |
| --- | --- |
| `EntryVideoTrackClickDrawsIndependentFrameBarcode` | Fresh observed slider allocation matches a unique Controls node and the same live native client; all known ancestor bounds contain it. The point is outside thumb/button bounds. Independently compute expected frame from the actual slider extent, issue a real click, then join requested/accepted/uploaded/drawn and barcode/source stripe. |
| `EntryVideoVisibleFrameSpinnerDrawsEverySequentialFrame` | Eight actual visible up-arrow clicks, each with a fresh owned target and exact requested-frame increment; each reaches its independently expected drawn barcode. |
| `EntryVideoConfiguredNextCommandBurstAndReverseRetainSource` | Twelve configured F9 Next inputs without intermediate Controls/workflow observations or draw waits, then exact final request/draw; four configured F8 Previous inputs with individual draws. |
| `EntryVideoVisibleFrameSpinnerBurstRetainsLatestIntent` | Twelve actual visible up-arrow clicks without intermediate observation/draw waits. Freeze bounds only after fresh owner/client/ancestor checks; verify the same window/allocation after the burst and demand its exact final request and pixels. Queued input receipts alone do not prove the clicks' effects. |
| `EntryVideoFrameInputDraftStepEnterAndBlurStayDistinct` | Focused typed frame 20 plus visible up goes to 21; typed 18 remains a draft until Enter; typed 26 is discarded on focus loss without a seek; the following canonical Next goes from 18 to 19. Preserve the independent subtitle timing draft/history throughout. |
| `EntryVideoBoundaryInputPreservesDirtyDocumentAndTimingDraft` | Actual seek focus, Home/End and disabled canonical Next; exact first/last frame and command enablement, late disabled command inert. Visible arrows remain enabled at the endpoints in current code and are not falsely required to be disabled. All operations preserve full subtitle data/metadata, active/selected rows, history and independent timing draft. |
| `EntryVideoSameProfileRestartPreservesSourceFilesAndClosesNormally` | Discard only the timing draft by row rebind, Undo the live body edit, verify complete original events and unchanged input bytes, close normally; repeat with the same persisted profile and second source, never reseed. |

The post-fix scenario's finite inventory is 21 drawn checkpoints and 11 request checkpoints
per source. Request checkpoints are not labelled drawn. A separate report reader
reopens every checkpoint and rechecks the actual RGBA against its independent
frame/source oracle. The document has several styled Unicode dialogue/comment
rows timed after the short video, preventing subtitle glyphs from obscuring the
fixed video probes while preserving real document/editor ownership.
Observation sequences remain monotonic across both process lifetimes; old
workflow results and frame artifacts are never deleted or overwritten to restart
the sequence. Independent style oracles come from the committed fixture header,
not the observed ASS. Input counts are not physical latency or audio evidence.

## Results

### B1: current visible frame-step failure reproduced

The first new diagnostic ran once against base `222b7bf7e` plus the read-only
observation header, Windows x64 RelWithDebInfo, no-wx, 120 DPI. The executable
SHA-256 is `55DB79A23A9DF97FC7902EE64321E20CB06CD7CF4010002372CCCE1601CCC6CB`.
It failed after 18.823 seconds of business work, with 143 ms cleanup and
21.142 seconds outer elapsed. There was no timeout or crash. This consumes
**1/3 new diagnostic slots**; no post-fix invocation has yet run.

Raw evidence is under
`build-dir/artifacts/video-leftovers-diagnostic-1/gacui-entry-persistence-631766435a1f4cc7aed33667b3453dee-profile Ω space`.
The exact baseline test sources are retained in the diagnostic root's
`baseline-source` directory, separately from subsequent test enhancements.

- Track input and eight individually drawn visible-arrow steps passed. The
  configured canonical Next burst advanced 43 to 55, with four reverse inputs
  reaching 51 and correct pixels.
- `grid-43-spinner-burst-geometry.json` records requested/displayed/input 51,
  accepted revision 17 and the current owned window. Twelve real clicks at the
  frozen visible arrow generated IO requests 157-168, all acknowledged Queued.
- Controls 169 completed before fresh workflow observation 44. The SDK enqueues
  actual IO listener delivery and Controls dumps on the same main-thread queue;
  Controls 169 is the post-input consumption barrier, not the Queued responses
  alone. Controls 170-171 are subsequent additional observations, not barriers
  preceding observation 44.
- `grid-44-spinner-burst-requested.json` records requested/displayed/uploaded/
  drawn/input **54**, not the expected **63**; frame pending is false, current
  draw is true, accepted revision is 20 and upload/draw revision is 28.
  `workflow-frame-44.rgba` independently contains barcode 54 and the CFR source
  stripe. The defect is lost frame-step intent, not a demonstrated delivery of
  a stale picture for a correctly requested frame 63.
- Source/path/provider, complete ASS and document/history/bookmark/selection
  stayed equal. The subtitle End draft remained `0:00:13.77`. Three cases passed
  before the failure; VFR, boundary, normal exits and later focus-contract
  enhancements were not run. `video-cfr-track.png` is the earlier native track
  checkpoint, not a screenshot of the final failed burst.

The current defect was introduced by `b33181baf`: `JumpToInputFrame` read the
frame text for every step, while synchronous `VideoSession::Seek` publication
called `RefreshTimeFields` before decode completion and restored that unfocused
text from the old displayed frame. Later clicks therefore reused an old base.
This October introduction **postdates the September GAC-VIDEO-002 report** and
must not be presented as its original root cause.

The implemented minimal repair uses the existing requested frame only for paused,
nonzero steps when the frame input is not actually focused. Focused drafts,
Enter parsing/fallback/clamping and the first step during active playback retain
their existing semantics; Stop/Seek and provider/presentation gates are unchanged.
The displayed-frame readout remains a displayed-frame readout. The focused input
E2E assertions were written and parsed before this production repair.

The repaired `AegisubGac` and `gacui-workspace-smoke` targets built successfully
in the same Windows x64 RelWithDebInfo no-wx configuration. The existing workspace
suite passed once with exactly 64 ordered PASS records and `STATUS passed`,
including its existing `VideoInputInteraction` path (which has no standalone PASS
label). Its artifacts are
`build-dir/artifacts/gacui-workspace-2ad47176c7b44b7989de4627d22dbebb`; the bounded
CTest receipt is under `build-dir/artifacts/video-leftovers-workspace-regression-1`.

Independent clang-tidy initially could not parse a missing generated
`libresrc/bitmap.h`. That failed invocation is retained. A separately authorized
context-corrected invocation, using only this worktree's generated include roots,
completed with exit zero and no compiler errors. It reported no modernize- or
performance- diagnostic on added lines; five readability diagnostics remain.
Source, compile database and cache were unchanged by analysis. Full diagnostics,
build receipts and the actual binary/source freeze are under
`build-dir/artifacts/video-leftovers-repair`. This is not yet full video acceptance.

## Second diagnostic: terminal shared cache-touch failure

The second directed invocation ran once on the frozen repaired executable
(`691BC3921C0B45F80A62E50867A1FB2791F9739C544F33542BC23488028B2471`).
It failed before reaching any spinner, track or focus-contract case. Business
elapsed was 25.583 seconds, cleanup 130 ms and outer elapsed 26.934 seconds; no
crash or outer timeout occurred. Directed usage at this point reached **2/3**, with the
post-fix integration allowance still unused. The first red baseline is preserved.

Raw evidence is under
`build-dir/artifacts/video-leftovers-diagnostic-2/gacui-entry-persistence-b3495323562a4ef6aa5882f144d8ac97-profile Ω space`.
The first post-picker observation (`grid-2-video-cfr-opened.json`) and final
`grid-110-video-cfr-opened.json` already report a terminal open failure. The wait
predicate is explicitly `loaded=false`, `!opening=true`, and exact path match
`false` (the accepted video path is empty). Generation is zero and requested,
displayed and drawn frame are all -1; frame pending is false. Thus the generic
20-second wait failure is a consequence, not evidence of slow decoding or stale
drawing.

The exact chosen CFR fixture's bytes match the repository fixture. The retained
provider error is `FFmpegSource: SetFileTime failed with error: 句柄无效。`.
`video_provider_ffmpegsource.cpp` calls `agi::fs::Touch(CacheName)` after indexing;
at that revision the Windows Touch implementation passed `file.c_str()` directly
to `CreateFile`
and did not check the returned handle before `SetFileTime`. Its ancestor
introduction is `1e0f08c0ed8e857e2d251cc93d80dbc77d9a4968`, which added the Windows
filesystem implementation in 2013. This is a shared filesystem boundary, not the
new Gac spinner layer.

Both retained FFMS index files exist and are 855 bytes. B1's basename is
`751449692_58467_1792994925.ffindex`, with a full native path length of 259 UTF-16
code units. B2's is `3851571103_58467_1792994925.ffindex`, length 260. The run-root
lengths are equal; the extra decimal hash digit changes the boundary. This
supports a specific long-path hypothesis, but the original `CreateFile` return
and error were not captured by B2. No root-cause claim for that native failure is
made from `SetFileTime` alone. The shared fix must be diagnosed and integrated
exp-first, without shortening fixture paths, changing hash names, adding another
provider or weakening the acceptance checks. No repaired-spinner success is
claimed from this invocation.

## Shared repair and third diagnostic

The shared filesystem repair was committed exp-first as
`40fa5786422b782c697da3e2f4d9509769ee2e38`, then cherry-picked into this diagnostic
branch as `de6b79426fbf8f84f808dbdc3366f87793c27c98`. It resolves Touch's file through
the existing Windows native-path adapter and preserves a failed `CreateFile`
error before constructing the handle owner. It does not change provider choice,
cache naming, timestamps, payload-preservation semantics or the video assertions.

The shared native API trace confirmed `CreateFile` failing with error 3, followed
by the old unchecked handle reaching `SetFileTime` and replacing it with error 6.
That trace is useful causal evidence, **not a passed bounded diagnostic**. Its
watchdog incorrectly compared an automatically parsed JSON DateTime with an ISO
string, reported changed process identity and exited. The native session lasted
456.118 seconds against a 300-second budget, an overrun of 156.118 seconds. The
owner subsequently verified process-handle creation ticks and image path and
terminated only its owned CDB process tree; cleanup verified zero residual owned
processes and `normal_exit=false`. There was no retry or dump. The failed watchdog
is not committed. Original records in the exp workspace are under
`build-dir/artifacts/touch-longpath/native/`: `server.log`, `closeout.json`,
`cleanup-verification.json` and `watchdog-result.json`. See the
[shared legacy-failure follow-up](gacui-legacy-failure-followup.md) for that distinct
validation boundary; the useful API trace must not conceal the supervision failure.

After the shared fix, the same video source/test freeze was rebuilt successfully
as `AegisubGac`. The actual executable SHA-256 is
`BF83DB8BB3D98E057E9FF7962A5A4F60382BCBF9E5C9974C9998759875B4497E`.
The source snapshots, before/after diffs, provider DLL identities and binary/PDB
freeze are retained under `build-dir/artifacts/video-leftovers-native-touch-build`.
The previously passing workspace suite was not silently rerun or counted again.

B3 used the fixed artifact-root suffix `-native-touch`, declared before launch.
It increases the run-root length by 13 UTF-16 code units. Both media source paths
remain 232 units, while each FFMS cache path must be 264-273 units for any 1-10
digit decimal CRC32. No hash was chosen and no profile was reseeded to seek a
favorable path. Actual CFR and VFR cache paths were respectively **273** and
**272** units; both real sources opened through FFmpegSource. Their index files
were 855 and 848 bytes. No fixture, input route, assertion or deadline changed.

The third directed invocation passed once: 41.735 seconds business, 2 ms cleanup,
43.358 seconds outer elapsed, exit zero without timeout. It completed **seven
unique case IDs, 13 passed case records and 64 checkpoints**: each source has 21
drawn checkpoints plus 11 request checkpoints. Two distinct normal process
lifetimes used one profile at 120 DPI; both exited zero, and subtitle/media source
bytes remained unchanged. New directed usage is **3/3**. The separate final
integration post-fix allowance remains unused; this branch result does not replace
acceptance of the eventual integrated binary.

Raw evidence is under
`build-dir/artifacts/video-leftovers-diagnostic-3-native-touch/gacui-entry-persistence-bd310e7e962e4c2cafbd4a553b7ad8b2-profile Ω space`.
The diagnostic root also contains `independent-rgba-summary.json`, which reads all
42 drawn RGBA files directly rather than inferring correctness from screenshot
counts or displayed numbers. Each 320 by 180 RGBA artifact is 230400 bytes. All
frame-index bits and source stripes match the unchanged fixture oracle, with an
observed maximum channel error of one versus the pre-existing limit of four.
All 64 snapshots retain their source/provider/generation/owner and requested-frame
identity; drawn snapshots additionally join accepted, displayed and drawn frames.
The complete document and ASS stay equal within each source's checkpoint series.

| Source | Track | Canonical Next burst | Visible-arrow burst | Focused input and boundary results |
| --- | --- | --- | --- | --- |
| CFR | drawn barcode 35 | 43 to 55 | 51 to **63**, including independently decoded observation 46 | draft step 20 to 21; Enter 18; blur then canonical Next 19; endpoints 0 and 79 |
| VFR | drawn barcode 28 | 36 to 48 | 44 to **56**, including independently decoded observation 106 | same draft/Enter/blur sequence; endpoints 0 and 63 |

Primary review also decoded the two burst RGBA files independently and inspected
the two end-of-source native images, including the separate subtitle End draft
`0:00:13.77`. B1's lost-intent red, B2's shared open failure and the native
supervision failure remain retained evidence. This validates the current Gac
spinner repair and representative track/Next workflow, not the unidentified
historical September media, physical audio output, other providers or wx-like
middle-seek semantics.

Historical raw `build-dir/artifacts/gacui-media-seek` and `gacui-playback` directories
were absent in the original workspace and the integration tree when inspected.
The historical commits and documentation remain evidence of their recorded
results, but this follow-up does not claim those raw artifacts were revalidated.
