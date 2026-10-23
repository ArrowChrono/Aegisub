# Main Audio Panel with the Existing Skia Backend

## Scope and selection

With `WITH_GACUI_SKIA_AUDIO=ON`, the configured main `AudioWindow` uses the
existing Skia audio presenter in the same parent-composited output path as the
video surface. This builds on the [surface experiment](gacui-skia-audio.md) and
[AudioSession content integration](gacui-audio-content.md), rather than a second
provider, FFT, cache or playback implementation.

The build option remains OFF by default. OFF builds retain the previous mono
Direct2D view. `AudioDisplayBackend::Legacy` explicitly selects that view for
comparison and its existing acceptance scenarios even in an ON build. It is not
an automatic fallback after a graphics failure. The two paths do not perform
parallel waveform analysis: the Skia panel requests session content, not the
older `RequestWaveform` summaries.

## Input and presentation ownership

`AudioWaveform` remains the input control in both paths. Its viewport, timing
range, drag preview/commit, capture cancellation and focus handling are shared.
In external-rendering mode it leaves its composition empty for the composited
surface instead of installing its own Direct2D element. A visual-change callback
observes that same state; there is no second mouse/keyboard implementation.

The pinned native IO driver calls window listeners directly. Like ordinary
Win32 input, GacUI releases capture before routing MouseUp, but this path has no
outer WM_LBUTTONUP. The adapter therefore defers an ambiguous null-owner capture
loss until the current dispatch finishes; a successful routed MouseUp revokes
it. Capture theft and CancelMode still cancel synchronously. Subsequent native
input cancels any pending loss before routing, and lifetime/serial checks keep a
queued cancellation from affecting a new drag or a destroyed control. The tests
retain exact draft/history assertions after the dispatch boundary, including a
late physical release that must not commit an already lost capture.

The existing Open/provider/track controls, volume, Play applied line, Play
selection, Stop, zoom/pan and Fit line behavior remain. The Skia path adds a
Waveform/Spectrum button bound to the existing `Audio/Spectrum` option. Switching
mode cancels an active timing drag, not the audio source or player. Dragging
stages the same timing draft as before; Apply is still a separate history action.

`AudioSkiaView` maps the input state and AudioSession's immutable payloads to
the original `ContentFrame`, including timeline, selection styles, boundary
markers and playback cursor. It does not access the provider. There is no visible
GL child, independent swap or normal-path GPU readback. Diagnostic capture reads
the completed shared output and is not the presentation path.

The common GL target depends on core/runtime graphics facilities, not the higher
level host. Video explicitly links its host; the opt-in host can therefore link
the audio surface without a static-library dependency cycle. The feature macro
is public only on the GacUI host, so consumers agree on conditional class layout.
It is not a core or CPU-content feature.

## Coordinates and rendering transactions

The parent render target supplies actual device-pixel width/height and DPI.
Dimensions use the two independently truncated physical edges, matching the
already accepted video composition rather than assuming rounded logical width
times scale. The preparation hook runs before context activation, FBO resize and
interop locking. It prepares a lightweight frame from retained immutable data;
session requests/cancellation and error delivery are coalesced onto the existing
lifetime-aware main queue outside the rendering transaction.

The input viewport starts at an arbitrary integer millisecond. Content origin,
leading partial column, markers and cursor preserve that exact origin instead
of rounding it to the old wx integer logical-pixel scroll coordinate. A changed
target geometry or spectrum height must request a matching band plan/payload;
old-sized content is not passed off as a valid resized frame.

The original timeline renderer is used. No noninteractive imitation scrollbar
is drawn: this increment retains the existing panel's pan/zoom controls and
wheel behavior rather than pretending to implement all wx audio chrome. The
later [AUDIO-04 input route](gacui-waveform.md#shift-wheel-amplitude-audio-04)
connects Shift-vertical wheel to the existing amplitude/volume-link owner for
both Legacy and Skia displays; it does not add another rendering or gain owner.

Cursor-only updates retain the frame's static revision and use the original
Presenter's retained-layer path. Content, settings, ranges, layout or focus
changes invalidate that revision; ordinary clock ticks do not rebuild the
waveform/spectrum, timeline or marker layers. A healthy retained-cache miss uses
the normal full draw, not a graphics-failure fallback. Existing explicit
`CompositedAudioSurface::Present` callers still mean full content replacement.

## GPU cache identities and teardown

Session source generation is independent from ContentWorker's internal generation.
A new source can reuse internal tile keys. In addition, Cancel/Open may recreate
the worker while retaining the same accepted source after failed/cancelled open.
Therefore both source changes and revoked content requests invalidate the old
presenter cache; ordinary viewport requests retain reusable uploads.

`ResetContent` only schedules retirement. The next render releases the old
presenter while GL owns the shared FBO, before rendering the replacement frame.
Normal resize likewise retires wrappers before deleting the target; unsafe
context/interop teardown abandons them. No resource release is flushed against
an unlocked interop target. The drawing adapter is destroyed before its input
composition/native window; queued work is guarded by its lifetime.

A native-owner/device failure detected synchronously during invalidation enters
the same terminal view state as a failure during rendering: cancel analysis,
retain the first visible display error, and stop touching the failed surface.
The low-level surface still throws on explicit invalid-owner operations; the
view does not turn graphics failure into an automatic fallback or retry loop.

## Shared palette boundary

`AudioColorPalette` contains the existing configured HSL palette construction
and quantized lookup, without wx types. The old `AudioColorScheme` is a thin wx
adapter over that same implementation, retaining its RGB map/get behavior.
This is a behavior-preserving extraction, not a replacement color algorithm.

## Validation and remaining gates

The dedicated `gacui_skia_audio_window_smoke` exercises the actual panel and
session, including real PCM, immutable content and shared GL/D2D pixels. Owned
native interaction delegates to pinned GacUI automation in the existing private
desktop supervisor; it must not use global input, switch desktops or play audible
fixtures. The previous waveform smoke explicitly selects Legacy, preserving its
original assertions instead of deleting them when the configured renderer changes.

In an existing dedicated GacUI build with the matching GL-enabled Skia package,
run from the repository root without changing its toolchain or dependency tree:

```powershell
cmake -S . -B build-gacui -DWITH_GACUI_SKIA_AUDIO=ON -DVCPKG_MANIFEST_INSTALL=OFF
cmake --build build-gacui --config RelWithDebInfo --target AegisubGac gacui-skia-audio-window-smoke gacui-waveform-smoke gacui-playback-smoke --parallel 4
ctest --test-dir build-gacui -C RelWithDebInfo -R '^gacui_(skia_audio_window|waveform|playback)_smoke$' --output-on-failure --timeout 135
```

Executed targets, results, fixture corrections and evidence limits belong in
the [progress tracker](gacui-probe-progress.md). Compilation alone is not panel
acceptance. Offscreen output is not proof of physical scan-out or perceptual A/V
synchronization. Shared-media bugs remain assigned to `exp`.

This increment does not close the known seek defects, native clipboard/IME,
other GPUs/RDP/VMs, device recovery, complete audio-tool/shortcut/settings parity,
non-Windows support or the wider migration. The existing interop capability
requirements and explicit rendering-failure policy remain in force.
