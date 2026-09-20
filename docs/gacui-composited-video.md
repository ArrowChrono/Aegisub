# GacUI Composited Video

## Decision: the host owns presentation

Video is content in the GacUI composition tree, not an independently presented
native child window. Keep this invariant when changing renderers or adding
compatibility paths.

The earlier experiment combined a Direct2D/DXGI parent with a visible WGL child
that called `SwapBuffers`. During native resize, the two independently updated
surfaces could expose stale or missing content: parent controls disappeared, or
the entire video rectangle, including black bars, briefly showed the desktop.
Successful graphics API results and debugger runs did not establish correct
visible ordering. The composited implementation passed interactive acceptance
without those artifacts or an observed resize slowdown on the tested machine.

The accepted path is:

```text
OpenGLVideoRenderer (existing shader or compatibility pipeline)
    -> dedicated shared D3D11 texture / GL framebuffer
    -> WGL interop unlock
    -> GuiDirect2DElement::Rendering / DrawBitmap
    -> parent presents video and controls together
```

This reuses the existing GL rendering and subtitle overlay logic. There is no
visible video child window, video `SwapBuffers`, or GPU-to-CPU-to-GPU round-trip
in normal presentation. Uploading decoded CPU frames to GL is still necessary.
The hidden, fixed-size WGL window owns a context only.

## Ownership and timing rules

- Allocate the shared texture from GacUI's D3D11 device. Do not share or retain
  the parent's swap-chain backbuffer: its resize lifetime belongs to GacUI.
- GL accesses the shared texture only while interop ownership is locked. Unlock
  before Direct2D uses it; GL and Direct3D must not access it concurrently.
- Submit the video bitmap inside the parent's drawing transaction. Do not add
  a separate video present, nested message pump, or modal dialog in that callback.
  Report rendering errors outside the drawing transaction.
- Frame uploads request a host render. Decode/seek workers do not touch the GL
  context or GacUI composition. Marshal completed frames to the UI thread and
  discard stale completions before uploading them.
- Native sizing can starve the normal timer. `ResizeRepaint` invokes the public
  GacUI render tick after resize paint, with a reentry guard; it does not start
  a second presentation path.
- Treat the video bitmap as opaque, including letterboxing. A BGRA source's
  fourth byte may be unused padding, not valid alpha. Preserve the surrounding
  composition's transform and clip when correcting GL/D3D row orientation.
- Size output from the independently converted absolute pixel edges, matching
  GacUI at fractional DPI. Keep decoded/uploaded source data across output resize.
- Diagnostics must distinguish a `DrawBitmap` submission from a successful
  parent presentation. `CaptureRgba()` reads the last completed output; it does
  not render a newer pending frame or prove desktop visibility.

## Current compatibility boundary

The implemented adapter requires a native Windows GacUI host, Direct2D 1.1,
`WGL_NV_DX_interop2`, and a compatible GL/D3D device combination. It checks the
extension, entry points, device opening, resource registration, framebuffer
completeness, and ownership transfer. A missing capability produces an error;
there is currently **no automatic fallback or device-loss recovery**. A rendering
failure or host device replacement is terminal for this probe.

`NV` identifies the extension's origin; it is not a reliable GPU-vendor capability
test. Do not reject every non-NVIDIA device or promise support on every NVIDIA
device. Actual support depends on the active drivers, context, devices, and
resource interoperability.

| Environment | Required treatment |
| --- | --- |
| NVIDIA, AMD, or Intel discrete GPU | Probe the actual extension and interop operations; the vendor name alone proves neither support nor failure. |
| Integrated GPU or hybrid laptop | Apply the same checks. GL and the host D3D device may select different adapters; an inaccessible adapter can make `wglDXOpenDeviceNV` fail. |
| RDP session | Do not assume either hardware acceleration or its absence. Probe the session's actual graphics stack; reconnection/device changes also require a future recovery policy. |
| Virtual machine | A virtual/translated GPU may expose only part of the required stack. Treat successful D3D or OpenGL initialization alone as insufficient. |

These environments have not all been validated. Background tests whose parent
present returns `DXGI_STATUS_OCCLUDED` validate internal rendering, not visible
remote-session or desktop composition.

## Compatibility roadmap, not implemented fallbacks

All alternatives below must preserve the single host presentation rule. Do not
fall back to the visible WGL child design.

1. **Composited CPU bridge while retaining GL.** Render offscreen using a usable
   GL implementation, read back completed pixels, and upload an opaque bitmap
   for the parent to draw. This removes GL/D3D sharing requirements but adds
   synchronization, copies, and bandwidth cost. It still requires functional GL
   and is not by itself an RDP/VM solution where suitable GL is unavailable.
2. **GL-independent composited path.** Upload decoded CPU pixels directly to a
   host bitmap and implement required conversion, scaling, and subtitle blending
   using D2D/D3D or CPU processing. This avoids the interop extension but must
   explicitly preserve renderer behavior rather than silently omit effects.
3. **Software-capable Windows rendering.** Evaluate a host D3D11 WARP device with
   the GL-independent path when hardware rendering is unavailable. WARP is a
   Direct3D software rasterizer, not an OpenGL implementation or a guarantee of
   WGL interop. Device selection must be coordinated with GacUI, not bolted onto
   a texture created on an unrelated device.

Choose and expose the active path from measured capabilities, report its failure
reason, and validate frame correctness and responsiveness before declaring it
supported. Cross-platform backends may use different texture-sharing or CPU
bridges while keeping the same host-composition boundary.

## Video-session integration

`AegisubGacVideoProbe` now provides an asynchronous video preview rather than a
Y4M-only surface harness. Select **Auto provider** or a preferred provider, open
a video, then use the seek bar or Previous/Next. A preference uses the existing
factory's fallback policy, not an exclusive decoder requirement; the status line
shows the provider actually selected. Provider availability depends on the build
features and matching runtime libraries in the executable's `runtimes` directory.
The preview uses an isolated temporary runtime profile, not the wx user's profile.

`VideoSession` is a GacUI host adapter around the existing video-session operations,
provider factory, and `AsyncVideoProvider`; it does not introduce another decoder
or frame-request scheduler. Opening/indexing runs on an owned worker and reports
coalesced progress. Track selection is a nonmodal UI reply with cancellable worker
waiting. Cancelled/failed replacement opens keep the accepted source. Seek uses
the core's latest-only request and delivery versions, checked again on the UI
thread before uploading. Packet times follow the existing millisecond contract.

Close cancels pending work and retires the decoder away from the UI thread.
Shutdown joins producers before draining UI callbacks and stopping AppRuntime;
it does not require synchronous UI callbacks to release a track-choice wait.
A provider's uninterruptible native call can still delay shutdown. Source
replacement, close, and destruction suppress old frame and open completions.
The surface remains a UI-thread frame consumer and the parent owns presentation.

The current preview deliberately does not bind the subtitle editor document,
start audio, implement timed playback, or persist a full editor project. Those
are subsequent media-workflow integrations. Compatibility paths and device/session
recovery remain separate work and must preserve the presentation invariant above.

### Regression checks

Build `gacui-video-session-smoke` and run `gacui_video_session_smoke` with CTest in
the build directory's existing configuration. This integration test requires
both FFmpegSource and LsmasNative to be built and their compatible `ffms2.dll` and
`lsmasnative.dll` deployed in the executable's `runtimes` directory, as well as
the graphics capabilities required by the current composited surface. Missing
prerequisites fail explicitly rather than claiming real-media coverage.

The suite generates its own Y4M and indexed AVI files in its isolated artifact
directory. It verifies actual provider reports and decoded pixels, controlled
open/decode ordering, cancellation, stale frame rejection, consumer failures,
teardown, and real preview controls. The runner uses a separate desktop, no global
input or focus changes, and a finite total process deadline. Existing default and
compatibility-pipeline surface smokes continue to cover composed pixels and resize.

## References

- [WGL_NV_DX_interop](https://registry.khronos.org/OpenGL/extensions/NV/WGL_NV_DX_interop.txt): adapter-access failure and lock/unlock synchronization requirements.
- [WGL_NV_DX_interop2](https://registry.khronos.org/OpenGL/extensions/NV/WGL_NV_DX_interop2.txt): Direct3D 10/11 resource support and restrictions.
- [WARP guide](https://learn.microsoft.com/en-us/windows/win32/direct3darticles/directx-warp): Windows software rasterization scope.
- Implementation: `src/ui/gacui/composited_video_surface.cpp` and `src/ui/gacui/resize_repaint.h`.
- Regression coverage: `tests/smoke/gacui_video_smoke.cpp`.
