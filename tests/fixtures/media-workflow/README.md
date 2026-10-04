# Lossless media-workflow fixtures

These synthetic Matroska files contain the video and audio used by the
same-file GacUI workflow smoke. They contain no captured or third-party media.
The test consumes the committed files; FFmpeg and Python are regeneration tools,
not build or test runtime dependencies.

## Contract

`primary.mkv` and `replacement.mkv` contain exactly two streams, starting at zero:

- FFV1 level 3, `bgr0`, 320 x 180, 25 fps, 50 intra frames, 2 seconds.
- FLAC, signed 16-bit mono, 48000 Hz, exactly 96000 samples, 2 seconds.
- Video frame `n` has timestamp `40 * n` ms, for `0 <= n < 50`.

Every pixel in video frame `n` has the following RGB value:

| File | RGB |
| --- | --- |
| `primary.mkv` | `(20 + 3*n, 40 + 2*n, 80 + n)` |
| `replacement.mkv` | `(220 - 2*n, 160 - n, 30 + 2*n)` |

The primary PCM sample at index `i` is `((i % 257) - 128) * 128`.
The replacement sample is its negation, for `0 <= i < 96000`.
The period is deliberately not a divisor of the 1920 samples per video frame.
For example, 400 ms is frame 10 and sample 19200.

There is no encoder priming, lossy noise substitution, audio offset, resampling
or channel downmix in this contract. The uniform frame colors leave tests free
to place a subtitle shape in a separate region and compare both the unchanged
background and the independently known overlay. Keep source identity and frame
identity assertions in addition to pixel checks.

## Regeneration and validation

Run from the repository root with Python 3.9+ and FFmpeg/FFprobe on PATH:

```powershell
python tests/fixtures/media-workflow/generate.py
```

The optional `--ffmpeg` and `--ffprobe` arguments select executables. Intermediate
raw video, WAV, and decoded output live in a temporary directory beneath
`build-dir/artifacts/gacui-media-workflow/fixtures` and are removed afterwards.
The persistent `validation.json` there records tool versions, stream metadata,
file sizes, hashes, and validation counts. Every subprocess has a 30-second
timeout and must exit successfully.

Validation independently decodes all 50 frames and checks every BGRA byte
(including alpha 255) against the color formulas. It also verifies all frame
timestamps and compares all 96000 decoded signed PCM samples with their formula.
Expected values are not derived from another decoded frame or PCM reference.

The committed files were generated with FFmpeg `git-2022-08-12-f6a36c7cf`.
Different encoder/muxer versions may change the container bytes; the decoded
contract above must remain exact.

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| `primary.mkv` | 69055 | `9ccc2dfc14380ffbe3531aa8766f83dd37e8f18f662023e42978dd5cbcf2a52f` |
| `replacement.mkv` | 64923 | `d239593cb6628b732b26fe12c6e9b030c504050bd8b3dddab6f9495e00ff66bf` |

## Real multi-track selection

`multitrack.mkv` losslessly remuxes both contracts into one container. Stream
indices deliberately differ from each media type's choice-list ordinal:

| Global stream index | Choice ordinal | Type | Title | Contract |
| ---: | ---: | --- | --- | --- |
| 0 | 0 | video | Primary video | primary RGB |
| 1 | 0 | audio | Primary audio | primary PCM |
| 2 | 1 | video | Replacement video | replacement RGB |
| 3 | 1 | audio | Replacement audio | replacement PCM |

Both pairs retain the exact zero-based two-second timeline. The generator
independently validates both video tracks' complete frames/timestamps and both
audio tracks' complete PCM against their formulas. The workflow smoke selects
tracks through the real owned GacUI modal dialog, not an injected choice sink.

To regenerate only this container without replacing the two original fixtures:

```powershell
python tests/fixtures/media-workflow/generate.py --multitrack-only
```

Multi-track container: 133480 bytes, SHA-256
`e60e5c3bb5b5637bf2e91bb3564a0ca695011fe401b92d2c79b8d6f398dd281d`.
