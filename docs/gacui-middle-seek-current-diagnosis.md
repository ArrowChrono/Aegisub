# VIDEO-02 current-source diagnosis and contract choices

## Product decision: defer wx-like behavior

On 2026-10-26 the user explicitly chose **not to implement wx-like middle-seek
behavior in the current session**. Retain the current Gac gesture and playback
semantics while investigating the remaining defects. The wx comparison and
Option B below are an evaluation record, not an implementation instruction.
A later decision must select press/preview/commit/cancel, natural-completion
versus explicit-Stop intent, same-target handling and START/EXACT mapping as a
coherent contract. It must preserve source ownership, freshness, actual draw
and matching audio acknowledgements; it must not claim gapless physical audio
from command counts or callback completion.

## Scope and result

Source baseline: `9c211b2acf69a0421294f21e4ec2bad420debd02`, inspected on
2026-10-26. This follow-up re-reads the current owners rather than treating the
line numbers in the [earlier diagnosis](gacui-middle-seek-semantics.md) as current.
It changes no product code, SDK, playback policy, test driver or public ledger.

**Result: static diagnosis completed; real-input diagnosis blocked by missing
causal observations, not by a reproduced playback failure.** No build, C++ test,
GUI, native-input, CDB or physical-audio run was performed for this workline.
The new B budget remains **0 of 2** diagnostic invocations; the per-invocation
180-second deadline and separate 15-second cleanup allowance were not consumed.
No binary or DPI acceptance is claimed. Historical Windows x64 RelWithDebInfo /
120-DPI results do not validate this unexecuted diagnostic.

The product still implements restart-gated active seek. That is a deliberate
implementation difference from wx, not evidence of a missing cherry-pick.
Deleting `Stop()`, weakening freshness/draw/audio acknowledgement, or relabelling
a START/EXACT mapping difference as stale video would not be justified.

## Current state table

All entries below are **source-derived**, not observed runtime transitions.
The actual input route is `AudioWaveform` -> `AudioWindow::SetSeekCallback` ->
the `WorkspaceWindow` adapter -> `PlaybackController::Seek`.
Seek rows assume loaded, non-opening media, an enabled positive-duration
waveform and no pending scene-change scan. `VideoWindow::SeekForPlayback` and
`RequestPlaybackFrame` retain their scene-change guard (1147-1158).

| Input / boundary | Current Gac behavior | Distinction from wx / diagnostic oracle |
| --- | --- | --- |
| Paused middle press | Establishes `Drag::Seek`, focuses the waveform and immediately calls `Preview(TimeAt(x))`. The adapter selects START and ordinary paused seek runs. | No playing-click defer policy. Paused seek must eventually join the mapped frame to its current source and drawn pixels, without a timing commit. |
| Active middle press, target below the exclusive end | Immediately calls `Seek`; `Begin(frame, range_end_ms)` calls `Stop`, cancels playback requests/audio authority, then enters `WaitingForVideo`. | wx records press-time intent and defers the initial playing preview inside its three-pixel-equivalent threshold. |
| Held move, including same pixel or same frame | Any routed held move in `Drag::Seek` sets `pointer_moved` and calls `Preview`; the timing-marker dead zone does not apply. An active seek re-enters `Begin`, even at the same mapped frame. | This predicts a repeated transport gate, not necessarily a fresh decoder result: the session may reuse a current accepted frame. wx same-frame preview avoids superseding its in-flight request. |
| Reverse held move | Uses the new clamped waveform time and the same `Seek` route; there is no separate preview-intent owner or seek-specific pacer. | A reverse move is not a special commit. Inspect request/content identity, not merely the direction of frame numbers. |
| Unmoved middle release | Retires the gesture without another `Preview`; seek already occurred on press. | wx emits a distinct release commit. |
| Moved middle release | Calls `Preview` once more before retiring the gesture. Seek is excluded from timing commit. | At an active same-frame target, this still re-enters the transport gate. wx reuses the preview target request at commit. |
| Held gesture reaches natural completion | `Finish` stops coordinated audio, requests the final frame and enters `Finishing`. `Finishing` is still Active: an interior move or moved release during that draw gate can call `Begin`. After final draw calls `Stop`, later move/moved release is only paused seek; unmoved release emits no seek. | Gac has no independent press-time playback intent. wx preserves intent across natural completion; the timing of Gac's final draw therefore matters to this comparison. |
| Explicit Stop while held | `Stop` retires transport authority immediately. If waveform interaction remains alive, later seek is paused; Stop does not itself encode a gesture stop reason. | Real Stop input may also move focus and cancel the waveform gesture. Observing which happened first is required; a direct controller call is not equivalent input evidence. wx explicit Stop clears resume intent. |
| Target at/beyond the active exclusive end | Active seek calls `Stop`, then ordinary paused `SeekForPlayback`; that route clamps to the video source. A subsequent move back into range remains paused. | Do not treat a target outside the retained range as a playback-start success. The end is exclusive and separate from the source's final valid frame. |
| Escape, lost button, focus/capture loss or cancellation | `CancelInteraction` retires waveform state and restores its original local range. It does not undo already issued seeks or resume transport. Late release is ignored once dragging is false. | wx resumes only an actual preview with saved intent, not a press that never previewed. The waveform's optional range-cancel callback is not installed by the current AudioWindow adapter. |
| Media source replacement / terminal failure | Generation mismatch, source opening, mismatched audio ownership or terminal draw error stops/fails transport. | Preserve these gates under either product option. An old gesture must never authorize the replacement source. |

Current source anchors:

- [`audio_waveform.cpp`](../src/ui/gacui/audio_waveform.cpp): `Preview` 310-315,
  `MouseDown` 359-438, `MouseUp` 441-462, held moves 762-778, Escape/focus
  cancellation 790-797, native capture handling 130-166, `CancelInteraction`
  831-864. `SetCursor` 971-979 ignores playback cursor updates while seeking;
  cursor appearance is not a transport-acknowledgement oracle.
- [`audio_window.cpp`](../src/ui/gacui/audio_window.cpp): callback wiring
  188-220; `PlayRangeForVideo` / `StopForVideo` 714-718 call the session without
  recursively invoking the ordinary-audio `before_command` callback.
- [`workspace_window.cpp`](../src/ui/gacui/workspace_window.cpp): source/command
  ownership and START adapter 175-191.
- [`playback_controller.cpp`](../src/ui/gacui/playback_controller.cpp): `Active`
  41-43, `Stop` 64-74, `Begin` 83-110, `Seek` 141-150, `Finish` 152-160,
  source/draw/audio gates 162-231. `Active` includes both waiting phases and
  `Finishing`; it does not mean only `Playing`.
- wx reference: [`audio_display.cpp`](../src/audio_display.cpp) 1384-1391 and
  1426-1473, [`navigation_preview_policy.cpp`](../src/navigation_preview_policy.cpp)
  12-17 and 39-94, [`video_controller.cpp`](../src/video_controller.cpp)
  589-678 and 895-905. Gac START versus wx EXACT follows
  [`vfr.cpp`](../libaegisub/common/vfr.cpp) 240-265; test both mappings at a
  frame boundary and an interior millisecond before judging a mismatch.

## Identity chain and the actual observation gap

The existing product protections are present. `VideoSession::Impl::EventSink`
checks generation and `provider->IsCurrent(packet, requested_frame)` before
calling the upload consumer, then checks generation/request/current version
again before publishing `displayed_frame`, `accepted_frame_version` and
`frame_revision` (video_session.cpp 934-955). `QueuePlaybackFrame` reuses only
a current accepted version (1244-1257). `CancelPlaybackFrames` restores accepted
frame context and retires queued playback (1269-1283).

`VideoWindow::IsCurrentFrameDrawn` checks no pending frame, visibility,
accepted/uploaded/drawn frame equality and upload/draw revision equality
(video_window.cpp 1727-1733). This is a GacUI DrawBitmap acknowledgement, not
physical screen scan-out or parent Present completion.

`AudioSession::Impl::CancelPlayback` revokes the ID and sampled-time authority
(audio_session.cpp 870-878). A new play range issues a new owned ID (1073-1097).
Worker publication checks source generation and command revision before applying
transport fields (354-385). `PlaybackController::Update` requires the matching
ID, acknowledged current sample time and playing/not-starting/not-stopping flags.
Submitting a stop is not proof of instantaneous hardware silence.

The real-entry observation is conditional on `AEGISUB_GACUI_AUTOMATION_TRIAL`
(src/ui/gacui/CMakeLists.txt 260-268). Its
[`ProcessWorkflowRequest`](../tests/smoke/gacui_entry_workflow_observation.h)
already records document/history/selection, native host/clip, audio ID/flags/range,
video generations/frame revisions and uploaded/drawn revisions, and exports RGBA
only after a matching identity check (304-367, 395-406, 450-466). This is useful
checkpoint evidence, but **not a complete trace of the required gesture**:

| Required observation | Existing truth / smallest seam | Classification |
| --- | --- | --- |
| Playback phase, target, audio-clock choice | Read `workspace.Playback().Snapshot()` in the entry observation. It is currently not serialized there. | Test-only serialization of an existing getter; no behavior change. |
| Audio acknowledgement sampling time | Serialize `AudioSessionSnapshot::position_sampled_at` in the same steady-clock domain, along with observation time. | Test-only serialization; missing is not zero. |
| Waveform allocation, viewport and dragging | Read `workspace.Audio().Waveform().Snapshot()` and real control bounds. | Test-only serialization of existing state; dragging alone cannot identify seek or press/move/release. |
| Exact gesture phase/target/cancel reason and delivered input order | A bounded opt-in observer at `AudioWaveform::Impl::MouseDown`, held-move dispatch, `MouseUp`, `CancelInteraction`, and the WorkspaceWindow time-to-frame adapter. Record after real dispatch, not when HTTP returns Queued. | Small product instrumentation seam; requires review/build. No new gesture controller, policy or vendor hook. |
| Accepted provider/content/request tuple | Expose the existing private `VideoSession::Impl::accepted_frame_version` read-only, paired with `source_generation` and `frame_revision`. For requested/submitted identity, `AsyncVideoProvider::RequestFrame` owns request-version changes (async_video_provider.cpp 1107-1120); render work captures its full tuple at 1399-1401. | Product observation API, including the shared provider boundary for submitted tuples; cannot be reconstructed from frame number, selected-provider name or unrelated atomic reads. |
| Uploaded/drawn tuple | Associate each accepted `VideoRenderPacket::delivery_version` with the compositor content revision on every `Present`, and report that association only for the matching draw revision. | Product diagnostic bookkeeping, not just a getter. `uploaded_source` is a source-upload reuse cache; it is replaced only when `!reuse_source` (composited_video_surface.cpp 311-320), so exposing its tuple alone can report an older content/request. No SDK change is required by this proposal. |
| Natural completion vs explicit stop | Record call-site cause and transition before `Stop` resets its snapshot; include `Finish`, explicit commands, replacement, failure and audio-ownership loss. | Product observation seam; a newly invented stop-reason field must not be presented as existing data. |
| Frame-distinct pixels | Existing guarded RGBA export plus the repository-owned barcode fixture and fresh native-window capture. | Existing checkpoint capability; decode/readback does not prove physical display or sound. |

A polling-only script can miss an entire WaitingForVideo -> WaitingForAudio
transition and cannot recover its cause afterwards. Therefore no reduced script
was run and called full VIDEO-02 diagnosis. The proposed observer must only copy
bounded data to a run-owned sink, never change scheduling or hold provider/UI
locks while doing file I/O. Overflow, missing events and stale identities are
failures, not silently omitted records. Retire the observer before its owners.
If these additions require vendor/SDK changes or evolve into a player refactor,
stop and obtain a new scope decision.

## Contract choices requiring a product decision

### Option A — retain current restart-gated semantics

Keep the current table as the intended contract, including immediate press,
held-move/release re-entry, no press-time resume intent, START mapping and
cancel-not-rewind. No production implementation is needed. Add the minimum
observations above and run the diagnostic matrix below before making runtime
claims. Document the final-draw boundary explicitly rather than calling all
post-completion releases identical.

### Option B — adopt an explicitly selected wx-like gesture contract

This is a proposal, not a change made by this batch. The smallest behavioral
owners are `AudioWaveform`'s shared input adapter and `PlaybackController`'s
gesture intent; the WorkspaceWindow adapter owns mapping. Do not globally alter
ordinary `Seek`, VideoSession freshness, surface acknowledgement or AudioSession
command ownership.

1. **Press:** create one gesture ID with source generations, original range and
   press-time play intent. Paused press may preview immediately. Playing press
   defers seek while inside the defined pixel threshold; prefetch is optional
   and never accepted/drawn evidence. Keep source/target identity distinct.
2. **Preview:** crossing the threshold enters a latest-target paused preview.
   Reuse the existing preview policy where compatible; same mapped frame and
   still-current content must not supersede its in-flight request. A newer
   content/source version is not a same-target no-op. Reverse drag updates only
   the latest target under the same gesture.
3. **Commit:** emit exactly one release commit. A still-playing click requests
   one target and may retain old audio until the replacement draw is ready;
   explicitly acknowledge that this allows old audio while the target picture
   is pending. A preview commits the existing current request where possible,
   then resumes only after draw and matching new audio acknowledgement. It must
   not invent gapless audio or reuse a revoked ID.
4. **Cancel:** retire the gesture and pending preview policy. A mere deferred
   press neither seeks nor restarts. A real preview may resume from its current
   accepted preview target if original play intent remains valid; do not rewind
   the document or implicitly promise rewind to the press frame. Late release
   must have no effect. Preserve all subtitle transactions.
5. **Natural completion:** retain press-time intent through Finishing and final
   Stopped completion, allowing a later valid interior commit to resume the
   original range. Completion by the audio source uses the actual authoritative
   end, not an unbounded subtitle end.
6. **Explicit Stop / replacement / terminal failure:** invalidate resume intent
   immediately, even while held. Later release may commit a paused target but
   cannot restart. Focus/capture cancellation and explicit Stop need distinct
   event receipts even when one real input causes both.
7. **Range end / outside:** target at or beyond the exclusive range end stops
   coordinated playback and commits a clamped paused video target. Do not extend
   or restart the old range automatically. A subsequent new Play is separate.
8. **Mapping:** select EXACT for actual wx middle-gesture parity, or explicitly
   choose to retain START as a deliberate remaining difference. The choice is
   local to this adapter; frame boundary helpers and other seek consumers stay
   unchanged. Test interior milliseconds as well as boundaries.

Neither option is selected for the user here. If retaining old audio until draw
is unacceptable, choose Option A or an explicitly different audio transition;
removing `Stop()` is not an implementation of Option B.

## Executable acceptance specification for a future seam-enabled run

This is a concrete run specification, **not an installed command or an executed
scenario**. The current runner has no VIDEO-02 switch and no complete trace seam.
Use the existing private-desktop AutomationService/HTTP/native-window helpers;
extend a dedicated scenario rather than supplying an invented existing option.
Build the actual `AegisubGac` in its own RelWithDebInfo/x64 tree with Gac automation
enabled, freeze source/binary/profile, and register a scenario-specific
**180-second monotonic total deadline, 15-second cleanup**, not the runner's
generic 300/600-second defaults. At most two invocations; the second requires an
identified fixture/diagnostic correction. No automatic retries.

Use the owned CFR/AAC barcode media from `tests/fixtures/media-seek` with verified
current audio readiness. Stage caches/profile under the run directory. Preserve
one representative ASS document containing multiple rows, active/selected IDs,
unsaved body/history and an independent timing draft. Record the exact draft
commit caused by focusing the waveform, if any, separately from seek; establish
the post-focus baseline before testing transaction invariants.

Every row records real input/window/gesture IDs, monotonic event sequence,
mapped milliseconds/frame, generations and request/content/provider identities,
accepted/uploaded/drawn revisions, audio ID/ack/sample time and transport phase.
Fresh Controls/native-client containment precedes each input; HTTP Queued is not
completion. Compare checkpoint barcodes to the mapped frame, not to a prior image.

| Stage | Real input / precondition | Required oracle |
| --- | --- | --- |
| B1 paused | Middle press, stationary release, fresh draw checkpoint. | One immediate Gac seek; correct START target/pixels; no coordinated audio start or subtitle timing commit. |
| B2 active interior | Play an interior line range, await matching audio clock/draw; middle press, held same-frame move, reverse move, release. | Distinct gesture phases and current identities; current Gac re-enters gates on routed moves/release. Count only observed transitions; do not infer physical interruption. |
| B3 natural completion | Hold without new moves across audio completion and final drawn frame, then release inside original range. | Observe Finishing and completed Stop before release; current Gac has no resume. Separately record any move deliberately delivered during Finishing, rather than conflating it with completed Stop. |
| B4 explicit Stop | Hold and invoke the actual Stop command without substituting a direct method call. | Explicit command receipt, focus/capture order, revoked audio ownership and no post-Stop restart. If the real input cancels the gesture, report that path rather than pretending it remained held. |
| B5 endpoints | New bounded playback, seek at its exact exclusive end and outside it, then move back inside. | Paused clamped targets, no automatic range extension/resurrection, correct pixels and identities. |
| B6 cancel | While an actual held seek is live, cancel via Escape; separately exercise supported capture-loss route. | Gesture retired, late release inert; already-issued seek not rolled back. Preserve exact post-focus document/metadata/selection/history/draft baseline. If a supported capture-loss input is unavailable, report blocked, not passed. |
| B7 teardown | Normal close using the observed owned HWND, bounded exit. | Original process/owner identity, normal teardown and retained primary/cleanup result. |

An Option B implementation would substitute only its selected gesture/intent
expectations in this same matrix, adding a no-motion click held across completion
and same-target pending/current-content cases. Keep the current-contract oracle
alongside it so designed changes are not mistaken for regressions.

## Provenance, retained failures and remaining unknowns

Git ancestry and blame were checked at the stated baseline:

- `455ee64a7301159d1efea5b35dad25730acf9836` introduced Gac's coordinated
  `Seek -> Begin -> Stop` contract and draw/audio gates.
- `dd245b37ace921bda1bc99cd8afff41833966be3` introduced the waveform seek/START
  adapter. These are **behavior provenance**, not introducing commits for a newly
  established defect.
- Both wx fixes `5d7e482e3` and `6bda38bd4` are ancestors of this HEAD. Their
  click-continuity/completion rationale is not a demonstrated Gac regression.
- [Original reports](gacui-probe-progress.md#open-user-reported-defects-final-cleanup-queue)
  remain separate: GAC-VIDEO-001 reported track clicks not seeking;
  GAC-VIDEO-002 reported changed Next numbers with unchanged pictures.
  `a7c9722177b83e4404ace590fc8433e47a7d0ace` repaired the pinned tracker's missing
  blank-track routing, with documented native pixel regression evidence.
  Original-media GAC-VIDEO-001 acceptance remains bounded/open; GAC-VIDEO-002 is
  not closed by other Next-burst successes. This B work did not re-run either.
- `build-dir/artifacts/gacui-media-seek` and
  `build-dir/artifacts/gacui-playback` were absent both in this fresh diagnostic
  tree and the original workspace when checked. Their source documentation and
  commits are retained, but their raw historical runs were **not revalidated**.
  No evidence was removed, rewritten or replaced. The existing Opus and
  Save As/1175 histories are not new B failures and were not investigated here.

Current unknowns: delivered gesture/capture ordering, complete request-to-draw
event correlation, real Stop-while-held behavior, frame-distinct output for the
new sequence, audible interruption, physical latency and synchronization.
There is no new product failure or bug-introducing commit to report. The only
execution failures during this work were sandboxed Git metadata traversal;
the same dedicated-tree operations succeeded with the approved filesystem
permission and did not consume a GUI invocation.
