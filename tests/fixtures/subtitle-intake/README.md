# Matroska subtitle intake fixtures

These tiny containers contain authored subtitle packets, not captured media.
`embedded.ass` and `embedded.srt` are the independent literal content oracles.
The checked-in containers were produced with FFmpeg
`git-2022-08-12-f6a36c7cf`; regeneration need not be byte-identical across muxer
versions, but track order, packet content, timestamps, and codec-private headers
must remain equivalent. Run the following commands from the repository root.
Bound each generator process to 30 seconds; a timeout or nonzero exit is failure.

```powershell
$d = 'tests/fixtures/subtitle-intake'
ffmpeg -nostdin -hide_banner -loglevel error -y -i "$d/embedded.ass" -i "$d/embedded.srt" -map 0:s:0 -map 1:s:0 -c:s copy -metadata:s:s:0 language=jpn -metadata:s:s:0 'title=ASS review Ω' -metadata:s:s:1 language=eng -metadata:s:s:1 'title=UTF8 notes' -fflags +bitexact -f matroska "$d/multi-ass-utf8.mkv"
ffmpeg -nostdin -hide_banner -loglevel error -y -i "$d/embedded.ass" -map 0:s:0 -c:s copy -metadata:s:s:0 language=jpn -metadata:s:s:0 'title=ASS review Ω' -fflags +bitexact -f matroska "$d/single-ass.mks"
ffmpeg -nostdin -hide_banner -loglevel error -y -i "$d/embedded.srt" -map 0:s:0 -c:s copy -metadata:s:s:0 language=eng -metadata:s:s:0 'title=UTF8 notes' -fflags +bitexact -f matroska "$d/single-utf8.mks"
Copy-Item -LiteralPath "$d/single-utf8.mks" -Destination "$d/single-utf8.mkv"
Copy-Item -LiteralPath "$d/single-utf8.mks" -Destination "$d/single-utf8.mka"
ffmpeg -nostdin -hide_banner -loglevel error -y -f lavfi -i anullsrc=r=8000:cl=mono -t 0.1 -c:a pcm_s16le -fflags +bitexact -f matroska "$d/no-text.mka"
```

The `.mkv` and `.mka` single-UTF8 files are byte-identical extension aliases of
the `.mks` container, not different media streams. `no-text.mka` is a valid
audio-only container. `corrupt.mks` is deliberately plain text, not a valid or
truncated EBML file.

## Expected track and content contract

`multi-ass-utf8.mkv` contains track 1 `S_TEXT/ASS`, language `jpn`, name
`ASS review Ω`, followed by track 2 `S_TEXT/UTF8`, language `eng`, name
`UTF8 notes`. The libmatroska backend's ordered choice labels are:

1. `1 (S_TEXT/ASS jpn): ASS review Ω`
2. `2 (S_TEXT/UTF8 eng): UTF8 notes`

The corresponding single-track fixtures contain the same track content as
track 1 and require no selection. ASS codec-private data retains every source
script-info field, both complete style declarations and the `intake.key`
extradata entry with value `payload`. The first packet references extradata ID
0. All four ASS packet fields and Unicode text are literal in `embedded.ass`;
their exact start/end milliseconds are `(1230,3450)`, `(4560,6780)`,
`(7890,9010)`, `(10120,11340)`. There are no Comment packets.

All four UTF8 packet texts are literal in `embedded.srt`; their exact start/end
milliseconds are `(125,1875)`, `(2345,4567)`, `(6789,8901)`, `(10013,11237)`.
The source's first physical newline imports as ASS `\N`; braces remain literal.
UTF8 has no embedded styles or script-info seed, so importer defaults come from
the owned SRT catalog snapshot, unlike ASS codec-private data.

FFprobe inspection confirmed the authored packet data, timestamps and ASS
codec-private sections before these fixtures were frozen. These fixtures do
not claim `S_TEXT/SSA` coverage: FFmpeg's Matroska muxer emits `S_TEXT/ASS` for
the ASS/SSA family. No synthetic binary patching is used to invent that codec.

## Playable current-video fixture

`currentmulti-ass-utf8.mkv` adds a generated 64×48, 25 fps, 12-second FFV1
video stream to the two subtitle streams in `multi-ass-utf8.mkv`. Generate it
after the source container above, from the repository root, with the same
30-second process limit:

```powershell
$d = 'tests/fixtures/subtitle-intake'
ffmpeg -nostdin -hide_banner -loglevel error -y -f lavfi -i 'testsrc2=size=64x48:rate=25:duration=12' -i "$d/multi-ass-utf8.mkv" -map 0:v:0 -map 1:s:0 -map 1:s:1 -c:v ffv1 -level 3 -c:s copy -fflags +bitexact -f matroska "$d/currentmulti-ass-utf8.mkv"
```

There is no `-shortest` or output duration limit: all four events from each
subtitle stream must remain intact. The container has 300 video frames and
duration 12 seconds. Its Matroska track numbers are 1 for video, 2 for ASS,
and 3 for UTF8, so the subtitle-choice labels are:

1. `2 (S_TEXT/ASS jpn): ASS review Ω`
2. `3 (S_TEXT/UTF8 eng): UTF8 notes`

The complete ASS codec-private data, including both styles, script-info
fields and extradata, and all eight subtitle packet bytes, timestamps and
durations match `multi-ass-utf8.mkv`. This fixture provides an actual video
stream for the current-video import workflow; the original containers remain
subtitle-only fixtures.
