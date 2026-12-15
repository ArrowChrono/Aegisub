# Known audio issues

## Spectrum compatibility

Only the **Average channel energy per frequency bin** setting (mode 2) changes
how channels are combined. It now averages linear power before applying the
brightness curve. Silent channels count toward the average, so a tone confined
to one channel can look brighter than in earlier versions. Time-domain downmix
and strongest-channel mode keep their existing meaning. Existing preferences
need no conversion.

The CH menu shows the channels available to the display. A mono decoder or
`s16 mono` input temporarily disables per-channel controls. Returning to a
multichannel source with `float32` input restores the saved mix method.

At wide zoom levels the wx spectrum uses one FFT window per column, with its
center aligned to the hop at or before the column's left edge. When neighboring
windows leave a gap, a short sound can disappear from the spectrum. For
example, a 1024-sample window covers about 21 ms at 48 kHz, leaving gaps at
40 ms per column. Zoom in or check the waveform to locate short sounds. The
Skia overview can combine multiple windows per column, so switching backends
can change which sounds are visible.

## Output backend validation

Windows keeps XAudio2 and its redistributable. The miniaudio candidate is opt-in
while the device gates remain open. For a Windows comparison build, use a fresh
build directory and the release preset with `-DWITH_MINIAUDIO=ON` and
`"-DVCPKG_MANIFEST_FEATURES=skia;miniaudio"`. The manifest baseline selects
miniaudio 0.11.25 (Unlicense or MIT-0). For a prepared toolchain, set
`MINIAUDIO_INCLUDE_DIR` to the directory containing that version's `miniaudio.h`.
The implementation is compiled into the GUI and device smoke only. Linux needs
a working audio service or PCM device at runtime. The null backend is disabled.

Enable `WITH_SMOKE` and `BUILD_TESTING`, build `miniaudio-playback-smoke` and run
`ctest --test-dir <build> -C RelWithDebInfo --no-tests=error -V -R '^miniaudio_playback_smoke$'`.
The test plays low-level stereo markers. It checks source progress, a partial
last buffer, endpoint changes, underrun and stop. The cursor estimates device
consumption from negotiated buffering. Confirm actual sound and sync separately
by loopback before retiring a backend.

Use a copy of the profile for comparisons. When both DirectSound players are
absent, their names migrate to XAudio2 if available, otherwise to miniaudio.
Other removed player names migrate only when miniaudio is available. Existing
choices and unknown strings survive. A temporary open failure leaves the saved
choice intact. XAudio2 still reads both DirectSound buffer settings. A unique
PortAudio name can seed an unset miniaudio device. Missing or ambiguous devices
use the system default and leave a diagnostic in the log. Select the desired
output in audio preferences. For rollback, restore the matching binaries and
profile copy together.

On Windows build 26300, a five-round factory comparison used 48,013 stereo
frames at 48 kHz. All five players requested the final frame. Before deferred
shutdown, Stop calls after 1.15 s took 11.1–16.9 ms for miniaudio and less
than 1 ms for the others.
The original adapters used different buffering and channel policies. This
comparison cannot establish equivalent latency or audible tails. The portable
candidate passed GUI recovery checks with both miniaudio and a migrated
DirectSound-old profile. Keep both DirectSound implementations pending matched
hardware tests, hotplug, resume and GUI sync. Native Linux and macOS still need
independent tests, including CoreAudio allocation and shutdown failures.

Stop freezes the cursor and stops submitting source frames. The worker discards
reads from superseded ranges and handles device start and stop. A blocked read
can still delay the next range or destruction. After natural completion the
worker keeps the endpoint running for one second. On WASAPI, an interrupted
range with outstanding frames gets only a 2 ms replay window because streaming
silence for longer extended the measured tail. Frames already queued to the
endpoint can remain audible after Stop returns.

Five paired runs on the same Windows endpoint at 48 kHz used the same 10 ms
period request and three periods. Median Stop time during playback fell from
14.284 to 0.011 ms. After completion it fell from 17.650 to 0.010 ms. Median
Stop plus immediate Play fell from 20.031 to 0.011 ms. The last signal in
process loopback was 52.0 ms after the stop request before the change and
54.6 ms after it with deferred shutdown. The ranges overlapped. Streaming
silence for a full second on interruption had increased the median to 71.8 ms.

Windows process loopback initially missed the first 48 kHz marker and showed
integer gain wrapping at 8x. One silent period still missed opening markers
with prefetch, so WASAPI now primes two periods on cold starts without
charging the source clock. The output boundary converts PCM to float
before miniaudio applies gain and clipping. In five rounds at 44.1 and 48 kHz,
process loopback detected both markers at unity, half and 8x gain. Mute stayed
below the detection threshold. This measures the process mix, not physical
speaker latency.

On WSL2 Ubuntu 24.04, the WSLg PulseAudio RDP sink played five rounds through
miniaudio at 44.1 and 48 kHz. Median Stop times were 0.036 and 0.032 ms
respectively. The legacy PulseAudio player also opened the sink.
PortAudio reported no output devices in all five attempts, so a paired Linux
performance comparison remains unavailable. Pointing only the smoke process at
an unreachable PulseAudio socket resulted in an open error. Five unsuccessful
legacy PulseAudio connections and five OSS setup failures on a non-audio file
each left the harness at five open descriptors.

The retained PulseAudio adapter now stops the mainloop before releasing
callbacks on failed construction and shutdown. OSS closes its descriptor on
setup failure. OpenAL allocates the decode buffer before opening a device.

## PortAudio: incomplete final callback and abrupt stream completion

**Deferred.** The Windows reference adapter failed to compile with the project's
strict wx string conversions at `list.push_back("Default")`. A separate harness
using wx defaults exercised the unmodified adapter. It did not inspect final
callback padding. Construction failures after `Pa_Initialize` can also bypass
`Pa_Terminate`. Both findings remain open while the adapter is retained.

### Conditions and source evidence

The affected code is `PortAudioPlayer::paCallback` in
`src/audio_player_portaudio.cpp`, currently lines 220-235. A playback selection
or the audio's final range can end partway through a callback:

```text
0 < end - current < framesPerBuffer
```

The callback writes only `lenAvailable` mono S16 samples, advances `current`,
and returns continue. It does not initialize the remainder of `outputBuffer`.
On the following callback, no samples remain and it returns `paAbort` rather
than requesting normal completion and draining queued output.

The unwritten tail could expose previous or otherwise unspecified buffer
contents. Aborting rather than draining could also cut off queued final audio.
These are consequences identified from the control flow, not observed playback
glitches or a measured device capture. This backend is disabled in the inspected
Windows build and does not explain the shared Opus timeline regression.

### Record and history

The original investigation was recorded in the ignored build artifact
`build-dir/artifacts/opus-timing/audio-chain-audit.md`, under "Static finding:
PortAudio leaves the final output block partly unwritten". This document is the
durable deferred-issue record; the build artifact need not exist in a checkout.

The current callback lineage traces to commit
`1b9f38747b3956f76ec3f9988df3f632ddda4de0` (2009-06-10), which replaced the
PortAudio player with the PortAudio2 implementation. Its partial-fill/continue
and subsequent `paAbort` behavior predates the recent provider, cache, and Opus
changes. The historical commit mentions issue #876 about the backend replacement;
that reference has not been verified as a ticket for this particular EOF defect.

### Reproduction and acceptance when a test host is available

1. Use a supported PortAudio-enabled build with a working output device. Record
   the PortAudio version, host API, callback sizes, sample rate, and output latency.
2. Play known nonzero PCM ending before, exactly at, and just after a callback
   boundary, including a selection shorter than one callback. Bound each process
   run to 30 seconds and treat a timeout as failure.
3. Use callback instrumentation with a nonzero sentinel in the output buffer to
   distinguish valid PCM from unwritten samples; also capture actual output to
   determine whether queued final samples are lost. Do not infer an audible
   failure solely from the static finding.
4. Acceptance for a future fix: every submitted output sample is initialized;
   samples beyond the requested range are silence; valid final samples are
   drained without truncation; playback reaches the stopped state; and replay
   starts without stale tail audio. Keep user-requested immediate stop separate
   from natural range completion.

No production fix, backend configuration change, or runtime validation is part
of this deferred record.

## Legacy cache preemption test synchronization (2026-10-20)

**Status:** Diagnosed and corrected in the tests. The observed failure is a
synchronization assumption about a legal scheduling order, not evidence of a
cache data race. Production cache behavior and cancellation policy are unchanged.
This conclusion is limited to the investigated failure chain, not a whole-module
race audit.

### Failure and introducing commit

The configured C++ run during Font Audit validation failed
`lagi_audio_display.spectrum_analysis_cache_visible_miss_preempts_remaining_prefetch_batch`:
provider calls were 3 rather than 2, block 1 was ready, prefetch builds were 3
rather than 1, and busy skips were 0. The complete original report remains in
`build-gacui-preferences-validation/artifacts/font-audit-safety/build-cpp.log`.

`56b004913d608b0c962c33ab067daa1effb5384e`
(`audio_display: optimize legacy caches and Skia retained rendering`) introduced
both background FFT batch building and this test, including its provider gate
and contention wait. The parent only issued prefetch hints and had no such
background FFT test. The analogous waveform test has the same lineage and
synchronization assumption. The Font Audit changes did not introduce the issue.

### Implementation contract versus the test assumption

In both `AudioSpectrumAnalysisCache::Get` and
`AudioWaveformSummaryCache::Get`, `visible_waiters` is nonzero only while waiting
for the build mutex. Once the visible request acquires the mutex, it decrements
the counter and builds while still owning that mutex. At each subsequent missing
block, prefetch yields if a current waiter exists or the build mutex cannot be
acquired immediately. It does not promise sticky cancellation merely because a
visible request waited earlier in the batch's lifetime.

The old contention wait correctly proved that the visible waiter had registered;
it was not a premature publication or a missing memory barrier. However, the
old `Release()` then unblocked every provider read. It allowed the following:

1. Prefetch publishes the first block and releases the build mutex.
2. The worker is descheduled before checking its next block.
3. The visible request acquires the mutex, clears its waiter, finishes and returns.
4. The worker resumes with no active waiter or busy build lock and fills the
   remaining missing blocks.

The test waited only for the visible future, then assumed the prefetch batch
had already observed busy and stopped. Its metrics could still be changing
between assertions. The original 3 provider calls and later 3 published prefetch
blocks reflect different observation instants, not an inconsistent locked cache
snapshot.

### Controlled native evidence

A fixed sixteen-iteration natural-schedule observation passed all sixteen;
that was retained as an observation, not used as proof of absence or repair.
CDB then reproduced the failure once without source or memory changes: pause
prefetch at the next-block check, let visible finish, resume the worker while
holding the assertion thread, then let assertions inspect the completed batch.
The old test failed with the same four predicates: 4 provider calls, middle block
present, prefetch builds 3 and busy skips 0. The different call count is expected
because the debugger made the worker finish before all assertions.

Raw logs, XML, exact inputs and source/binary binding are under
`build-dir/artifacts/audio-cache-preemption/`, indexed by `final-validation.json`.
`cdb-original.log` records `WORKER_BEFORE_NEXT_BLOCK`,
`VISIBLE_FINISHED_BEFORE_ASSERTIONS`, then `PREFETCH_BATCH_FINISHED`.
`cdb-original.xml` records one executed and failed test. Debugger thread pauses
are deliberate schedule control, not a claim of unperturbed execution.

### Correction and regression contract

Both tests now reuse the sequenced provider gate. They release only the first
read and keep the visible read blocked until the prefetch batch has actually
stopped. The existing ready callback, after this one batch's active-range cleanup,
provides that boundary; it is not generalized to a scheduler-wide idle signal.
The tests assert:

- Exact two provider reads in the expected order and at independent sample offsets.
- Prefetch completion while the visible future is still pending, with one
  prefetch build, zero visible builds and exactly one busy skip.
- Both middle blocks absent and the visible block not prematurely published.
- After the second gate is released, one visible build, both requested endpoint
  blocks present, no middle blocks, no extra reads and the same exact busy count.

Spectrum uses blocks 10 and 13 to avoid left-edge padding and adjacent rolling
window ambiguity. The expected provider starts are 768 and 1152 for hop 128 and
half-window 512. Scope-exit releases provider gates before the visible future and
cache are destroyed; the promise outlives cache shutdown. All waits retain finite
limits and the original ten-second scenario watchdog. No assertion was widened,
scenario removed, timeout increased or retry-until-pass loop introduced.

A second CDB schedule delayed the repaired test's worker until the visible read
was active; the one-test XML passed. Its first breakpoint's optimized local was
unavailable, so it acted as a one-shot first-publication stop; the subsequent
worker-block-11 and visible-start-1152 observations establish the intended order.
Some entry-frame pretty-printer reads also report unavailable state. Those values
are not used as proof: the test's explicit pending-phase assertions and XML are
the accepted metrics evidence. The complete diagnostic messages remain in
`cdb-fixed.log` rather than being silently removed.

The focused tests, related audio suites and complete configured C++ results are
recorded separately in the evidence index, with each actual source/configuration
and report. Validation is Windows x64 RelWithDebInfo; other platforms and race
sanitizers have not been run. A passing run does not establish that the complete
cache implementation has no other races.

## Waveform block readiness after prefetch (2026-12-13)

`lagi_audio_display.waveform_summary_cache_get_if_ready_becomes_available_after_prefetch`
used a 250 ms polling deadline introduced in `1598003f80b`. The standalone cache
has no worker start deadline. `GetIfReady(0)` only looks up a published block.
The 287 ms failure during concurrent compilation recorded no worker state, so
its exact cause remains unknown.

On Windows x64 RelWithDebInfo, freezing `AudioLatestRangeScheduler::Impl::WorkerLoop`
in CDB before dequeue reproduced the null assertion. Before teardown the scheduler
still held range `[0, 0]` at generation 1. The cache showed one request, zero
builds, zero busy skips and zero stale drops. Resuming the worker while holding
the assertion thread published the block at the same generation without a second
request. This establishes that scheduling delay alone can cause the failure.

The test now logs progress if the provider has not entered its read after 250 ms.
It holds that read open to check that `GetIfReady(0)` returns empty, then releases
it and waits for the ready callback before checking block 0 and the build counts.
Replaying the delay passed. A timeout alone cannot prove a request was lost.
The following observations distinguish the controlled cases for this cache.

| Schedule or input | Observed progress |
| --- | --- |
| Worker frozen before dequeue through the final wait | One request, no hints, reads or builds. CDB confirmed the request was still queued. |
| Worker frozen after the read and before publication | One hint, one read, no builds and no busy or stale skips. |
| Two injected decode errors | The display source exhausted its retry. Two reads, one busy skip and no publication. |
| In-flight request superseded by a new range | A stale drop and only the newer block published. |

Local CDB scripts, logs and GoogleTest XML are in `build-dir/artifacts/prefetch-m49v/`
under `before-delay`, `after-delay`, `after-stall` and `after-read-stall`.
