# AudioSession ContentWorker Integration

## Scope

`AudioSession` now accepts waveform and spectrum content requests using the
existing CPU `ContentWorker`. This follows the separate
[composited Skia surface experiment](gacui-skia-audio.md). This increment itself
did not switch the main renderer, add another FFT implementation or change shared
playback behavior. The later [main-panel increment](gacui-audio-panel.md) consumes
these payloads for the configured AudioWindow in ON builds.

The reused content, analysis, worker, tile diagnostics, frame model, upload
payload and display-contract sources form `aegisub_audio_content`. Their source
locations and algorithms are unchanged. This target does not use the Skia SDK,
OpenGL, wx or GacUI. The GPU backend links it, and the GacUI session links only
this CPU target. Therefore `WITH_GACUI_SKIA_AUDIO=OFF` still permits session
content analysis without making the main application depend on Skia GPU code.

## Session API and identities

- `RequestContent(AudioContentRequest)` validates the request before changing
  active state, returns its request ID and asynchronously starts/replaces work.
  Inputs reuse `ContentAnalysisConfig`, `ContentViewportRequest` and the
  immutable `SpectrumBandPlan`. The session assigns `viewport.generation`;
  caller-supplied worker generations have no authority.
- `ContentSnapshot()` and `on_content_changed` provide the latest immutable
  upload payloads, actual worker generation, session source generation, request
  ID, viewport/band plan, decoded frontier, pending state and display error.
- Partial payloads are the ready visible tiles, not necessarily a contiguous
  prefix. Missing data is not synthesized as silence. Completion requires the
  requested visible payloads, not merely an idle worker or a decoded provider.
- `CancelContent()` immediately revokes the UI request ID and pending state,
  retains ready payloads, and queues analysis retirement on the session worker.
  `Open` and `Close` revoke and clear content. Failed/cancelled opening retains
  the old audio source, against which the caller can make a new content request.
- `PlayRange` and `Stop` do not cancel this independent content operation or
  change its identity. The older `RequestWaveform` API keeps its own contract.

Every publication is checked against both the current session source generation
and content request ID on the UI thread. Internal worker generations can restart
when a worker is recreated, so they are not sufficient to identify a source.
An old ready signal never supplies a viewport: the owner queries the current
visible keys. Queued worker failures are rechecked with `IsFailureCurrent`, then
subject to the same session/request checks before reaching the UI.

## Ownership and scheduling

The accepted source lazily owns an `AudioContentSource`, which borrows its
provider and owns the original `ContentWorker`. Candidates do not start analysis.
All control, cache queries and retirement happen on the AudioSession owner
worker; provider I/O happens on ContentWorker's existing analysis thread.
Production providers use the factory's locking/cache contract. Injected providers
must also permit concurrent content, legacy waveform and playback reads.

Ready/error callbacks only publish a bounded notification and wake the owner.
They never invoke UI synchronously or wait for an owner reply. The owner
coalesces immutable snapshots through the established lifetime-aware main queue.
Analysis errors are content errors, not playback errors: they do not release a
healthy player, undo a successful open or alter the shared audio clock.

ContentWorker defers tiles beyond the decoded frontier but does not subscribe
to provider progress. The session uses its existing polling loop to detect a
changed frontier and resubmit a pending viewport. It does not resubmit on every
tick. Geometry, band planning and cache sizing use the existing shared planners.

Cancel, replacement-open and close may need to wait for an in-flight native read
on the owner worker. UI cancellation/close requests return without joining it.
Before destroying a provider, source retirement joins its analysis worker and
retires the player. Terminal `Shutdown` joins the owner before releasing runtime
dispatch. It does not detach a thread or promise to interrupt arbitrary native
decoder calls. No mutex required by a content callback is held across a join.
As with other uninterruptible provider operations, an owner already joining a
cancelled analysis read can delay later queued worker commands. This is not a
hard real-time cancellation guarantee.

## Validation and remaining work

`gacui-audio-content-smoke` exercises the actual AudioSession boundary with the
existing runtime main-queue hooks, real PCM fixtures and controlled provider/
silent-player collaborators for lifecycle faults. It uses the existing isolated
process supervisor, a 120-second total timeout and a 135-second CTest timeout.
It needs no GUI input, interactive clipboard or audible output. The runner
requires every named result and a successful process exit, not just compilation.

From the repository root in the existing GacUI build:

```powershell
cmake --build build-gacui --config RelWithDebInfo --target gacui-audio-content-smoke --parallel 4
ctest --test-dir build-gacui -C RelWithDebInfo -R '^gacui_audio_content_smoke$' --output-on-failure --timeout 135
```

Preserve the build's toolchain, dependency features and configuration. Final
execution evidence is recorded in the [progress tracker](gacui-probe-progress.md).

The subsequent [main-panel increment](gacui-audio-panel.md) builds the existing
Skia `ContentFrame` from these payloads and the main panel's viewport/settings/
timing state, then connects it to the composited audio surface. It retires the
old presenter cache on source changes and content-request revocation: failed or
cancelled opens can recreate a worker for the same accepted source, also reusing
internal generations and tile keys. Its bounded native interaction scenarios use
pinned GacUI automation, not global input.

Shared provider/FFT/cache/playback bugs remain work for `exp`, not opportunistic
changes in this integration branch. These increments do not close full audio
interaction/settings parity, physical A/V quality, GPU/RDP/VM compatibility,
IME/native clipboard, the reported seek defects or the wider migration gates.
