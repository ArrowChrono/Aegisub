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
- **Lock target view** copies the paused composite into a reusable Direct2D bitmap and projects it onto the cleared target before drawing editing handles. The clean video cache and frame exports stay in source coordinates. On an occluded desktop the GUI test host can record an `unswapped_image` for pixel diagnostics. It still reports the failed swap.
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

### Tracing native presentation

Set `AEGISUB_PERF_TRACE=video,log,memory` before launching Aegisub. Check the decoder in `video_open` and require `video_display.presentation_backend` detail A to be 2 for each native window. The two details of `d3d11.adapter` identify the GPU vendor and device when available.

Match `submit_request`, `display_native_new_frame` and `display_present` by provider, content and request version plus frame number. The new-frame interval starts at UI render entry and ends at successful return from `PresentWindow`. It excludes decoding and cached repaints. Within that interval, use the following CPU timings on the UI thread.

| Event | Scope |
|---|---|
| `d3d11.upload_plane` | Source preparation and upload. Details A and B give the native format ID and plane count. |
| `display_native_dxgi_present_call` | The whole presenter call, including visibility checks and any resize. |
| `d3d11.back_buffer` | Acquiring the back buffer and issuing the copy. |
| `d3d11.present` | The swap chain's `Present(1, 0)` call. |

The last two intervals are inside the presenter call. Compare stages on the same frames. These timings measure time on the calling thread and cannot establish GPU completion or scanout.

### Windows routing checks

With the patched API 360 runtime, the default libplacebo route and the migrated setting both presented through native DXGI without activating a video GL context. Plain OpenGL and the explicit libplacebo OpenGL override used the existing GL-to-DXGI presenter. The migrated configuration saved `libplacebo`. All ten tools stayed native. Raw frames, subtitled frames and tool-free viewports matched the previous native output pixel for pixel for SDR, HDR10 and HLG.

An isolated build forced WARP and presented through native DXGI. Injecting one device removal rebuilt the device. A second removal switched to plain OpenGL. These checks did not measure WARP playback performance or require physically removing a GPU.

The separate Windows runtime regression test rendered a scaled image through WARP on libplacebo 7.387.0. The unpatched DLL raised an access violation and the patched DLL passed twice. Retire the workaround when an upstream release passes this test without the patch. Keep the test in the Windows build.

## Historical measurements

In these measurements “bridge” means the retired D3D11-to-GL texture path. The ordinary GL-to-DXGI presenter remains supported. Times are CPU P50/P95 in milliseconds, including driver waits. They do not measure GPU execution or input-to-photon latency.

### Staging experiment on Windows, 2026-12-27

The experimental build compared the normal libplacebo upload with an optional pair of CPU-write staging sets for 8-bit YUV420P and little-endian P010. Each frame tried a nonblocking map of every plane before writing. A busy map sent the whole frame through direct updates to the same sampling textures. Captures and WARP retained the normal upload. The staging sets were independent of the two DXGI swap-chain buffers.

**The experiment did not meet the criteria for default use.** On AMD, 4K60 SDR improved by 6.3% without concurrent tests, below the 15% target. Normal PQ decoding never selected staging. Some interactions also exceeded the allowed P95 increase of 0.5 ms or 5%, whichever is greater. The tests used x64 RelWithDebInfo, libplacebo v7.387.0-dirty (API 387), Radeon Graphics 32.0.21030.2001 and RTX 2080 Ti 32.0.16.1088. The existing build with Skia audio enabled failed in two theme test expressions in `gui_test_wx_boundary.cpp`. An isolated build used the existing audio window accessor at those sites and pinned the adapter by LUID. These changes were confined to the test build.

The wx GUI played five-second H.264 testsrc2 clips with audio off, a 480×270 physical canvas and two libass lines in Arial 64. For each case three pairs alternated which path ran first. All pairs used the same window position, adapter and media. The table pools three pairs without concurrent unit tests over 2.35 seconds per run, with nearest-rank percentiles in milliseconds. For two SDR cases we also show all four pairs, including the first pair that overlapped the suite. Each cell lists the original upload followed by the experimental setting. Frame gaps count missing source numbers between adjacent presentations, including playback clock skips. Input timing starts at the playback callback. Intervals measure consecutive successful Present returns.

| AMD input and decoder | UI P50 | UI P95 | UI P99 | Input P95 | Interval P95 | Presented | Gaps |
|---|---:|---:|---:|---:|---:|---:|---:|
| 4K60 SDR, LsmasNative | 5.28 / 4.42 | 12.73 / 11.93 | 22.20 / 18.47 | 16.60 / 16.29 | 30.94 / 29.61 | 380 / 404 | 39 / 17 |
| 4K60 SDR, LsmasNative, all four | 5.28 / 4.42 | 12.96 / 11.34 | 21.29 / 18.40 | 17.07 / 15.14 | 30.49 / 29.75 | 510 / 533 | 49 / 28 |
| 4K60 SDR, FFmpegSource | 5.11 / 4.09 | 11.91 / 9.93 | 13.84 / 10.56 | 17.94 / 15.22 | 29.07 / 27.78 | 391 / 413 | 29 / 7 |
| 4K60 PQ, controlled P010 | 6.71 / 6.03 | 17.41 / 12.00 | 19.39 / 14.29 | 35.40 / 30.25 | 32.21 / 27.38 | 320 / 358 | 97 / 58 |
| 4K24 SDR, LsmasNative | 6.33 / 5.55 | 12.89 / 13.01 | 15.67 / 17.53 | 16.47 / 16.88 | 53.60 / 53.94 | 167 / 168 | 0 / 0 |
| 4K24 SDR, LsmasNative, all four | 6.60 / 5.50 | 13.79 / 12.61 | 14.70 / 16.36 | 17.05 / 16.59 | 53.85 / 54.08 | 222 / 224 | 0 / 0 |
| 4K24 PQ, controlled P010 | 7.54 / 5.63 | 15.83 / 11.51 | 17.40 / 15.84 | 27.24 / 23.38 | 53.36 / 53.17 | 168 / 167 | 0 / 0 |
| 1080p60 SDR, LsmasNative | 1.54 / 1.39 | 4.09 / 3.66 | 4.50 / 4.18 | 5.11 / 4.82 | 31.34 / 30.48 | 377 / 406 | 44 / 14 |

**PQ coverage is conditional.** LsmasNative delivered three-plane `yuv420p10le`. Both settings used the original upload, with UI P95 of 28.20 / 19.00 ms at 60 Hz without concurrent tests and 16.40 / 16.29 ms at 24 Hz. FFmpegSource rejected the fixture's BT.2020 matrix and the application chose LsmasNative. For the controlled rows only, the test build accepted that matrix, requested P010 conversion from FFMS and supplied the fixture's known PQ transfer. The renderer received two planes on both sides. This does not establish a gain with normal PQ negotiation.

The first AMD LsmasNative pair overlapped the end of the unit suite for 4K60 SDR, 4K60 PQ and 4K24 SDR. A fourth pair reversed the order without that load. For 4K60 SDR, UI P95 by round was 13.77 / 10.40, 11.51 / 9.86, 12.22 / 9.69 and 15.78 / 17.98 ms. The initial three pairs gave 12.49 / 10.10 ms. Pooling all four reduced the apparent gain to 12.5%. The fourth pair had Present P95 of 12.91 / 14.39 ms, upload P95 of 1.32 / 1.20 ms and no busy maps. The extra 4K24 SDR pair measured 13.58 / 16.36 ms. Even the unchanged three-plane 4K60 PQ path varied from 47.24 to 21.20 ms, including 42.09 and 16.61 ms in Present. The cause of this variance is unresolved.

AMD 4K60 SDR with FFmpegSource improved by 16.6%. Controlled P010 improved by 31.0% (18.63 / 12.00, 15.83 / 10.95, 17.78 / 12.05 ms). The only busy upload in 358 controlled P010 frames took 0.015 ms in Map, 1.29 ms in direct upload and 0.68 ms in Present. The estimated peak renderer texture footprint grew by 24.26 MiB for 4K SDR and 47.46 MiB for 4K P010.

NVIDIA 4K60 SDR UI P95 was 3.54 / 3.57 ms with LsmasNative and 3.25 / 3.44 ms with FFmpegSource. The latter had 13 / 20 frame gaps. With controlled P010, 4K60 was 5.99 / 5.39 ms, including a 7.47 / 5.53 ms second round. The separate playback segment immediately before the interaction tests reversed that result at 5.98 / 7.50 ms with 23 / 38 gaps. 4K24 SDR measured 4.16 / 4.16 ms, 4K24 controlled P010 measured 4.70 / 4.25 ms and 1080p60 SDR measured 1.45 / 1.56 ms.

**Window interaction.** The table shows P95 in milliseconds over three pairs per adapter. Seek, step and drag measure input to Present return. Paused redraw measures UI render time including the final viewport capture. Attachment measures the first new frame after detaching or reattaching, with just 12 frames per path.

| 4K60 input | Seek | Step | Drag | Paused redraw | Attachment |
|---|---:|---:|---:|---:|---:|
| AMD SDR | 130.74 / 132.66 | 11.60 / 10.86 | 8.95 / 11.15 | 1.91 / 3.47 | 192 / 271 |
| NVIDIA SDR | 125.37 / 128.36 | 9.26 / 9.02 | 7.00 / 7.59 | 1.59 / 1.11 | 169 / 196 |
| AMD controlled P010 | 165.38 / 165.38 | 21.80 / 29.64 | 11.05 / 9.11 | 1.99 / 2.81 | 233 / 257 |
| NVIDIA controlled P010 | 167.72 / 200.18 | 20.37 / 21.44 | 7.75 / 7.24 | 1.94 / 0.86 | 206 / 225 |

Each drag comparison uses three pairs with 32 matching pointer movements per run. Two initial SDR runs received a move with the left button up after 27 motions on AMD and two on NVIDIA. The edited coordinates and three subsequent viewports differed in each case. Replaying those interruptions with the default upload reproduced the saved positions and all nine images per run. An additional full pair on each GPU matched byte for byte. Including the interrupted pairs, all four SDR drag pairs gave 8.91 / 11.03 ms on AMD and 7.00 / 7.95 ms on NVIDIA. Neither dragging nor paused redraw uploaded a source frame. The two busy maps in 385 AMD SDR uploads occurred during preceding playback. Direct updates took 1.41 and 0.90 ms.

In the controlled P010 runs, AMD step P95 by round was 21.19 / 18.01, 21.80 / 18.69 and 21.66 / 29.64 ms. The third-round frame at the pooled P95 took 16.33 ms before UI rendering, 4.44 ms for upload (0.021 ms in Map), 4.65 ms from upload to Present entry and 4.20 ms in Present. The NVIDIA seek at P95 spent 196.24 ms before rendering and 0.12 ms in Present. Neither slow sample involved a busy map. The slow frames provide no evidence that another staging set would help.

**Correctness and recovery.** All 696 seek and frame-step commands across the original 24 interaction runs presented the requested frame. Texture byte estimates repeated across two detach, resize and reattach cycles. This short run cannot establish long-term driver memory use. In a separate test build, a simulated second-plane device removal triggered one D3D11 rebuild. A second removal switched to OpenGL and BGRA. An ordinary Map failure switched directly to OpenGL and BGRA. No failed upload issued a copy or direct update. A naturally busy frame between the removals completed a whole-frame direct update.

**Earlier offscreen experiment.** On the same AMD adapter a separate probe rendered to 1920×1080 RGBA8. At 60 Hz, CPU submission through explicit Flush had P95 of 3.73 / 1.13 ms for SDR and 8.04 / 2.55 ms for P010. In eight-frame bursts, submission P95 was 1.97 / 4.63 ms and 4.13 / 4.05 ms respectively. Median time through GPU completion per frame was 6.25 / 5.65 ms and 12.01 / 11.42 ms. Busy fallback occurred on 114 and 119 of 192 frames. The slowest SDR submission spent 9.20 of 10.41 ms in Flush without a busy map. The normal window path issues no extra Flush. These offscreen times cannot establish GUI latency.

### Where the D3D11 presenter waited, 2026-12-27

In the original LsmasNative 4K60 SDR traces without concurrent tests, the presenter occupied 79.4% of cumulative UI time on the 20 slowest of 380 AMD frames with the normal upload. The source upload occupied 5.9%. On NVIDIA the presenter occupied 1.9% on 21 of 402 frames. Each group includes frames at or above its nearest-rank UI P95. The shares use durations from those same frames.

A separate diagnostic build timed the swap-chain call and tested synchronization and submission changes. It used LsmasNative, the same fixtures, UI and playback interval in 42 runs across 14 configurations, with three rounds each and 4,396 matched frames. The 59 Hz monitor belonged to the NVIDIA adapter. AMD rendered for an output on another adapter. Comparing the GPUs cannot separate hardware speed from display routing. The table shows selected P95 values in milliseconds. Percentiles for separate stages do not add up to the UI percentile. The UI interval includes any diagnostic work. Each row uses the original upload and a sync interval of one unless stated otherwise.

| 4K60 case | Frames | Upload | Flush | Event wait | Present | UI |
|---|---:|---:|---:|---:|---:|---:|
| AMD SDR | 333 | 1.80 | — | — | 20.13 | 24.13 |
| AMD SDR, interval zero | 319 | 1.99 | — | — | 19.84 | 24.65 |
| AMD SDR, event only | 354 | 1.61 | — | — | 17.79 | 22.69 |
| AMD SDR, flush after copy | 362 | 1.56 | 13.23 | — | 6.85 | 19.15 |
| AMD SDR, flush and wait | 234 | 1.60 | 11.78 | 17.44 | 0.51 | 29.09 |
| AMD SDR, experimental upload | 333 | 2.32 | — | — | 16.40 | 22.71 |
| AMD three-plane PQ | 272 | 4.69 | — | — | 28.42 | 37.83 |
| NVIDIA SDR | 403 | 1.52 | — | — | 0.13 | 5.24 |

On AMD SDR, acquiring the back buffer took 0.006 ms and issuing the copy took 0.008 ms at P95. The swap-chain call accounted for 89.4% of UI time in the slowest 17 frames. Its per-round P95 was 20.13, 45.93 and 13.09 ms. The worst call took 52.69 ms on a frame with a 1.13 ms upload. Calls below 1 ms and calls of at least 5 ms had median elapsed times of 0.33 and 14.48 ms, while median calling-thread cycle counts were 0.51 and 0.74 million. This is consistent with waiting. The large variation limits comparisons of small differences between runs.

The event-only probe placed a D3D11 event after the back-buffer copy. At the next submission the previous event was still pending on 288 of 354 frames, including 144 of 157 calls lasting at least 5 ms. In all 354 cases the first non-flushing check after Present returned found the current event still pending. With [DO_NOT_WAIT](https://learn.microsoft.com/windows/win32/direct3ddxgi/dxgi-present) and a blocking retry only on busy, 15 of 320 attempts reported busy. Of 91 calls lasting at least 5 ms, 84 took that long without a retry. A zero [sync interval](https://learn.microsoft.com/windows/win32/api/dxgi/nf-dxgi-idxgiswapchain-present) still left long waits and allows queued frames to be discarded.

[Flush](https://learn.microsoft.com/windows/win32/api/d3d11/nf-d3d11-id3d11devicecontext-flush) submits work asynchronously. Waiting for the event before presenting moved most of the delay earlier and increased total UI P95. Even after that wait, two AMD PQ calls still took 41.82 and 69.14 ms. The event indicates completion of preceding GPU commands. It cannot measure their individual execution times or tell when a frame reached the display.

#### Moving the submission point

A separate non-Skia build with the normal upload varied only the position of one extra Flush on AMD 4K60 SDR. The control used no extra Flush. All six cases kept `Present(1, 0)` and used no event queries. Three rounds in different orders yielded 1,869 matched frames in 18 runs. All initial viewports were byte-identical. The table gives pooled P95 in milliseconds and the number of Flush calls taking at least 5 ms. The last two columns refer to the actual swap-chain call and the entire new-frame UI interval.

| Flush position | Frames | Gaps | Flush P95 | Flush ≥5 ms | Present P95 | UI P95 |
|---|---:|---:|---:|---:|---:|---:|
| No extra Flush | 214 | 196 | — | — | 43.38 | 50.66 |
| Before source upload | 285 | 135 | 0.025 | 0 | 25.82 | 29.31 |
| After source upload | 326 | 94 | 4.67 | 10 | 12.69 | 21.48 |
| After libplacebo video draw | 336 | 84 | 17.08 | 80 | 9.76 | 24.23 |
| After tools, before GetBuffer | 354 | 65 | 13.13 | 69 | 4.74 | 22.15 |
| After back-buffer copy | 354 | 67 | 14.72 | 114 | 7.63 | 19.69 |

Flush first took several milliseconds at P95 after source upload. Immediately after the video draw, before the clean-frame copy, subtitle composition, tools or back-buffer acquisition, its P95 reached 11.70, 13.87 and 19.16 ms across the three rounds. The call submits all outstanding work. Its elapsed time cannot be assigned to a single draw or upload. In the control, Present occupied 73.2% of cumulative UI time on the 11 slowest frames. With Flush after the copy, Flush occupied 76.3% and Present 2.0% on that configuration's 18 slowest frames.

The main observable stall was in Present. The submission and event probes point to pressure from queued commands and unfinished GPU work as a major contributor. The control's UI P95 varied from 32.45 to 56.53 ms and it skipped many source frames. These runs locate waits but cannot establish a speedup from flushing. Keep them separate from the earlier timing runs. Without an AMD-connected display or a GPU scheduling trace, the contributions of driver scheduling, GPU execution, cross-adapter transfer and desktop composition remain unresolved. All changes to submission, event queries, retries and sync interval were confined to diagnostic builds.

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
