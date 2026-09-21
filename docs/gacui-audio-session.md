# GacUI audio session and applied-line audition

## Scope

This Windows/MSVC increment adds audio-only audition to `AegisubGac`'s existing
workspace. It reuses the C++ audio providers, conversion/cache policy and native
XAudio2 backend. It does not introduce a second subtitle model, move the old
source files, or make wx a hidden dependency of the GacUI host.

The workspace provides audio open, per-open provider choice, progress and track
choice, Cancel, **Play applied line**, Stop, volume and close. The audition range
comes from `SubtitleDocument::ActiveLine()` after Apply/Undo/Redo or selection
changes. Editing a timing draft alone does not change that applied-line range.
The subsequent waveform increment adds **Play selection**, which auditions the
staged range without Apply; it does not redefine Play applied line. Audio-only
audition does not start, seek, or synchronize the video session and first stops
any workspace A/V coordination.

This closes only the narrow audition gate described in
`gacui-probe-progress.md`. The subsequent [A/V playback increment](gacui-playback.md)
adds separate coordinated controls in the video panel. The
[waveform/timing-draft increment](gacui-waveform.md) adds a worker-fed mono view,
visual range preview and explicit timing staging. Its final acceptance evidence
is tracked separately; spectrum/multichannel parity, perceptual A/V and audible
media-content acceptance, the two user-reported video defects, platform coverage
and the complete host-migration goal remain open.

## Ownership and open acceptance

`src/ui/gacui/audio_session.{h,cpp}` provides a UI-thread API and immutable-to-the
consumer snapshots. A single owned worker creates, uses and destroys both the
source provider and the player; the player borrows its provider, so the player is
retired first. Device work and decoding do not move into control event handlers.

Opening is a staged operation:

1. The UI creates an open generation and cancels obsolete open/play requests.
   Starting a replacement also stops the old playback; preserving an accepted
   source does not imply automatically resuming it.
2. The worker opens and validates a candidate provider and constructs its player.
   The existing accepted source is not discarded merely because decoding or
   player creation for a replacement has begun.
3. Progress, notifications and asynchronous track choice are marshalled to the
   UI through lifetime-checked dispatch. Waiting for a track answer is
   stop-token-aware; cancellation does not require a user reply.
4. The UI accepts only the still-current, uncancelled generation and returns an
   acceptance message to the worker. Only then does the worker replace the
   accepted source. Late queued completions cannot overwrite a newer request.
5. Failure, cancellation and supersession preserve the previous accepted source
   and publish the appropriate result rather than turning an unsuccessful open
   into a successful empty state.

Playback updates are coalesced and carry source generation and command revision
checks. Closing invalidates accepted UI state and retires source/player on the
worker. Shutdown is terminal and joins that worker while runtime dispatch is
still installed, then invalidates callback lifetime. It never relies on a UI
reply to cancel a track choice. Native driver/decoder calls which are not
interruptible can still delay shutdown; the implementation does not claim a
hard real-time driver-cancellation guarantee.

## Provider preference and cache policy

The new overload in `src/audio_provider_factory.{h,cpp}` is:

```cpp
GetAudioProvider(filename, preferred_provider, path_helper,
                 background_runner, notifications, choices);
```

It supplies a per-request preference to the existing provider selection and
failure-reporting logic. The old configured-preference entry point delegates to
it. The request does not temporarily rewrite the global `Audio/Provider` option;
concurrent host work therefore does not observe a probe-only preference.

The cache-aware overload preserves the existing policy:

- Source `NeedsCache()` is captured before conversion.
- Existing sample-format/rate/channel conversion remains in place.
- Disabled or unnecessary cache uses the existing lock wrapper.
- RAM and disk cache selection uses `Audio/Cache/Type` and the configured disk
  location through the supplied path service, including the existing 32-bit
  RAM-limit fallback notification.
- Source/cache errors keep their existing failure behavior. A provider's
  processed frontier alone is not proof that every cached block decoded
  successfully; the underlying cache's checked-read recovery contract remains
  authoritative.

The session publishes the decoded frontier and rejects an audition whose end is
not yet decoded. It does not turn an unready range into silence and report that
as a completed audition. This work does not replace the shared cache providers
or invent another cache configuration store.

## Timing and completion contract

`AudioSession::PlayRange(start_ms, end_ms)` accepts a positive, ordered half-open
millisecond range with 32-bit millisecond bounds. It preserves wx
`AudioController`'s **separate start and duration rounding**:

```text
start_sample = ceil(start_ms * sample_rate / 1000)
count        = ceil((end_ms - start_ms) * sample_rate / 1000)
end_sample   = min(start_sample + count, source_sample_count)
```

The end is not independently rounded from `end_ms`. At 44.1 kHz, `[1, 2)` ms
therefore starts at sample 45 and requests 45 samples, ending at 90; `[999, 1000)`
ms is clipped to the source endpoint and requests 44 samples in a one-second
source. Invalid, empty, wholly out-of-source and unready-cache ranges are
reported rather than silently normalized into successful playback.

The snapshot distinguishes starting, stopping, playing, completed and error.
Strict `AudioPlayer::CheckPlaybackError()` checks surround state queries, so a
terminal XAudio2 failure cannot be mistaken for `IsPlaying() == false` and
reported as natural completion. Failure clears completion and retires the
failed player. A genuinely very short range may finish before its start
acknowledgement reaches the session worker; absent a strict backend error, that
is legitimate completion, not an artificial startup failure.

This strict device-state contract is not a claim that all historical decoder
or legacy-player APIs were redesigned. Existing non-XAudio2 backend behavior is
retained; backends without the cancellable-start capability reject that request
explicitly instead of pretending ordinary `Play` is cancellation-safe.

## Native cancellation boundary

### Waveform queries and playback controls

The same worker now owns the mono display adapter and shared waveform-summary
cache. `RequestWaveform` has an identity separate from playback revision and
publishes immutable ready-prefix data through `on_waveform_changed`, not through
every position update. Only complete decoded 32-column blocks are admitted while
the source is incomplete; final EOF padding becomes available after decoding
finishes. Display errors are separate from output errors and do not retire a
healthy player. UI paint/input never reads a provider.

Play/Stop cancel the current display request, retaining its published prefix;
Open/Close clear it. The window reissues its viewport after control transitions
settle. Display work is still permitted during playback and uses existing
provider locks. One block is processed per worker iteration with cancellation
checks between shared source reads; an in-flight native read can still delay a
control command. There is no hard latency or contention-free playback promise.

Requests are limited to 8192 columns and one sample..1000 ms per column. The
underlying cache's global-column metadata remains source-length/zoom dependent,
so this is not a constant whole-process-memory bound. See the waveform contract
for numeric representability, viewport limits, draft preservation, local capture
cancellation, and the seven-check waveform acceptance scope.

### Native output startup

The real XAudio2 backend remains in `src/audio_player_xaudio2.cpp`. Its
`PlayWithCancellation` handoff has monotonically increasing request IDs,
cancelled and completed generation tracking, and a bounded wait for startup
acknowledgement. The scoped stop callback only updates cancellation state and
signals native events. It does not touch controls, invoke UI work, or require the
session worker to resume before it can cancel a pending native start.

The callback is destroyed before the call returns; it cannot outlive the
worker-owned player. The backend checks cancellation before starting a prefilled
voice and immediately afterward. A pending older stop event cannot cancel a
newer generation. Stop/Close/replacement requests cancel the current operation
before queueing their worker-side work, including when the native backend is
still blocked in the initial provider read.

`Shutdown` still owns the final join and player-before-provider retirement. It
is not valid to destroy either object from a stop callback or to satisfy a
shutdown test by detaching a still-running worker.

## Build and dependency boundary

`aegisub_audio_xaudio2` compiles the existing backend once for both hosts. Each
host retains its own `audio_player.cpp` factory table; the wx host keeps its
other audio backends. The shared target exports `WITH_XAUDIO2` to its consumers
and links the common app runtime for configuration and tracing, not wx.

`WITH_XAUDIO2` remains optional. A GacUI-only configuration discovers it and
uses XAudio2 as the default player when enabled. Explicit `WITH_XAUDIO2=OFF` is
not overridden; an empty factory table is valid and opening a player then
reports that no audio players are available. Only the no-backend configure and
factory compilation were verified in this increment, not a complete no-audio
host build.

With `XAUDIO2_REDIST=ON`, `aegisub_stage_xaudio2_runtime(target)` copies
`xaudio2_9redist.dll` beside each host/test executable. The runtime can be
selected through `AEGISUB_XAUDIO2_RUNTIME_LIBRARY`; a missing deployment DLL is a
configuration error. System XAudio2 is linked when redist is disabled. Shared
core export targets do not acquire a wx or GacUI dependency through this target.

Run commands from the repository root and keep the existing build directory's
toolchain, triplet and configuration. In particular, **preserve
`VCPKG_MANIFEST_INSTALL=OFF` when an existing build shares an installed package
tree**. Changing host flags must not trigger an unintended reinstall or remove
packages used by another build. Use a separate dependency install tree for
manifest-feature/triplet experiments; a shared installed tree is not a scratch
package cache.

For an already-configured probe build, normal host/session validation is:

```powershell
cmake --build build-gacui --config RelWithDebInfo --target AegisubGac gacui-audio-smoke --parallel
ctest --test-dir build-gacui -C RelWithDebInfo -R '^gacui_audio_smoke$' --output-on-failure
```

The actual-output test is separately opt-in. Its executable target is
`audio-playback-smoke`; `AEGISUB_ENABLE_AUDIO_DEVICE_SMOKE` defaults to `OFF`.
For an existing shared-dependency build, explicitly preserve installation mode
when enabling its CTest registration:

```powershell
cmake -S . -B build-gacui -DVCPKG_MANIFEST_INSTALL=OFF -DAEGISUB_ENABLE_AUDIO_DEVICE_SMOKE=ON
cmake --build build-gacui --config RelWithDebInfo --target audio-playback-smoke --parallel
ctest --test-dir build-gacui -C RelWithDebInfo -R '^audio_playback_device_smoke$' --output-on-failure
```

The CTest owns a 60-second deadline and an artifact working directory; the
executable also has a 45-second watchdog. It uses only all-zero PCM and zero
player volume, does not manipulate global input or system volume, and explicitly
fails if an output device is unavailable. It is not an automatically passing
headless substitute for a device test.

## Acceptance evidence and limits

The final `RelWithDebInfo` audio increment passed the following seven checks in
`tests/smoke/gacui_audio_smoke.cpp`:

| Named check | Boundary exercised |
| --- | --- |
| `AudioSessionSelectsPcmAndPreservesConfiguredCachePolicy` | Real generated PCM bytes/provider reporting; explicit provider override; no-cache, RAM and disk policy without mutating global preference. |
| `AudioSessionPreservesAcceptedSourceAcrossOpenFailureCancellationAndSupersession` | Accepted source preservation, staged UI acceptance, cancelled and already-queued stale completions. |
| `AudioSessionMarshalsTrackChoiceAndCancelsWithoutUiReply` | UI thread choice delivery, selection validation and cancellation without a reply. |
| `AudioSessionClampsRangesRejectsUnreadyCacheAndTracksCompletion` | Source clipping, invalid ranges, cache readiness, wx-compatible 44.1 kHz rounding, completion and strict output failures. |
| `AudioSessionCancelsPendingStartsOnStopCloseAndReplacement` | Pending-start cancellation for all three invalidation paths. |
| `AudioSessionOwnsPlayerLifetimeAndSuppressesDestroyedCallbacks` | Worker access/destruction order and suppression of callbacks after owner destruction. |
| `AudioWindowUsesAppliedSubtitleRangeWithFakePlayerAndVolume` | Owned workspace controls, active applied timing rather than drafts, volume and close state using an injected player. |

The controlled players in that suite establish session/UI contracts, not native
sound output. The separate real-factory `tests/smoke/audio_playback_smoke.cpp`
passed four checks on an available XAudio2 output:

1. `RuntimeUsesIsolatedProfile`
2. `SilentPcmPlaybackStartsAdvancesAndStops`
3. `CancelledPrefillReturnsBeforeProviderRelease`
4. `CancelledPrefillNeverStartsAndNextGenerationSurvivesStaleStop`

The final native record is
`build-dir/artifacts/gacui-audio/native-final-5e383a0262574fc5a93f83a29d62f07d`:
exit zero, timeout false, four PASS entries and no global input. Its strengthened
oracle requires every native snapshot's nonnegative played-frame counter;
cancelled-prefill snapshots consume zero samples before the only successful
replacement start, after which the actual voice consumes samples. Event/barrier
synchronization holds the real provider read, while finite timers bound state
waits. A fake player is not used in this executable.

The retained native traces verify startup, consumption, stop and the tested
cancellation/generation ordering with **zero PCM and zero volume**. They do not
verify audible media quality, distinguish old/new sample content, measure
speaker output or establish A/V synchronization. Transient queued-buffer counts
after flush are not proof of sample-content continuity or absence of residue.

Other final evidence under `build-dir/artifacts/gacui-audio`:

- `build-final.log` and `build-smoke-verified.log`: GacUI host/probe, all eight
  GacUI smoke executables and native smoke built, including final test cleanup.
- `tests-final.log`: all 14 GacUI/core CTests passed (nine GacUI and five core),
  with the audio-session test taking 2.80 seconds.
- `full-cpp-final.result.txt` and `full-cpp-final.stdout.log`: full `test-aegisub`
  passed 2,590 of 2,626 tests, with 36 existing skips and no failures; wx
  `Aegisub` and `aegisub_core_link_audit` built. Exit zero, no timeout, 900-second
  total deadline.
- `core-link-audit.result.txt`: the whole-archive audit executable ran separately
  with exit zero and no timeout under a 30-second deadline.
- `main-process/result.json`: actual `AegisubGac` launch, resize to 820 x 760 and
  normal `WM_CLOSE` teardown passed on an isolated desktop with process exit
  zero and no global input. This is native-lifecycle evidence, not layout-pixel
  quality assurance.
- Changed C++ sources completed clang-tidy with no newly introduced unsuppressed
  `modernize-` or `performance-` warnings. The cache-source fixture documents a
  single narrow suppression for the mandatory by-value provider-factory callback.

These records close this increment's narrow audition/control gate. They do not
close the outstanding gates in `gacui-probe-progress.md`, replace user-reported
video failures with numeric-state assertions, or justify removing the wx host.
They are historical audio-increment results, not evidence that every later
waveform change has passed. The waveform increment's wx/core regression,
16/16 selected CTests and separate actual-main lifecycle results are recorded in
[the waveform contract](gacui-waveform.md) and the progress tracker.
