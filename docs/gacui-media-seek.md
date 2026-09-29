# GacUI Complex-Media Seek Acceptance

## Scope and current status

This increment extends the [real-media workspace workflow](gacui-media-workflow.md)
with four explicit acceptance gates: long-GOP video, irregular video timestamps,
lossy-audio delay/preroll, and overlapping seeks/source replacement. The target
is `gacui-media-seek-smoke`, the CTest is `gacui_media_seek_smoke`, and the runner
suite is `media-seek`.

**The four-gate workflow passes after integrating `exp` on 2026-09-29.**
The prior Opus origin/count and preroll blocker is closed by shared commit
`d0ad06f41`, with the original reference and tolerances unchanged. Both real
providers complete the long-GOP, VFR, lossy-audio and overlapping-seek/source
replacement paths. The [progress tracker](gacui-probe-progress.md) separates
this result from unresolved wx UI parity and user-reported video defects.

This is a test/fixture/registration increment, not a new media implementation.
The host retains the production provider factories, asynchronous sessions,
configured caches and composited video surface. Both `FFmpegSource` and
`LsmasNative` must pass the relevant cases; selected-provider reports are checked
so a successful fallback cannot impersonate the requested decoder.

## Independent fixture contract

The [owned synthetic fixtures](../tests/fixtures/media-seek/README.md) contain
320 x 180 H.264 video with keyframes at frame 0 and 48, real P/B frames and two
long GOPs. They are not all-intra files disguised by a container extension.

| Fixture | Video timestamps | Audio | A/V-aligned sample count |
| --- | --- | --- | ---: |
| `cfr-aac.mp4` | 80 frames, `40 * n` ms | 48 kHz mono AAC, PNS disabled | 165088 |
| `vfr-opus.mkv` | 64 frames, `200 * floor(n / 4) + [0, 20, 80, 120][n % 4]` ms | 48 kHz mono Opus | 164832 |

Integer-millisecond timestamps keep this acceptance independent of the two
providers' differing fractional-millisecond rounding conventions. Every frame
contains an eight-bit luminance barcode derived from its presentation index.
A separate lower region identifies the source file. These expected values come
from the generated scene, not from the frame number reported by the decoder.
The fixed pixel tolerance is four 8-bit levels; captured alpha must be 255.
Together with accepted/drawn frame identity, the barcodes distinguish wrong
presentation order, stale frames and stale sources.

`reference.txt` contains the timestamp lists and eight 960-sample (20 ms) PCM
blocks per file. The audio reference comes from an independent FFmpeg timeline
decode, not either provider under test. The blocks cover the initial silence,
the positive-offset boundary, later signal and the final source boundary.
The actual first decoded audio timestamps are 10464 samples for AAC and 11232
for Opus; they must not be replaced by the requested encoder input offset.
The generator separately checks codec/container timing, source-signal alignment
and fresh FFmpeg input-side seeks. FFmpeg and Python are regeneration tools,
not runtime test dependencies.

## Four required gates

| Gate | Exact PASS record | Required evidence |
| --- | --- | --- |
| Long GOP and reordered frames | `ComplexMediaLongGopSeeksReachDecodedPixels` | Both real providers expose the expected keyframes/timestamps and reach the correct composited barcode on nonmonotone, repeated, keyframe-adjacent, first/last and clamped frame requests. |
| Irregular time mapping | `ComplexMediaVfrTimeSeeksRespectIrregularBoundaries` | Both providers retain every fixture PTS; time requests immediately before, at and after irregular boundaries reach the independently determined frame and pixels. |
| Lossy delay and preroll | `ComplexMediaLossyAudioDelayAndPrerollMatchReference` | Both providers read the independent PCM blocks through a direct uncached path and, separately, through the normal RAM-backed host audition path. |
| Superseded work and source identity | `ComplexMediaRapidSeeksAndReplacementRejectStaleFrames` | Native slider/Next input and overlapping asynchronous requests reach the final barcode; held old decoder work cannot regain acceptance after a newer seek or source replacement. |

The `SeekTime` assertions use the editor's existing START convention: choose
the first frame timestamp at or after the requested time. They do not silently
substitute the running transport's EXACT/floor convention. A separate real
video-only transport case checks EXACT/floor before, at and after the same
boundaries, using its controlled monotonic clock and real draw acknowledgement.
This checks mapping, not physical frame-display duration or A/V drift.

## Two distinct audio checks

The default RAM cache remains enabled. Cache behavior must not conceal whether
the underlying lossy decoder can seek, so the test uses two deliberately
separate checks:

1. **Uncached provider seeking.** On the source-opening worker, the helper opens
   `GetAudioProviderWithPreferred`, verifies the real provider identity and
   absence of RAM/disk storage, then requests the eight blocks in nonmonotone
   order without sequential warmup. Every sample must be written. Out-of-source
   padding and wholly silent reference blocks must remain exactly silent.
   Native mono signed16 and float32 outputs use the production checked mono
   conversion, never a raw float read into an undersized signed16 buffer.
   For signal blocks, normalized RMS error is
   `sqrt(sum(max(0, abs(actual - reference) - 2)^2) / sum(reference^2))`, bounded
   by **0.01**. The two-LSB quantization allowance and bound were approved
   before project-provider PCM was measured, and independently calibrated
   against fresh FFmpeg seeks and wrong-shift/silence/truncation/source mutations.
   They are not fitted to failing provider output. AAC/Opus random decoding is
   not misrepresented as bit-identical to a continuous decode.
2. **Normal host cache and audition.** A separate full `GetAudioProvider` open
   supplies the session's default RAM cache. The test verifies its storage kind,
   exact sample rate/count and completed decoded frontier. A silent worker-owned
   output device reads the requested real PCM blocks, verifies the exact range
   and requires a playback identity, then compares every sample with the reference
   using the separate fixed **two-LSB** bound and exact leading silence. The
   session clips a tail audition at source EOF; that clipped range and every
   returned sample are checked, while the uncached check still covers all 960
   samples including exact out-of-source padding. It must stop and revoke playback
   authority between ranges. Passing this check alone is not proof of direct
   codec random seeking.

No physical audio device is opened. The tests therefore establish sample
content, timeline/range identity and ownership, not audible quality or physical
A/V synchronization. Existing decoding, cache, resampling and FFT algorithms
are not changed to accommodate the fixture.

## Real decode with controlled completion order

The video decorator delegates actual decoding to the selected factory provider,
including its native-frame, color, geometry and cache capabilities. It never
generates substitute pixels. A finite gate holds a chosen request only after
the real decode has completed. The test can then issue newer requests before
releasing that old result, without relying on machine speed or a sleep race.

Source replacement additionally identifies the decoder thread's queued frame
publication and withholds only its first future publication while the independent open worker
accepts the replacement. Draining the old publication must not change the
accepted count, frame revision or replacement source's barcode. These are
completion/acceptance tests, not evidence that a native codec call can be
interrupted immediately. Decoder serial queues share pool threads: retaining
the thread identity indefinitely could accidentally withhold new-source work.

The native-input case clicks the actual seek track and sends a burst through
the actual Next button. It does not substitute `SetPosition`, invoke a click
handler directly or repair the result with a follow-up direct seek. Other
session-level bursts remain explicitly session-level tests. Live unsaved body text, an independent pending timing range and the exact
document revision must survive these media operations. After discarding only
the timing draft, one Undo must return to the saved body/history baseline.

## Isolation, registration and remaining gates

The existing private-desktop supervisor and owned GacUI IO are reused. No
global input, foreground focus change, desktop switch, interactive clipboard
or hardware audio is needed. The injected chooser supplies fixture paths;
operating-system file-picker interaction is not under test.

CTest supplies the repository-relative directory `tests/fixtures/media-seek`.
Only `cfr-aac.mp4`, `vfr-opus.mkv` and `reference.txt` are copied into the unique
run directory, inside the supervised worker deadline. Decoder indexes and
caches remain in that run/profile, not alongside the committed fixtures. The
supervisor has a 120-second total bound; CTest has 135 seconds and runs serially.
Registration requires Windows GacUI, Skia audio and both decoder capabilities.
Unavailable configurations do not silently pass a reduced suite.

The previously reported `GAC-VIDEO-001` and `GAC-VIDEO-002` remain **open**.
The proposed native track-click and Next-burst cases can provide narrow evidence
on these two owned files once executed; they are not, by themselves, proof that
the user's original defects have been reproduced and repaired. Arbitrary media,
physical presentation/synchronization, GPU/RDP/VM compatibility, device recovery
and native clipboard/IME retain their separate acceptance gates. Confirmed
shared-media defects must be reproduced and fixed on `exp`, then merged into
this integration branch, rather than changing production algorithms here just
to make a new test pass.

The historical Opus failure, unchanged raw-container evidence and scoped closure
are recorded in [the shared-provider reproduction note](gacui-opus-timing-repro.md).
Uncached seeking and cached audition remain separate required assertions.
The suite collects independent case failures so a failed audio gate does not
prevent video seek/source-lifetime cases from running; any failure still makes
the complete CTest fail.

## Reproduction and evidence

Use the existing RelWithDebInfo/x64 GacUI build with both providers, Skia audio
and the modern Matroska parser enabled:

```powershell
cmake --build build-gacui --config RelWithDebInfo --target gacui-media-seek-smoke audio-timeline-smoke --parallel
ctest --test-dir build-gacui -C RelWithDebInfo --output-on-failure -V -R '^(gacui_media_seek|audio_timeline)_smoke$'
```

Each GacUI run creates a unique `build-gacui/artifacts/gacui-media-seek-*`
directory containing `supervisor.json`, `media-seek-result.txt`,
`media-seek-diagnostic.txt` and staged owned inputs. Pixel/barcode comparisons
run against captured composited pixels in memory; this gate does not export
full-window screenshots.
The current integration also preserves the standalone provider output in
`build-gacui/exp-merge-core-tests.log`. These artifacts can be regenerated with
the commands above; old artifacts are not substitutes for running a new build.

The retained E2E was brought forward to the current workspace contract: live
body editing from `dd245b37a`, and explicitly visible media panes after the
layout change in `e15066a5f`. Native provider selection/seek/Next input is not
replaced with direct selection setters to bypass hidden controls.
