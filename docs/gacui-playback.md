# GacUI A/V Playback

## Scope and ownership

The combined `WorkspaceWindow` connects its existing `VideoSession` and
`AudioSession` through a UI-thread `PlaybackController`. The video panel exposes
**Play**, **Play applied line**, and **Stop**. The separate audio panel retains
its audio-only applied-line audition and now offers waveform selection audition
of an unapplied timing draft. A video open does not implicitly open an
audio source: use the audio panel to choose audio, including a supported video
container's audio track.

Provider selection, asynchronous opening and cancellation remain session
responsibilities. Playback adds neither another decoder nor a second graphics
presentation path. `video_playback_policy` shares the CFR/VFR end-frame and clock
mapping used by the wx controller; host timers, drawing and session lifetime stay
outside that neutral policy.

## Start and draw ordering

The controller requests the starting frame, then waits for the current accepted
upload to be drawn before asking audio to start. A 15 ms UI timer observes the
gate; it does not call audio, pump messages or render synchronously from GacUI's
`Rendering` callback.

The two identities have different meanings:

- `VideoSession::frame_revision` advances when a current packet has passed the
  consumer and the post-callback provider/request/content checks. This is accepted
  delivery/upload, not drawing.
- The surface's `upload_revision` changes on uploads and draw invalidation.
  `drawn_revision` and `drawn_frame_number` are recorded after `DrawBitmap` submits
  that content to the parent target. Upload failure, Clear and target changes must
  not leave an old acknowledgement valid for a newer frame.

The start gate requires no pending session frame, the expected accepted frame,
a visible surface, and matching uploaded/drawn frame and revision. **It proves a
DrawBitmap submission, not a successful parent swap-chain Present or physical
scan-out.** The controller observes it outside the drawing transaction. There is
no independent video `SwapBuffers` and no synchronous audio-start call inside
the parent's draw.

Initial video draw, asynchronous audio start and final video draw each have a
10-second gate deadline. An expired gate stops playback with an explicit error;
it does not start audio against an unacknowledged frame or silently continue on
a different clock.

## Clock and range contract

With no loaded audio source, the accepted initial draw starts a monotonic
`steady_clock` timeline. This is the only automatic silent-video mode. A loaded
but uncached, failed or unavailable audio output is not equivalent to no audio.

With audio loaded, the controller starts a range after the initial draw and
waits for the worker's start acknowledgement. Every play command has a distinct
`playback_id`, including repeated identical ranges. Source generation and command
identity must match; `starting`, `stopping`, or a non-playing snapshot cannot
authorize the audio clock. Stop and replacement invalidate the command identity
before a delayed old worker notification can be used.

An authorized position contains the sampled audio position and its
`steady_clock` sampling time. The controller extrapolates from that sample time,
not from when the UI happens to receive the notification, and clips to the audio
range end. Extrapolation alone cannot declare audio complete: the last valid
frame is held until the player reports completion. This does not promise a
hardware sample clock: the current XAudio2
position implementation itself uses a steady-clock origin. Player failure is
reported through the session's strict error boundary rather than treated as
natural completion or replaced with silent wall-clock playback.

Applied-line playback reads the document's committed timing, not text/timing
drafts. The starting millisecond maps to a video frame using the shared START
rule, and playback begins at that frame's timestamp. The exclusive end-frame
uses `FrameAtTime(end_ms, END) + 1`, clipped to the source. Audio keeps the existing
separately rounded sample-start/sample-duration contract described in
[GacUI Audio Session](gacui-audio-session.md).

Natural completion enters a finishing phase: stop audio, request the final valid
frame, wait for its draw acknowledgement, and retain that image while stopped.
An audio source shorter than the selected video range ends playback at its own
boundary instead of jumping to the distant video/line end.

## Slow decoding and invalidation

Paused seeks keep their strict latest-only behavior. Playback instead allows one
frame request in flight. Clock updates only replace `desired_playback_frame`
while it is outstanding; after accepting that frame, the session requests the
latest desired target and skips intermediate clock targets. Repeated clock ticks
therefore cannot indefinitely invalidate every result of a slower decoder.

This does not weaken provider, request or subtitle-content freshness checks.
Content replacement, source replacement and Close still invalidate obsolete
packets. A decode error releases the pending playback slot and reports an error,
not an unbounded retry. Error deliveries carry the failed work's delivery version
through the UI queue and revalidate it before cancelling anything; an old queued
error must not stop a newer seek. Legacy wx error callbacks remain available.
After playback cancellation, the provider's current-frame context follows the
retained displayed frame so a later subtitle clear can refresh it rather than
leave a rejected pending frame. A terminal surface failure also stops transport
on the next controller tick; ordinary hidden/minimized state is not a failure.
Low-level session Open retains its previous source until
successful replacement; the workspace stops its transport before user source
changes, including ones that later fail or are cancelled.

Workspace command boundaries are explicit:

- Stop cancels pending playback work and audio startup/output, retaining the
  accepted image. An asynchronous stop request is not proof of immediate physical
  silence.
- Seeking during active playback restarts the draw/audio-start gates at the new
  target while preserving the current range end; seeking at or beyond that end
  stops playback and becomes an ordinary paused seek.
- Selecting a new video/audio path, closing media, or applying a subtitle-content
  snapshot stops the transport before the operation. Cancelling a file picker
  without selecting a path does not issue a source-change command.
- Active-line changes stop playback before seeking the newly active line. Content
  Apply/Undo/Redo stops playback before publishing its new subtitle snapshot.
- User audio-only Play applied line, Play selection and Stop first stop A/V coordination.
  Coordinator-owned audio play/stop methods bypass that user-command hook, so
  starting audio cannot recursively stop its own transport.
- Waveform pan/zoom, visual drag preview and timing-draft staging do not change
  the current playback command or applied-line range. Play selection explicitly
  auditions the staged range; Apply still commits through shared history and
  follows the existing content-change stop boundary. Background waveform work
  shares the existing provider locks, so this is not an audio-latency guarantee.
- Destruction disconnects workspace callbacks and stops the controller before
  retiring either media window. Owned provider/player workers retain their
  existing shutdown boundaries; uninterruptible native calls can delay joins.

## Compatibility and remaining acceptance

The renderer remains the existing composited GL/D3D adapter. See
[GacUI Composited Video](gacui-composited-video.md) for its ownership invariant,
actual capability probes, and the unimplemented compatibility roadmap.
`WGL_NV_DX_interop2` is an extension name, not a GPU-vendor support guarantee.
This playback integration does not implement new AMD/Intel, integrated-GPU,
RDP/VM, software-rendering or device-loss fallbacks.

Validation must distinguish deterministic session/clock/control checks from
native input, final presented pixels and audible-device behavior. The playback
increment's seven smoke checks and full C++ regression results are recorded in
[the progress tracker](gacui-probe-progress.md).
Regression runs retain finite process deadlines and avoid global mouse/keyboard
input or focus changes. Pixel checks inspect retained GL output after an actual
D2D draw callback, not physical scan-out or audible media content.

GAC-VIDEO001 (slider-click seek) and GAC-VIDEO002 (repeated Next changes the frame
number without visibly updating the picture) remain **OPEN** until their specific
native-input and pixel acceptance evidence exists. Playback scheduling and draw
metadata do not close those reports. The subsequent
[waveform/timing-draft increment](gacui-waveform.md) adds a narrow mono editing
surface with seven passing waveform checks and 16/16 selected GacUI/core CTests;
its actual-main lifecycle evidence is recorded separately. Spectrum/multichannel
parity, perceptual A/V quality, full project persistence, compatibility backends
and device/session recovery remain open.

Implementation: `src/ui/gacui/playback_controller.*`, `workspace_window.*`,
`video_session.*`, `audio_session.*`, and `composited_video_surface.*`.
