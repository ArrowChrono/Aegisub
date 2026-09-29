# Shared Opus Timeline Reproduction

## Status and scope

**Closed for the recorded fixture on 2026-09-29.** The integration takes
`exp` through `b6a99de3a`, including `d0ad06f41` (`audio: Preserve exact
Matroska Opus sample timelines`). The old failed measurements below are retained
as historical evidence, not the status of the integrated providers.

The shared provider E2E now reaches all 16 file/provider/mode combinations, and
`gacui_media_seek_smoke` reaches all four original gates with the same fixture,
reference samples and tolerances. Both Opus providers expose 164832 samples
with the canonical origin at 11232. The uncached sparse-window normalized RMS
is 0 for FFmpegSource and 0.00603054 for LsmasNative, below the unchanged 0.01
bound; cached host audition retains its separate two-LSB sample assertion.

The fix disables backend A/V shifts and applies one sample-accurate wrapper
using raw Matroska Block timing, CodecDelay and OpusHead pre-skip before caching.
Lsmas discontinuous reads additionally honor declared SeekPreRoll. The complete
policy and source-provenance limits are in
[the shared timeline design](audio-opus-timeline.md). This closure covers the
modern-parser, video-bearing Matroska fixture, not every Opus container,
audio-only input, legacy parser or physical A/V output.

The owned input is `tests/fixtures/media-seek/vfr-opus.mkv`; its unchanged sparse
oracle is `tests/fixtures/media-seek/reference.txt`. The reference was generated
independently of either provider. Do not shift that reference, fit an offset,
widen tolerances, skip a provider or change the source to hide the discrepancy.

## Historical failure evidence: raw container timing

Independent read-only EBML inspection of the actual fixture gives:

| Field | Value |
| --- | ---: |
| TimestampScale | 1000000 ns per tick |
| Audio TrackNumber | 2 |
| First Cluster timestamp | 0 |
| First three audio SimpleBlock relative timestamps | 234, 254, 274 ticks |
| CodecDelay | 6500000 ns |
| OpusHead pre-skip | 312 samples at 48000 Hz |
| SeekPreRoll | 80000000 ns |

[RFC 9559, Section 5.1.4.1.25](https://www.rfc-editor.org/rfc/rfc9559.html#section-5.1.4.1.25)
defines CodecDelay in nanoseconds and requires subtracting it from frame
timestamps. It also identifies that delay as the codec samples discarded by
the decoder. Preserving that precision, the first retained PCM sample is at:

```text
first decoded packet origin = 234 ms - 6.5 ms = 227.5 ms
first retained sample       = 227.5 ms + 312 / 48000 s = 234 ms
leading timeline samples    = 234 * 48 = 11232
total timeline samples      = 11232 + 153600 = 164832
```

SeekPreRoll specifies the data that must be decoded after a discontinuity; it
is not another offset to add to the playback timeline. The intended encoder
input offset of 240 ms is also not this file's canonical origin: the committed
Block timestamp, CodecDelay and pre-skip determine the result.

The FFmpeg-demuxed packet PTS of 227 ms has already lost sub-millisecond
precision. Treating it as an original container timestamp and then adding
6.5 ms incorrectly makes 233.5 ms appear canonical. The raw Block is 234 ms,
not 233.5 ms. The independently decoded reference's 234 ms origin agrees with
the container calculation; it is not chosen to match provider output.

## Observed provider output

The failing diagnostic used the real uncached factory and converted its output
to mono signed-16 PCM for inspection. FFmpegSource originally reports mono
float32; LsmasNative reports mono signed-16. Both report 48000 Hz.

| Source | Total samples | First nonzero sample | Advance relative to reference |
| --- | ---: | ---: | ---: |
| Independent reference | 164832 | 11232 | 0 |
| FFmpegSource | 164496 | 10896 | 336 samples / 7 ms |
| LsmasNative | 164808 | 11208 | 24 samples / 0.5 ms |

The providers differ from each other by exactly 312 samples, the declared
6.5 ms codec delay. The earlier CFR/AAC case passed its PCM checks. The two
video groups also passed before the Opus audio failure; those partial results
do not make the combined acceptance pass.

Retained artifacts:

- `build-dir/artifacts/gacui-media-seek/test-third.log`: strict acceptance
  failure on FFmpegSource's Opus sample count.
- `build-gacui/artifacts/gacui-media-seek-31d49642b3cd43569042da8d2f81a518/`:
  `FFmpegSource-vfr-opus.txt`, `LsmasNative-vfr-opus.txt` and their corresponding
  `.s16` full-output diagnostic captures.
- `build-dir/artifacts/gacui-media-seek/opus-timeline-diagnostic.json`:
  unshifted comparisons and explicitly diagnostic fixed-offset comparisons.
- `build-dir/artifacts/gacui-media-seek/fixtures/validation.json`: independent
  fixture timeline, codec timing, reference and mutation-validation evidence.

The diagnostic compares each reference index `i` with captured provider index
`i - 336` for FFmpegSource or `i - 24` for LsmasNative, padding outside the
captured range only for this analysis. All seven nonzero reference blocks then
match within one signed-16 level. At their actual unshifted indexes, normalized
residuals range from approximately 0.626 to 2.096. This identifies a global
timeline translation, not ordinary Opus random-seek noise. **These offsets are
diagnostic only:** they are not applied by the smoke, provider or reference.

## Source-level explanation and remaining uncertainty

The [FFMS2 5.0 audio-source implementation](https://github.com/FFMS/ffms2/blob/7ed5e4d039ca9a6236bd2ebdfdd656c4304fbe04/src/core/audiosource.cpp#L125-L161)
computes the audio delay from the first indexed audio PTS relative to the first
video PTS, then adds that delay to the sample count. Its indexing path associates
packet timestamps with decoded sample counts. Using the 227 ms demuxed packet
PTS with already pre-skipped PCM explains the observed 10896-sample origin.
The public `FFMS_DELAY_FIRST_VIDEO_TRACK` contract promises alignment to frame 0
of the first video track, not an intentional extra pre-skip advance. This is a
strong shared-provider timing-defect hypothesis, not a valid alternative seek
noise tolerance. **The exact loaded FFMS2 version/build is still to be recorded
before attributing the executing binary to that upstream implementation.**

Source inspection also separates the smaller LsmasNative discrepancy. FFmpeg's
Matroska demuxer rescales CodecDelay to the 1 ms track time base: 6.5 ms rounds
to 7 ms, making the packet PTS `234 - 7 = 227` ms. The inspected LsmasNative
path computes the A/V gap from that PTS and adds the 312 initial-padding samples
at sample precision, yielding `227 * 48 + 312 = 11208`. FFmpeg's ordinary decode
timestamp adjustment instead rescales those skipped samples back to packet
ticks, adding 7 ms and returning to the reference's 234 ms frame origin.

Thus the 24-sample difference is a timestamp-precision/rounding-path discrepancy,
not evidence of corrupted Opus samples or the same missing-pre-skip condition
as FFmpegSource. It still fails this independently specified sample-accurate
timeline contract. Its ownership and compatibility implications must be decided
in shared-media work, rather than branding it a new GacUI bug or silently
changing the acceptance oracle to the observed result.

The original follow-up requested `exp` to record the loaded decoder versions, reproduce
the same factory-level output independently of either GUI, and establish the
shared sample-accurate alignment policy while retaining the raw container
evidence. That work is now integrated via `d0ad06f41`; its AAC offset, negative
delay, EOF and cache/read contracts remain upstream responsibilities. No
production decoder adjustment or oracle relaxation was made in the GacUI host.
