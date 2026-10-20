# GacUI Real-Media Workflow Acceptance

## Scope

This increment checks the combined workspace over an actual compressed A/V
container. It complements, rather than replaces, the synthetic session/clock,
native shortcut/menu, rendering/cache and document-history tests.
The acceptance target is `gacui-media-workflow-smoke`; its registered CTest is
`gacui_media_workflow_smoke`. This increment changes tests, fixture staging and
documentation, not production media behavior.

The same Matroska file is opened through the video and audio panels. These remain
two explicit source choices: opening a video does not implicitly replace audio.
The workspace uses the existing provider factories, asynchronous sessions,
playback coordinator, subtitle document/history and configured Skia audio view.
There is no new decoder, audio clock, FFT, cache or media presentation backend.

The only output-device substitute is a silent player. It reads actual PCM from
the accepted production audio provider and records exact ranges and sample
blocks, but never opens an audio device. Its controlled position and the
existing controller tick seam make frame/clock assertions deterministic; this
is not a physical synchronization or audible-quality measurement.

## Reproducible inputs and independent output checks

The two small [owned synthetic fixtures](../tests/fixtures/media-workflow/README.md)
each contain lossless FFV1 RGB video and FLAC signed-16 mono audio. Both have the
same dimensions, frame count and duration, but distinct per-frame colors and
opposite PCM signatures. A stale source cannot pass merely because its metadata
still matches. FFmpeg/Python are optional regeneration tools, not test runtime
dependencies.

The generator validates every decoded pixel, frame timestamp and PCM sample
against the documented formulas. The host smoke independently checks actual
selected-provider reports, asynchronous accepted/drawn frame identity,
composited video pixels, decoded PCM blocks and session-bound Skia content.
Provider preferences permit fallback in the existing factory contract, so an
open result alone is insufficient evidence for FFmpegSource or LsmasNative.
The normal RAM audio-cache configuration remains enabled. Audition waits for
the required decoded frontier rather than disabling the cache or accepting
uncached silence; Skia's analysis/presentation caches remain unchanged too.

Subtitle overlays use ASS vector rectangles in a separate source-image region.
This distinguishes subtitle edits from frame identity without relying on a
particular font or a tiny glyph's raster pixel count. Apply/Undo/Redo assertions
also retain exact document identity, timing, selection and history checks.

Framebuffer diagnostics and frame export have different alpha contracts. The
native workflow keeps the actual configured subtitle provider, checks completed
viewport RGB against the independent fixture and vector-rectangle colors, and
also checks natural-size composed RGBA with strictly opaque alpha. Capture must
not change the source, accepted/drawn frame or subtitle revision. Requested and
actual subtitle providers and aggregated raw-alpha values are retained in each
run; a requested name or provider fallback is not an activation result. See the
[opaque capture boundary](gacui-composited-video.md#opaque-frame-capture-boundary).

The UI-1 resize oracle distinguishes actual content overflow from an all-fit
grid using measured row bounds and the current viewport. Overflow requires an
enabled scrollbar with a current page size; all-fit requires disabled scrolling,
zero position and every document row realized and contained. The compiled GacUI
scroll owner deliberately retains historical PageSize/TotalSize when disabled.
The unconditional page-size equality introduced by `070e221ca` was therefore a
test-contract error, not evidence of a product layout failure. The corrected
check keeps exact visible-row coverage, continuous indexes, history and pixels;
it adds no delay, tolerance or retry. The retained failing run and the complete
12-case corrected workflow are recorded in `gac-reconciled-ctest.xml` and
`workflow-final-ctest.xml` under
`build-gacui/artifacts/exp-merge-roadmap-20261020/`.

## Combined workflow boundaries

- Native subtitle selection must itself reach the asynchronous seek path; a
  follow-up direct seek must not be used to make selection appear successful.
- Unapplied text/timing changes remain drafts. Waveform preview and release do
  not create document history; audition uses the editable range, while applied
  line playback still reads committed timing.
- Coordinated playback must pass its real first-draw gate and audio start
  acknowledgement before using the current audio command's position.
- Selecting a replacement path stops transport before opening. Cancelling the
  picker without selecting a path is not a source-change command.
- Successful replacement must produce new source identities and the replacement
  file's pixels/PCM. Failed or cancelled opening must retain the accepted source
  and unsaved edits, without restarting an old playback command.
- Teardown must join workers and reject queued publications before runtime
  shutdown, without touching destroyed workspace callbacks.

The cancellation scenario delegates to a real provider factory, then holds its
result at a finite, controlled pre-publication boundary through the existing
test seam. It proves host cancellation/retention ordering, not that a native
codec call can be interrupted immediately. Failure uses an actual invalid
container rather than an artificial exception from a fake decoder.

## Isolation and evidence limits

The smoke reuses GacUI's native IO and the existing private-desktop supervisor.
The chooser service supplies the owned test paths; affirmative interactions with
the operating system's file picker are not covered. No global input, desktop
switch, interactive clipboard or audio hardware is used.

CTest supplies a repository-relative fixture directory. Only the two named
files are copied into a unique run artifact directory, inside the supervised
worker's deadline. Decoders may create their indexes and caches there or in the
redirected test profile; committed fixtures are not opened in place. The worker
has a 120-second total bound and CTest has 135 seconds. The target is registered
only with the GacUI host, Skia audio and both required decoder capabilities;
unavailable configurations do not silently pass reduced scenarios.

Exact case names, final execution results and retained failures belong in the
[progress tracker](gacui-probe-progress.md). Lossless intra-frame fixtures do not
establish long-GOP, VFR, lossy-audio delay/preroll, all-container or physical
presentation parity. Native clipboard/IME, the previously reported real-video
seek defects, GPU/RDP/VM compatibility and device recovery remain separate gates.
Confirmed shared-media bugs must be reproduced and fixed on `exp`, then merged
into this integration branch; a new host test is not permission to redesign
shared behavior here.
