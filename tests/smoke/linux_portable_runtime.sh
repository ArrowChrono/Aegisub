#!/usr/bin/env bash
# Run as an unprivileged user in the runtime image with only the release and clip mounted.
set -euo pipefail
export LANG=C.UTF-8 LC_ALL=C.UTF-8 LIBGL_ALWAYS_SOFTWARE=1
unset LD_LIBRARY_PATH AEGISUB_DATA_DIR
release=$(realpath "$1")
clip=$(realpath "$2")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export HOME="$work/profile"
mkdir "$HOME" "$work/portable build"
cd "$release"
archives=(*.tar.xz)
test "${#archives[@]}" = 1
sha256sum -c "${archives[0]}.sha256"
tar -xJf "${archives[0]}" -C "$work/portable build"
cd "$work/portable build/${archives[0]%.tar.xz}"
sha256sum --quiet -c SHA256SUMS
app=$PWD/aegisub
for binary in bin/aegisub bin/runtimes/lib{ass,placebo,lsmasnative}.so; do
    ldd -r "$binary" > "$work/deps"
    if grep -E 'not found|undefined symbol' "$work/deps"; then exit 1; fi
done
cd "$HOME"
cat >sample.ass <<'ASS'
[Script Info]
ScriptType: v4.00+
[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,DejaVu Sans,20,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1
[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,Hello
ASS
timeout 20 "$app" fontcollector collect sample.ass --zip 字体.zip --strict --json >result.json
unzip -t 字体.zip DejaVuSans.ttf
# General purpose bit 11 in the first local file header marks UTF-8 names.
flags=$(od -An -tu2 -j6 -N2 字体.zip)
(( flags & 0x0800 ))
cp "$clip" clip.mp4
timeout 30 "$app" headless probe playback --probe-video "$PWD/clip.mp4" --probe-audio "$PWD/clip.mp4" \
    --probe-video-provider LsmasNative --probe-audio-provider LsmasNative --probe-duration-ms 1500 \
    --probe-seek-after-ms 380 --probe-seek-target-offset-ms 720 --probe-trace-dir "$PWD/trace" >playback.log
grep -x 'result=PASS' playback.log
grep -x 'performed_seeks=1' playback.log
grep -x 'actual.video_provider=LsmasNative' playback.log
grep -x 'actual.audio_provider_factory=LsmasNative' playback.log
grep -E '^summary\.frame\.delivered\.total=[1-9][0-9]*$' playback.log
# Use a fresh profile for the first-run language dialog.
export HOME="$work/gui"
mkdir "$HOME"
timeout 40 xvfb-run -a bash -ec '
    "$1" & pid=$!
    trap "kill $pid 2>/dev/null || true" EXIT
    first=$(xdotool search --sync --onlyvisible --all --pid "$pid" --name "Language|Untitled.*Aegisub" | head -1)
    if [[ $(xdotool getwindowname "$first") == *Language* ]]; then
        xdotool windowfocus --sync "$first" key Return
    fi
    main=$(xdotool search --sync --onlyvisible --all --pid "$pid" --name "Untitled.*Aegisub" | head -1)
    xdotool getwindowname "$main" | grep -E "Untitled.*Aegisub"
    grep -Fq "${1%/*}/bin/runtimes/libass.so" /proc/$pid/maps
    kill -0 "$pid"
' bash "$app"
