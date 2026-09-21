# GacUI Composited Skia Audio Experiment

## Scope

The first experiment reused the existing Skia + GL audio backend in a native
GacUI composition without replacing the main workspace's `AudioWindow`.
The later [main-panel increment](gacui-audio-panel.md) connects that path to
the configured panel in ON builds. Playback, providers,
FFT implementations, analysis/cache algorithms and the shared audio clock are
unchanged. Shared media defects belong on `exp`; this branch owns the GacUI
integration and behavior-preserving build boundaries.

`WITH_GACUI_SKIA_AUDIO` is an opt-in build option, off by default. It builds the
audio surface and its process smoke without enabling the wx host or the old wx
Skia widget option. The existing GL-enabled Skia package is reused. This is not
an attempt to revive the separately deferred Skia video visual tools.

## Reused backend and host boundary

`aegisub_audio_content` compiles the existing CPU analysis, worker, tile/payload,
frame-model and display-contract sources at their original paths.
`aegisub_skia_audio_backend` links that target and adds the original GPU presenter,
GL device and platform-font implementation. The wx host retains its
`SkiaAudioDisplay`/display-slot wrapper; neither host needs a second backend.

The experiment's path is:

```text
existing PCM provider
    -> existing ContentWorker / ContentAnalyzer
    -> immutable ContentTile and ContentUploadPayload
    -> existing Skia audio Presenter
    -> host-owned GL FBO / shared D3D11 texture
    -> GacUI parent Direct2D composition
```

Neither the shared backend nor core depends on GacUI or wx. The new
`CompositedAudioSurface` only retains a supplied `ContentFrame` and invokes the
existing presenter. It performs no provider reads, analysis or playback.
Coordinates are output-device pixels; the caller rebuilds the frame geometry
and spectrum band plan when viewport size or DPI changes. There is no implicit
layout rescaling or second spectrum/palette algorithm in the adapter.

`CompositedGlSurface` extracts the already accepted video host's hidden context,
interop texture and parent-composition ownership. Video keeps its existing
public API, OpenGL renderer, aspect ratio, overlays and opaque black bars.
Both clients use one presentation rule: no visible GL child, no independent
`SwapBuffers`, and no regular GPU readback. Diagnostic capture is explicitly
separate and reads the last completed output without causing another render.

## Resource and timing contracts

- Render only with the owning context current and the shared FBO locked.
  The backend submits its GL work before the host unlocks for Direct2D.
- Resize retires the old Skia presenter while its wrapped FBO still exists and
  interop ownership is held. Only then may the host unlock, delete the FBO and
  unregister its shared texture. The next render creates a fresh presenter;
  its metrics are per instance, not lifetime totals.
- If the context or interop ownership cannot be used safely during teardown,
  abandon client GPU resources instead of flushing against an unavailable or
  unlocked target. The terminal release callback is delivered at most once.
- Context activation, rendering, readback and teardown restore a previously
  current foreign context. The native owner may be destroyed before the
  adapter for teardown, but further Present/Clear/Capture calls then fail.
- Present only retains the model and invalidates drawing; the parent render
  performs GPU work. Repeated unchanged parent draws reuse the completed
  texture. Clear produces opaque black without submitting old audio content.
- A draw revision means a `DrawBitmap` submission, not successful parent
  Present, DWM display or physical scan-out.

This first experiment retains the video adapter's Windows/D2D 1.1 and
`WGL_NV_DX_interop2` requirements. It adds no CPU/WARP fallback or device-loss
recovery. Skia's existing GL capability policy also remains unchanged.

## Build and validation entry

From the repository root, in an already configured dedicated GacUI build with
wx disabled and a matching GL-enabled Skia dependency available:

```powershell
cmake -S . -B build-gacui -DWITH_GACUI_SKIA_AUDIO=ON -DVCPKG_MANIFEST_INSTALL=OFF
cmake --build build-gacui --config RelWithDebInfo --target gacui-skia-audio-smoke gacui-video-smoke --parallel 4
ctest --test-dir build-gacui -C RelWithDebInfo -R '^gacui_(skia_audio|video_default|video_compatibility)_smoke$' --output-on-failure --timeout 135
```

Preserve the existing toolchain and dependency configuration. Do not change a
shared install tree to enable Skia; use a separate install tree if another
package feature set is required. `WITH_SKIA_AUDIO_DISPLAY` remains the wx
widget option, not the switch for this GacUI experiment.

The new smoke generates deterministic PCM fixtures inside its run artifacts,
opens them through the existing PCM provider, waits for the original content
worker's immutable payloads, and checks independently known waveform extrema
and frequency bins. It then validates actual Skia FBO pixels and an independent
D2D target on the parent's device, including channel order, orientation,
opacity and unchanged surrounding pixels. Resize, empty/clear output, foreign
contexts and both native-owner destruction orders are separate checks.

The existing private-desktop supervisor gives the process a 120-second total
bound; CTest uses 135 seconds. No global input, desktop switch, audio output or
interactive clipboard is involved. This rendering experiment needs no new GUI
input framework. Subsequent menu/modal interaction scenarios use the pinned
GacUI native automation facilities.

Executed results and any intermediate failures are recorded in
[the progress tracker](gacui-probe-progress.md); compiling this target alone is
not acceptance evidence.

## Next integration boundary

The following [AudioSession content increment](gacui-audio-content.md) binds the
original `ContentWorker` inside the worker-owned source lifetime, joins it before
provider retirement, and marshals immutable payloads with source/request checks.
The subsequent [main-panel increment](gacui-audio-panel.md) now builds the
existing frame model from those payloads and the GacUI viewport, settings and
timing state. In ON builds it selects Skia for the configured main AudioWindow,
with Waveform/Spectrum switching and the original input control. Source changes
and revoked content requests retire old presenter content even when a recreated
worker reuses internal generations. No raw provider reaches paint/input callbacks.

Full interaction/settings parity remains open; the main-panel acceptance uses
the pinned framework's native automation only for the implemented controls.
Neither increment closes the recorded seek defects, native clipboard/IME,
physical A/V quality, unsupported device/session environments or the migration.
