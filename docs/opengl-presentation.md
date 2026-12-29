# Windows OpenGL presentation

By default VideoDisplay and SkiaAudioDisplay retain their existing OpenGL rendering. On Windows, selecting `libplacebo` uses the [native D3D11 video window](video-renderer-d3d11.md) by default. This window draws tools and captures frames on D3D11 without activating a video GL context. It reports video presentation backend 2. For OpenGL video and audio on Windows, a supported context copies the completed default back buffer into a D3D11 texture through WGL_NV_DX_interop2 and presents a two-buffer DXGI flip-discard swap chain for the same canvas HWND. The transfer stays on the GPU. It does not modify driver profiles.

This is a compatibility mitigation for a measured native WGL presentation interaction with Windows DWM. The affected trace used Composed_Copy_GPU_GDI and showed DWM spending substantial CPU time in OpenDxBltEvent's NtQueryDirectoryObject fallback. Changing the NVIDIA application's presentation method improved playback and desktop responsiveness. Source inspection did not identify invalid window flags, a forced software pixel format, the reason the DWM event was unavailable, or an Aegisub commit that introduced the defect. The change must not be described as proof of a particular vendor's bug.

The presenter selects a hardware D3D11 adapter compatible with the current OpenGL context, restores framebuffer bindings, read-buffer selection, scissor and framebuffer-sRGB state, and resizes to physical client dimensions. Resources are unregistered before deletion and released while their owning OpenGL context is current. Video uses sync interval 1; audio uses the existing AEGISUB_SKIA_AUDIO_SWAP_INTERVAL setting (0 by default, clamped to 0–4). Unsupported contexts or initialization/presentation errors retain the native SwapBuffers path. An exceptional driver failure that prevents interop unlock/unregistration may retain references rather than free a still-registered resource.

Set AEGISUB_ENABLE_DXGI_PRESENTATION=0 before starting the process to use WGL SwapBuffers for GL surfaces. This setting does not affect native D3D11 video. The default is enabled on supported Windows contexts; other platforms retain their existing path. Performance traces record video_display.presentation_backend and audio_display.presentation_backend (0 = WGL SwapBuffers, 1 = GL through DXGI, 2 = native D3D11 video), including runtime fallback. Audio tile diagnostics read GL_BACK with DXGI and GL_FRONT with native presentation.

## Skia audio scroll latency

With sync interval 0, the audio canvas checks a D3D11 event after the previous copy from the shared texture. If the copy is pending, it leaves the dirty layers intact and arms the existing one-shot presentation timer. New input can request a repaint sooner. This keeps the UI thread out of a potentially long `wglDXLockObjectsNV` call and lets the next paint use the latest viewport. The last input also gets a retry when scrolling stops. Timer resolution affects retry latency.

In an audio trace, `audio_display.check_copy` measures this check before painting. Its `detail_a` is 1 for a deferred repaint and 0 when continuing, and `detail_b` is the requested scroll position. Deferred attempts have no swap or frame snapshot. Count them separately and measure the time from scroll to the next successful swap as well as completed paints. The latter alone can hide a delayed retry.

To compare the two paths, run `tests/gui-automation/skia-audio-uia.cs` with `AEGISUB_PERF_TRACE=audio`, `AEGISUB_ENABLE_SKIA_AUDIO_DISPLAY=1` and `AEGISUB_SKIA_AUDIO_SWAP_INTERVAL=0`. Run `audio-spectrum-scroll` and `audio-waveform-scroll` with the matching `--audio-view`, the same long audio file and separate artifact directories. Repeat with `AEGISUB_ENABLE_DXGI_PRESENTATION` set to 1 and 0. Check the recorded backend and swap results, and measure input spacing from the trace because the requested delay can differ from the delivered interval.

After shutdown, the driver validates each standalone Skia scroll run with audio tracing enabled. It requires an `audio_display.scroll` event matching `--scroll-delta` and a subsequent change in `viewport_first_column` between successfully presented frames of the selected view. Missing trace data, unmatched input and a stationary viewport produce separate errors. The app delivers background wheel messages to their addressed window regardless of the pointer (`src/utils.cpp`), and the driver keeps the pointer over the Aegisub window while sending them.

On a 60 Hz AMD Radeon Windows host, a 24.158 ms spectrum paint spent 21.451 ms locking the texture and 0.276 ms in DXGI `Present`. The previous copy spanned 29.841 ms on the GPU timeline, which can include waiting for a writable back buffer. Checking the previous copy addresses this lock delay. The current frame can still wait in `wglDXUnlockObjectsNV` when handing the texture back to D3D.

### Tracing a slow unlock

Record the audio frame ID, UI thread ID and QPC timestamps around unlock and `Present`. Collect DxgKrnl, DXGI, DWM, context switches and ready-thread events in the same run. Match the GL submission by device, context and queue sequence. A preempted packet can have several DMA submissions. Calibrate GL timestamps against QPC on the rendering adapter and check the clock mapping before comparing these events. A DMA start records submission to hardware. The first GL timestamp can occur much later.

In nine instrumented Radeon runs at 60 Hz, 17 of 5,352 active frames spent over 8 ms in unlock. In one 8.343 ms call, the shared texture's residency request waited 7.632 ms for the paging worker. In the longest call (15.276 ms), the driver queued GL work after 0.109 ms and the first DMA submission followed at 0.261 ms. The packet was preempted twice and the first GL timestamp arrived after 14.628 ms. Other processes had outstanding packets on the same graphics engine. These observations do not identify an application synchronization change that would prevent either wait. The earlier 30.503 and 39.072 ms unlocks had no simultaneous scheduler trace and did not recur in these runs.

Check the return status and present count separately from display timing. All 5,352 calls returned `S_OK` with consecutive counts. PresentMon classified 71 as dropped, including 19 whose counts also appeared in DXGI refresh statistics. Treat display times as estimates. Verify the final requested column after input stops, including runs that defer the last paint.

## Repeatable validation

From the repository root, using the existing configured build directory:

```powershell
cmake --build build-dir --config RelWithDebInfo --target Aegisub video-presenter-d3d11-smoke skia-audio-display-smoke test-aegisub --parallel
build-dir/RelWithDebInfo/video-presenter-d3d11-smoke.exe dxgi build-dir/artifacts/presenter-dxgi
build-dir/RelWithDebInfo/video-presenter-d3d11-smoke.exe dxgi-immediate build-dir/artifacts/presenter-dxgi-immediate
build-dir/RelWithDebInfo/video-presenter-d3d11-smoke.exe native build-dir/artifacts/presenter-native
pwsh -File tests/smoke/opengl_presenter_d3d11_occlusion.ps1 -PresenterExe build-dir/RelWithDebInfo/video-presenter-d3d11-smoke.exe -Artifacts build-dir/artifacts/presenter-occlusion
pwsh -File tools/video-presentation-probe.ps1 -Executable build-dir/RelWithDebInfo/Aegisub.exe -Artifacts build-dir/artifacts/playback-dxgi -Ffmpeg <ffmpeg-executable> -Presentation Dxgi -WithAudio
```

Use a new empty artifacts directory. The presenter smoke has a 25-second internal deadline and checks displayed colors, orientation, animated content, resize, hide/show, context recreation and GL state. The `dxgi-immediate` mode submits bursts with sync interval 0 and checks that the copy completes before reusing the texture.

Keep the canvas visible on the interactive desktop. The smoke checks that all six sample points hit the canvas immediately before and after copying the desktop. A covered point fails the run with its name, screen coordinates and the covering window's handle and process ID. The cycle/frame PPM is saved before reporting either occlusion or a color or frame stamp mismatch. The frame 48 hide and show each check canvas visibility and synchronize with desktop composition. On a color or stamp mismatch, native mode logs all six `GL_FRONT` samples. All modes save a second `-after-flush.ppm` after `DwmFlush` for diagnosis. The original mismatch always fails the run. A matching front buffer and differing desktop pixels can indicate a composition or capture issue, including an overlay that passes mouse hits through to the canvas.

The occlusion script runs the native smoke six times. A small white window covers one sample per run across the four quadrants, white overlay and frame stamp. Each run must report the covered point and retain its failure image, even when the covering color matches.

The GUI probe has a 45-second fixture preparation timeout and a 40-second GUI deadline, creates an isolated profile, and exercises attached playback, pause, detached playback/resize, reattach and playback with subtitles. It declines the missing-cache keyframe prompt in its own LsmasNative session and closes only its own test process. Keep the interactive desktop visible. The probe raises its playback windows and places the detached window at the right edge of the primary screen. Inspect the two playing and three paused screenshots alongside the backend and frame counts. The probe sets `AEGISUB_LIBPLACEBO_BACKEND=opengl` in the application process so `-Presentation Dxgi` and `-Presentation Native` compare the two GL presenters. Use a build with `WITH_SKIA_AUDIO_DISPLAY=ON` for `-WithAudio`, which checks the audio presenter separately. Optional -SourceVideo and -StartSeconds remux an eight-second excerpt into the artifacts directory without modifying the source media.

The GUI probe selects the visible video GL canvas sharing the playback toolbar's parent. It checks a 5 × 5 grid of screen points immediately before and after copying the desktop. Each pause also requests the current pre-swap viewport from the GUI host and compares RGB values at those same points after desktop composition. See `captures.json` for per-stage evidence, `host/viewport-*.json` and PNGs for readback and swap results, and `result.json` for the combined outcome. Visual failures return a nonzero exit code even if the backend and audio checks pass.

- `invalid_capture` means the samples cannot establish visibility or a valid comparison. Occlusion reports the hit coordinates, window and process. No desktop PNG is saved for an obstructed capture.
- `black_render` means the generated color fixture sampled black before swap. `swap_failed` records a current readback that did not swap.
- `black_desktop` identifies black playback samples for the generated fixture. `desktop_mismatch` means the visible paused desktop samples differ from the pre-swap image. A successful swap alone cannot establish what reached the monitor. Custom excerpts may contain black frames, so only the paired comparison checks their pixels.

These tests establish candidate rendering and lifecycle behavior on the tested hardware. They do not replace a same-project comparison on an affected system or a fresh DWM trace proving disappearance of the original event-lookup hotspot. A short synthetic native test may work even when the original project stutters.
