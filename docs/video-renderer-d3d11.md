# libplacebo D3D11 video rendering

## Choosing a backend

The default video renderer is `opengl`. Builds with `WITH_LIBPLACEBO` also offer `libplacebo`.

| Setting | Windows | Other platforms |
|---|---|---|
| `opengl` | OpenGL with the existing [DXGI presenter](opengl-presentation.md) where supported | OpenGL |
| `libplacebo` | D3D11, Direct2D subtitles and tools, native DXGI presentation | libplacebo OpenGL |

To diagnose a Windows driver problem, set `AEGISUB_LIBPLACEBO_BACKEND=opengl` before launching Aegisub. Unset it and restart to restore D3D11. The override only affects libplacebo and never changes the saved preference. The old native window and subtitle switches have been removed. `AEGISUB_ENABLE_DXGI_PRESENTATION` still controls the GL presenter and has no effect on native D3D11 video.

At startup, Aegisub migrates `libplacebo-d3d11`, `placebo-d3d11`, `libplacebo-dx11`, `d3d11`, `placebo`, `placebo-gl` and `libplacebo-gl` to `libplacebo`. These aliases all follow the platform selection above.

## Devices and recovery

The application loads libplacebo at runtime. On Windows, each backend checks its own device creation, destruction and texture wrapping entry points. The native path requires neither a current GL context nor WGL interop.

The renderer requests BGRA support and lets libplacebo attempt a hardware device first. If hardware creation fails, libplacebo may use WARP. Software rasterization uses the same D3D11 presentation and capture code and leaves the video decoder unchanged.

On device loss, the window releases the swap chain and renderer and requests the current frame again. An offscreen capture retries the same packet on a new device. Attached and detached windows and captures share one retry per video. Repeated loss, missing runtime support or initialization failure switches that video to plain OpenGL and renegotiates BGRA. Opening another video or explicitly changing the backend resets recovery state. Automatic recovery never selects libplacebo OpenGL.

Windows x64 builds need a runtime with the D3D11 pass alignment fix. On the MSVC ABI with assertions disabled, an over-aligned workgroup buffer can cause an access violation in `pl_d3d11_pass_create`. The [Windows runtime build](https://github.com/MIRIMIRIM/build-libplacebo) carries a temporary workaround that preserves the 16-byte constant buffer size using explicit padding. Verify the packaged DLL separately from the application build.

## Drawing and presentation

- `VideoWindowHost` derives from `wxWindow` on Windows. It retains the Win32 class name `wxGLCanvas` and private DC for input, automation and late GL fallback. Only the GL path sets a pixel format and creates a WGL context. Other platforms retain the wx GL canvas.
- `IVideoRenderer` owns frame and subtitle uploads. On the UI thread, `VideoPresentation` borrows a window handle, a tool drawing callback and an RGB buffer. Drawing and presentation are separate calls. Frame captures use an independent offscreen renderer and return top-down RGB with optional subtitles and no tools. Viewport captures read back after tools and before presentation.
- The scene caches clean SDR video and a BGRA subtitle bitmap on the same device. Changes to the source, canvas or viewport redraw the video. Subtitle changes restore the clean cache first. Invalid frames release the source cache and subtitles while retaining the canvas target.
- **Stabilize view** copies the paused composite into a reusable Direct2D bitmap and projects it onto the cleared target before drawing editing handles. The clean video cache and frame exports stay in source coordinates. On an occluded desktop the GUI test host can record an `unswapped_image` for pixel diagnostics. It still reports the failed swap.
- Subtitles use the same source geometry adjustments and upload decisions as GL. Premultiplied alpha uses source-over composition. `OpaqueReplace` ignores input alpha. Dirty rectangles copy from the full bitmap and overlapping regions composite once. Showing a hidden layer, changing continuity generation or forcing a refresh triggers a full upload.
- All ten tools use `VideoOverlayDrawContext`. Interaction snapshots store geometry and style. The Z rotation guide follows the current pointer. Label hits use the bounds drawn by the active text backend. Until a new generation paints, current guide endpoints and bodies remain interactive and stale labels are ignored.
- Crosshair strokes sample one immutable background, so the intersection inverts once. Opaque black bars keep the crosshair visible outside the video. The XY rotation grid clips at the near plane before projection. Gradient stops spaced by depth approximate perspective-correct opacity. Overscan masks and measurement guides use the same drawing interface.
- The presenter borrows the HWND and copies the completed image into a two-buffer flip-discard swap chain. It releases back-buffer references before resizing.

## Verification

Use an application-local DLL under `build-dir/RelWithDebInfo/runtimes` that matches the headers used to compile the application.

```powershell
cmake --preset release-x64
cmake --build build-dir --config RelWithDebInfo --target Aegisub placebo-d3d11-smoke placebo-legacy-state-smoke placebo-runtime-smoke test-aegisub --parallel 8 -- /p:CL_MPCount=1
build-dir/RelWithDebInfo/placebo-runtime-smoke.exe
build-dir/RelWithDebInfo/placebo-d3d11-smoke.exe --native-window
build-dir/RelWithDebInfo/placebo-legacy-state-smoke.exe
```

The native smoke executable has no direct OpenGL dependency. Omit `--native-window` for hidden-window and offscreen checks only. Both backends run the same YUV420P, NV12 and P010 checks for color, stride, cropping, rotation and flipping.

### Windows routing checks

With the patched API 360 runtime, the default libplacebo route and the migrated setting both presented through native DXGI without activating a video GL context. Plain OpenGL and the explicit libplacebo OpenGL override used the existing GL-to-DXGI presenter. The migrated configuration saved `libplacebo`. All ten tools stayed native. Raw frames, subtitled frames and tool-free viewports matched the previous native output pixel for pixel for SDR, HDR10 and HLG.

An isolated build forced WARP and presented through native DXGI. Injecting one device removal rebuilt the device. A second removal switched to plain OpenGL. These checks did not measure WARP playback performance or require physically removing a GPU.

The separate Windows runtime regression test rendered a scaled image through WARP on libplacebo 7.387.0. The unpatched DLL raised an access violation and the patched DLL passed twice. Retire the workaround when an upstream release passes this test without the patch. Keep the test in the Windows build.

## Historical measurements

In these measurements “bridge” means the retired D3D11-to-GL texture path. The ordinary GL-to-DXGI presenter remains supported. Times are CPU P50/P95 in milliseconds, including driver waits. They do not measure GPU execution or input-to-photon latency.

### Phase two baseline and synchronization

At `8fff7f6dd`, the Windows x64 RelWithDebInfo build used AMD Radeon Graphics driver 32.0.21030.2001, 125% desktop scaling, a 480×270 physical canvas and the same monitor and DXGI presenter. The test DLL was v7.360.1-dirty, API 360. FFmpeg generated 10-second 24 fps H.264 YUV420P clips with testsrc2. LsmasNative supplied BGRA8 to plain GL and native planes to both libplacebo implementations. Audio was off. libass drew centered and moving lines.

Each isolated run used 42 paused repaints and 50 drag steps from (960,540) to (960,740) on the same frame. Sampling started 700 ms into playback and lasted five seconds. The first run measured `video_display.render`. Presentation counts use `display_present` and gaps between consecutive frame numbers exclude missing frames at either end. Memory columns give final private memory and peak estimated renderer texture memory in MiB.

| Input | Backend | Playback | Paused | Drag | Presented / gaps | Private / textures |
|---|---|---|---|---|---|---|
| 1080p | Plain GL | 17.58/56.83 | 4.74/14.42 | 9.53/44.99 | 110 / 10 | 462 / 32.0 |
| 1080p | libplacebo GL | 16.52/36.02 | 9.06/49.53 | 7.05/47.23 | 120 / 1 | 446 / 19.5 |
| 1080p | D3D11 | 22.57/129.81 | 4.58/17.23 | 11.36/75.59 | 88 / 30 | 523 / 19.5 |
| 4K | Plain GL | — | 9.95/28.52 | 22.83/58.51 | 0 / — | 905 / 128.0 |
| 4K | libplacebo GL | 88.71/225.20 | 21.01/47.24 | 45.20/91.51 | 40 / 74 | 1127 / 76.4 |
| 4K | D3D11 | 41.58/73.25 | 6.53/23.84 | 21.97/33.69 | 100 / 20 | 1378 / 76.4 |

Plain GL at 4K issued 120 and 121 requests in two runs and recorded 88 and 100 worker drops. Both first presented frame 137 after playback stopped, leaving no playback samples in the window (task `tztc`). Both libplacebo implementations reused the cache on paused repaints and most drags.

Isolated timers covered upload, drawing and interop. Presentation uses `video_display.swap`. Drawing includes bridge synchronization, so the percentiles cannot be added.

| Input and backend | Upload | Draw | Lock | Finish | Unlock | Present |
|---|---|---|---|---|---|---|
| 1080p Plain GL | 0.52/0.70 | 0.04/0.05 | — | — | — | 14.59/52.31 |
| 1080p libplacebo GL | 0.31/0.50 | 0.24/0.31 | — | — | — | 13.31/32.32 |
| 1080p D3D11 | 0.25/0.43 | 13.95/78.77 | 9.00/55.74 | 1.92/37.66 | 0.01/0.03 | 1.17/42.20 |
| 4K libplacebo GL | 1.96/2.93 | 0.17/0.25 | — | — | — | 78.17/215.88 |
| 4K D3D11 | 0.92/1.33 | 31.90/62.85 | 20.82/33.17 | 9.94/31.14 | 0.02/0.03 | 2.01/16.74 |

Skipping `glFinish()` in an isolated build retained lock and unlock. The table gives playback P95 over three runs, reversing the order in the last two. Load varied too much to rank backends or extrapolate to other drivers.

| Input | With finish | Without finish |
|---|---|---|
| 1080p | 129.81, 44.35, 45.44 | 222.85, 43.86, 44.01 |
| 4K | 73.25, 75.42, 76.81 | 490.05, 416.75, 75.94 |

In a 60-second 1080p run with a mid-run resize, keeping and skipping finish presented 1440 and 1438 frames with 3 and 5 gaps. Playback took 24.16/43.71 and 23.86/45.66 ms. Unlock P95 rose from 0.04 to 18.80 ms without finish. Both versions passed 1280 color marker checks and 19 resizes with readback every 64 frames. The skipped version did not meet the tail latency goal, so full fault injection was not repeated.

### Plain OpenGL playback under load

In a subsequent Windows x64 RelWithDebInfo check for `tztc`, the phase two 4K setup with an x264 ultrafast clip and production tracing recorded 107 worker drops and 9 presentations for 120 requests. Forward clock ticks had invalidated every earlier request, including work already rendering. They now replace only queued work. A completed frame can advance the display without moving the clock target. Seeks still invalidate earlier work.

With the same warmup and window, two fixed runs presented 117 and 120 distinct frames in increasing order for 118 and 120 requests. Neither recorded a worker render drop. Restricting the application to one logical processor raised worker render time to 52.87/60.11 ms and still presented 72 frames. In a separate slider test, the first `display_present` after each seek showed the requested frame (34 to 151, then 180 to 27). Neither segment presented a packet from the previous request version.

A separate measurement called the staged LsmasNative DLL on 120 sequential frames after ten warmup frames, reusing the output buffer. BGRA layout queries took 0.01/0.01 ms and filling the buffer took 60.17/63.86 ms. Native packed output including the query took 2.50/7.00 ms. These calls include decoding and memory traffic. They do not isolate color conversion or measure the renderer's native frame acquisition path.

### Shared frame preparation

Against each backend's own baseline, eight frame-zero subtitled viewport comparisons were byte-identical for 960×540 SDR, PQ, HLG and HDR10 with static metadata. Peak primary texture estimates remained 2,073,600 bytes, excluding driver caches. Three simulated GL mapping failures during Dolby Vision metadata processing each unmapped exactly once. An empty repaint did not increase texture estimates and the next upload passed. The test replaced mapping, unmapping and luminance callbacks and injected `std::bad_alloc`. No real Dolby Vision sample or second GPU was tested.

### Phase three subtitle and window comparisons

Switching only subtitle composition produced identical RGB in 11 comparisons covering raw, subtitled and viewport captures of SDR, HDR10 and HLG and two SDR drag views. Primary and secondary texture estimates changed from 2,073,600 and 4,194,304 bytes to 4,665,600 and 0 bytes.

The phase three build still checked WGL at startup and could leave native mode for unsupported tools. An injected repaint during source format renegotiation verified that an empty viewport or missing frame delayed presentation until the native renderer was ready. Staging readback cleared shared flags on the 480×270 target to comply with [D3D11 CPU access rules](https://learn.microsoft.com/windows/win32/api/d3d11/ne-d3d11-d3d11_cpu_access_flag).

A standalone window crossed two monitors, hid and resumed, resized between 320×180 and 480×270, repainted from cache and closed. For 24 pointer updates per size, time through return from `Present(1, 0)` was 18.84/31.57 and 19.78/34.60 ms. Paired application runs used the same 1080p setup as phase two. Each included 52 drag and 42 paused samples. Trace backend 1 was the bridge and 2 was native.

| Order and path | Drag | Paused | Playback | Playback samples |
|---|---:|---:|---:|---:|
| A Bridge | 13.74/40.82 | 8.70/22.85 | 20.04/38.09 | 119 |
| A Native | 2.99/20.97 | 1.19/20.25 | 4.24/6.96 | 120 |
| B Native | 2.58/4.13 | 0.72/1.38 | 3.87/5.50 | 120 |
| B Bridge | 12.94/29.61 | 9.74/16.19 | 21.07/41.72 | 120 |

Nine raw, subtitled and tool-free viewport comparisons matched exactly. Before and after an SDR drag, 659 and 685 tool pixels differed by more than four channel levels, with mean absolute differences of 0.0430 and 0.0436. Playback stayed native across detach and reattach for 102 new frames. Injected occlusion triggered a visibility test followed by ten native presents. The old crosshair fallback produced nine bridge presents. Injected removal switched to GL once and renegotiated BGRA8. All three runs completed the frame-zero drag.

### Phases four and five

Two upload, capture and reset cycles succeeded without a current GL context. Synthetic 96, 120 and 144 DPI tests covered crosshair intersections, perspective gradients and clipping, handles, dashes, masks and mixed Chinese and Arabic text. Text checks covered metrics and rasterization only.

At 125% desktop scaling the application selected all ten tools by command, sent mouse messages to the canvas and read back 480×270 viewports. Every interaction changed pixels. Seven editing tools produced identical ASS changes. Native runs with and without overscan each presented 96 times without GL activation or fallback. The mask changed 20,044 border pixels by more than four levels and left the central 380×180 region unchanged. Text metrics can place labels on different sides. Both backends hit endpoints and bodies before repaint and translated both endpoints 30 pixels when dragging the rendered label.

All nine image comparisons matched again. Playback stayed native across detach and reattach for 104 new frames. With WGL interop disabled in a test build, native dragging worked and the old bridge fell back. Injecting device removal once rebuilt the device. Repeated removal caused one rebuild and one fallback. Capture used the same retry policy. Simulated occlusion resumed native presentation. These were injected failures, without physical GPU removal or a machine lacking interop support.
