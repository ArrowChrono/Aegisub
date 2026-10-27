# Waveform middle-seek semantics: read-only diagnosis

## Status and baseline

Reviewed at `06ad738eb` on `exp-probe-gac`. This is VIDEO-02 semantic diagnosis,
not runtime acceptance or a reproduced Gac defect. No product code, build,
GUI/native/CDB execution, or historical evidence was changed by this work.
The [playback contract](gacui-playback.md),
[migration ledger](gacui-migration-ledger.md) and
[automation boundaries](../.github/Memories/gacui-automation-boundaries.md)
remain the authoritative entries.

**Conclusion:** current Gac documents and uses restart-gated active seeks;
wx has a different click/drag interaction contract. The source comparison is
sufficient to retain **partial semantic parity**, not to mandate a repair.
There is no evidence here of a newly observed audible interruption, stale draw,
or A/V synchronization failure. Preserve the current product behavior in this
batch; a continuity change needs an explicitly selected contract and separately
authorized diagnostic run.

## Selected runtime follow-up

The later [causal observation and selected acceptance](gacui-middle-seek-observation.md)
records a completed Windows x64 RelWithDebInfo / 120 DPI B1–B7 real-entry sequence,
including current-frame pixels, actual audio acknowledgements, Escape and normal
save/close. It also retains every failed invocation and the unresolved hidden
subtitle-picker stall. Capture-loss, physical A/V continuity and other platforms
remain unverified. The read-only baseline analysis below is historical; its
original diagnostic budget is exhausted, not authority for another run.

The user selected **retain current Gac behavior**. wx-like click/drag behavior is
recorded for later evaluation and was not implemented. The follow-up does not
close GAC-VIDEO-001/002 or claim complete wx semantic parity.

## Current call chains and input phases

Line references below describe the reviewed baseline, not an assertion that
future edits preserve those line numbers.

| Boundary | Gac | wx reference |
|---|---|---|
| Press | `AudioWaveform::MouseDown` selects `Drag::Seek`, then immediately calls `Preview`; no playing-click defer policy (`src/ui/gacui/audio_waveform.cpp:359–385,428–438`). | `AudioDisplay::HandleMiddleSeekMotion` begins an interactive gesture, records playback intent, and defers preview while playing within roughly three display pixels; it can prefetch the pressed target (`src/audio_display.cpp:1426–1442`, `src/navigation_preview_policy.cpp:12–17,39–50`). |
| Held move | Every routed held move in `Drag::Seek` calls `Preview`, including a target within the same video frame. There is no seek-specific dead zone or preview pacer in this route (`audio_waveform.cpp:762–775`). | Motion beyond the threshold enters latest-only paused preview. Further output is paced by `NavigationPreviewPolicy`; same-frame preview does not supersede an in-flight frame (`src/video_controller.cpp:589–618`). |
| Release | A moved gesture calls the same `Preview` callback again; an unmoved middle click does not. Seek is explicitly excluded from timing commit (`audio_waveform.cpp:441–462`). | Always emits a distinct commit. A click still playing calls `JumpToFrame` once; releasing at the existing preview target reuses that request. Original range intent can survive natural completion, but not an explicit stop (`src/audio_display.cpp:1445–1456`, `src/video_controller.cpp:633–662,899–905`). |
| Cancel | `CancelInteraction` retires waveform interaction state; it has no transport-intent restore callback. Already-issued seeks are not undone (`audio_waveform.cpp:831–864`). | Cancel resumes only an actual preview with saved playback intent; cancelling a press that never previewed does not restart (`src/video_controller.cpp:665–678`). |

The Gac route is `AudioWaveform::Preview` → `AudioWindow`'s `on_video_seek` →
`WorkspaceWindow`'s seek callback → `PlaybackController::Seek`
(`audio_waveform.cpp:310–314`, `audio_window.cpp:199`,
`workspace_window.cpp:185–190`). Gac Legacy/Skia audio rendering uses this same
waveform input owner (`audio_window.cpp:219–228`); wx's Skia display has its own
adapter using the wx gesture policy (`src/skia/audio/skia_audio_display.cpp:1575–1586,1984–2000`).

Gac maps waveform milliseconds with **START**; wx middle-seek uses **EXACT**.
These can choose different frames between boundaries
(`workspace_window.cpp:189`, `src/audio_display.cpp:1384–1391`,
`libaegisub/common/vfr.cpp:240–265`). A frame mismatch must first be classified
against the chosen mapping, not reported as stale presentation or discontinuity.
Changing this mapping is a separate compatibility decision.

## Transport and identity boundaries

* Gac `Seek`, while active and below `end_frame`, calls `Begin(frame, range_end_ms)`.
  `Begin` calls `Stop`, cancels pending playback frames and coordinated audio,
  then enters `WaitingForVideo`. At or beyond the exclusive end, `Seek` stops and
  uses ordinary paused seek (`playback_controller.cpp:64–74,83–110,141–150`).
  `Active` includes waiting and finishing phases, not only `Playing` (lines 41–43).
  There is no press-time intent retained independently of transport completion.
* Gac checks both source generations, accepted frame and actual surface draw
  identity before starting a new audio command. `WaitingForAudio` accepts only
  the matching `playback_id` and an acknowledged current sample/time; it rejects
  starting/stopping/non-playing authority (`playback_controller.cpp:162–231`).
  Each draw/start/final-draw gate has its existing ten-second timeout. These are
  product gates, not a resettable scenario deadline or a perceptual guarantee.
* `VideoSession` validates provider/request/content before and after the upload
  consumer callback; only then advances `frame_revision`
  (`video_session.cpp:935–956`). `VideoRenderDeliveryVersion` contains
  `provider`, `content`, `request` (`src/video_render_packet.h:26–31`).
  The session's `source_generation` is a separate source identity.
* `VideoWindow::IsCurrentFrameDrawn` requires no pending frame, a visible surface,
  matching accepted/uploaded/drawn frame, and equal upload/draw revisions
  (`video_window.cpp:1723–1728`). This is a `DrawBitmap` submission, not parent
  Present, scan-out or sound-device output. Frame numbers alone are insufficient
  when a source or subtitle snapshot is replaced.
* Audio cancellation revokes the command ID; a new range gets a new ID. Worker
  publication checks source generation and revision
  (`audio_session.cpp:354–385,870–878,1073–1097`). Stop submission does not prove
  instantaneous physical silence.
* wx `JumpToFrame` calls `PreparePlayback(..., true)`: existing audio can remain
  running while the target frame arrives, then `ResolvePendingPlaybackStart`
  replaces its origin. Actual dragging can still stop audio for preview. The
  gate is wx frame delivery/presentation bookkeeping, not Gac's upload/draw plus
  asynchronous audio-ack protocol (`src/video_controller.cpp:532–555,703–739,774–806,1084–1098`).
  “Continuous middle click” therefore does not mean gapless audio during all
  drags, at device level, or under source replacement.

## History and evidence limits

Both `5d7e482e3` (`playback: keep audio continuous across middle-click seeks`) and
`6bda38bd4` (`playback: preserve middle-click intent across playback completion`)
are ancestors of the reviewed HEAD. Their commit messages describe the original
wx interruptions and completion/explicit-stop intent problems. They are historical
wx repair rationale, not new Gac runtime observations.

Blame attributes Gac's `Seek → Begin/Stop` contract to `455ee64a7`
(`gacui: Coordinate audio and video playback`) and its waveform callback/START
adapter to `dd245b37a` (`gacui: Complete live dialogue timing and audio controls`).
The difference is independently implemented Gac behavior, not evidence that the
wx fixes were missing from the merge. These are provenance commits, not identified
introducing commits for a proven Gac bug.

The [playback increment record](gacui-probe-progress.md#av-playback-coordination-increment)
reports seven passing focused checks with controlled providers, a silent fake
player, injected timers and retained GL pixels. The current internal seek-burst
test (`tests/smoke/gacui_playback_smoke.cpp:1110–1138`) explicitly expects the
restart draw gate, but drives the seek control directly, not waveform middle
input. Navigation policy tests (`tests/tests/navigation_preview_policy.cpp:5–94`)
cover wx click/defer semantics, not Gac integration. Neither proves audible
continuity. The playback record's original `build-dir/artifacts/gacui-playback`
directory is absent from this checkout; its raw results were not revalidated.
The separate [complex-media gate](gacui-media-seek.md) is not middle-gesture or
physical A/V acceptance. The original GAC-VIDEO-001/002 reports retain their
separate scope; this diagnosis closes neither.

## Original diagnostic proposal (historical scope)

If visible/transport behavior must be measured before selecting parity, propose
one separately authorized private-desktop AutomationService/HTTP entry, Windows
x64 RelWithDebInfo, frozen source/binary/profile and one existing owned barcode
video/audio fixture. Use the existing runner and strict IO/Controls helpers;
do not reuse the wx global-input scenario as a Gac driver.

* Freeze a **180-second monotonic total deadline** before process startup, with
  **15 seconds separate cleanup**, and at most **two entry invocations** for this
  future diagnostic. Run the declared sequence once per invocation, never loop
  for a green result. First failure stops and preserves all artifacts. The second
  is permitted only after evidence-based fixture/diagnostic correction and review;
  it is not a free repeat or part of the present A/B/C GUI allowance.
* One sequence: paused seek; active line-range press/hold/release at an interior
  target; same-frame held movement and a larger reverse drag; hold across natural
  completion then release inside the original range; explicit Stop while held;
  seek at/beyond the original end. Establish audio readiness and current drawn
  identity before each stage; preserve the same document with pending text/timing
  drafts and verify their actual transaction invariants, not blanket equality of
  transport state. Do not silently substitute a direct controller call for input.
* Record input sequence, actual window identity/fresh bounds, gesture phase and
  target milliseconds/frame; playback phase/range and stop reason; video source
  generation and delivery `provider/content/request`; requested/accepted frame,
  `frame_revision`, pending flags; upload/drawn revisions/frame; audio source,
  command ID, start/stop/completed flags, range, sample and sampling time. Join
  events with monotonic timestamps and a fixture-owned gesture sequence. Fields
  absent from existing public snapshots need a narrowly scoped diagnostic
  observation seam, not guessed identity or behavior changes. Capture matching
  frame-distinct pixels at checkpoints and raw IO/results under the build artifacts.
* Evaluate current Gac and proposed wx-like expectations separately. Do not label
  expected restart transitions as defects or infer physical silence, latency or
  synchronization from command counts/timing. Device-level/perceptual acceptance
  requires its own explicitly scoped audio/video observation and is not supplied
  by this diagnostic.

If wx-like parity is selected later, the smallest owners are the shared Gac
waveform gesture adapter (press/preview/commit/cancel) and `PlaybackController`
(saved intent, explicit stop versus completion, range and source invalidation).
Retain `VideoSession` freshness and surface draw gates, plus `AudioSession`
command ownership; do not paste wx synchronous playback behavior into those
workers or globally change ordinary `Seek`. Specify release-only click behavior,
drag pause/resume, cancellation and same-target behavior before implementation.
Preserving old audio until a new draw deliberately permits old audio against a
pending seek picture; its compatibility and physical quality need acceptance,
not an assumption that deleting `Stop()` is a complete fix.
