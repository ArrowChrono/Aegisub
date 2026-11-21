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

- Allocate a dedicated texture with `D3D11_RESOURCE_MISC_SHARED` on GacUI's D3D11
  device so AMD WGL releases its texture reference on unregistration. GacUI
  owns the parent's swap-chain backbuffer and its resize lifetime.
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
- When a populated source/tile is smaller than its power-of-two GL allocation,
  replicate the right/bottom edge texels into the filtering guard area, including
  its corner. Linear filtering can otherwise sample uninitialized padding even
  with in-range texture coordinates. Refresh those guards when a dirty overlay
  update reaches an edge; do not add a full CPU staging image to repair padding.

### Opaque frame-capture boundary

`CompositedVideoSurface::CaptureFrameRgba` returns an opaque video image, not an
isolated subtitle layer. CSRI's `CSRI_F_BGR_` format leaves the fourth byte as
padding: a renderer may write zero there while drawing valid RGB subtitle
pixels. The shared GL base pass copies that byte into the capture framebuffer.
Normal parent presentation already uses `D2D1_ALPHA_MODE_IGNORE`, but the frame
capture added by `2c5c34ca92` read `GL_RGBA` without enforcing the same opaque
output contract. Live CSRI selection exposed that mismatch; it is not a failure
to load or draw the CSRI provider.

The capture return boundary now sets alpha to 255 in the RGBA buffer already
read back for export. It preserves composed RGB and does not alter the CSRI
implementation, premultiplied subtitle overlay data, normal draw path, or add a
per-frame CPU copy. A raw video-window snapshot still decodes the subtitle-free
source separately; normalizing alpha does not remove baked CSRI subtitles.

This opaque export contract does not redefine diagnostic `CaptureRgba()`: that
API retains the last completed output framebuffer's original fourth byte.
Native presentation ignores that channel, so zero CSRI padding is not evidence
of invisible RGB content. Native workflow checks must keep exact drawn-frame
and viewport identities plus independent RGB checks on this raw output, and
check full RGBA/opaque alpha separately on the same frame's natural-size export.
Changing raw readback to hide its padding would erase useful diagnostic data.

The 2026-10-20 integration exposed old smoke assumptions left behind by
`4db8ba7d94`, which removed the earlier forced-libass renderer. The corrected
media oracles retain the configured actual CSRI coverage and record requested
versus activated provider names and raw-alpha statistics. They do not claim that
the unavailable requested `CSRI/xy-vsfilter_aegisub` loaded when the installed
renderer actually selected was `CSRI/pf-xy-vsfilter_textsub`.

The failing bounded run is retained at
`build-gacui/artifacts/subtitle-provider/gacui-preferences-http-7754e35500ed48fb96d08e8f59d53308/`.
Its `result.json` records `CSRI/pf-xy-vsfilter_textsub` and the failure
`Subtitle provider composition must remain opaque.` The 317-by-239
`video-subtitles-2.rgba` contains 9,036 alpha-zero pixels and 66,727 alpha-255
pixels; the libass `video-subtitles-1.rgba` and both raw captures contain 75,763
alpha-255 pixels each. This pre-fix failure remains preserved.

The post-fix run at
`build-gacui/artifacts/subtitle-provider/gacui-preferences-http-a05c30a8ea6e461e9e7d5314dca490bd/`
reports all eight expected provider-switching cases passed, normal exit, worker
exit code 0, and no timeout in `result.json` and `supervisor.json`. Its 12 raw and
subtitled buffers contain 909,156 pixels with alpha 255 throughout. The retained
native final-composition screenshots and pixel comparisons cover libass, live
`CSRI/pf-xy-vsfilter_textsub`, CSRI seek before the dialogues, the libass round
trip, saved-CSRI restart, and Restore. The scenarios still require both actual
renderer identity and completed-frame presentation; opaque bytes alone are not
the acceptance criterion.

The verified binaries are the frozen RelWithDebInfo x64 runtime at
`build-gacui/subtitle-provider-evidence/runtime`, identified by
`build-gacui/subtitle-provider-evidence/binary-identity.json` and copied from the
`build-gacui-preferences-validation` build with HTTP scenario support enabled. Parallel edits
continued elsewhere in the workspace, so this evidence does not validate every
current worktree change. Reproduction and remaining scope are recorded in the
[subtitle-provider workflow](gacui-advanced-media-preferences.md#live-subtitle-provider-workflow),
including its separate missing-plugin and Chinese-locale runs.

## Current compatibility boundary

The implemented adapter requires a native Windows GacUI host, Direct2D 1.1,
`WGL_NV_DX_interop2`, and compatible hardware GL/D3D adapters. The surface
checks the D3D11 adapter type and compares adapter LUIDs when OpenGL exposes
its LUID. It also checks the interop entry points, device opening, resource
registration, framebuffer completeness, and ownership transfer. A missing capability produces an error;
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

`AegisubGac` now hosts the subtitle grid/body editor and video panel together in
`WorkspaceWindow`. `AegisubGacVideoProbe` remains a standalone asynchronous video
preview for isolating media/surface behavior, rather than a Y4M-only harness.
Select **Auto provider** or a preferred provider before opening video. A preference
uses the existing factory's fallback policy, not an exclusive decoder requirement; the status line
shows the provider actually selected. Provider availability depends on the build
features and matching runtime libraries in the executable's `runtimes` directory.
Both entries use isolated temporary runtime profiles, not the wx user's profile.

`VideoSession` is a GacUI host adapter around the existing video-session operations,
provider factory, and `AsyncVideoProvider`; it does not introduce another decoder
or worker frame queue. Playback coalesces clock targets before submitting requests
to that existing provider; paused seeks retain strict latest-only delivery.
See [GacUI A/V Playback](gacui-playback.md) for the draw/audio-start gates.
Opening/indexing runs on an owned worker and reports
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

The workspace binds committed document snapshots to the configured subtitle
renderer: libass overlays or CSRI baked BGRA frames. Apply/Undo/Redo updates the preview, an unapplied draft does not change
it, and active-line selection seeks through the shared frame/time mapping.
Renderer/font initialization runs on the session worker; completed frames still
reach GL only on the UI thread. New document content invalidates queued old
render packets, and video replacement uses the latest owned subtitle snapshot.
Clearing subtitles is an empty snapshot, not a new independent rendering path.

The workspace also has exact-millisecond Start/End fields and selected-row frame
snapping. Text and timing drafts apply as one shared-history edit; snapping uses
the accepted surface frame and shared CFR/VFR boundary rules, never the pending
seek target. An accepted upload is not proof of physical parent presentation:
the sustained-Next report below remains relevant to final visual acceptance.
Timing input and output-level evidence are tracked in `gacui-probe-progress.md`.

This is not yet audio playback, full timed video playback or project persistence.
Shutdown during a deliberately held active font initialization
and replacement of attachment-font sets still need specific proof; ordinary
close/reopen and queued-callback tests do not establish those cases.
Compatibility paths and device/session recovery remain separate work and must
preserve the presentation invariant above.

The user's reports that a slider click does not seek and that repeated Next
updates the number without changing the picture remain open. Workspace/overlay
integration and the NPOT edge fix below do not close those input/presentation
reports. Their final-cleanup gates are tracked in `gacui-probe-progress.md`.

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

`gacui_workspace_smoke` adds seven integrated checks for actual libass pixels,
queued-overlay freshness, clear/restore/video reopen, live Apply/Undo/Redo,
active-line seek, failed/cancelled document replacement and signal disconnection
at shutdown. These exercise a real combined workspace rather than infer its
behavior from the two standalone panels.

The workspace pixel checks exposed a separate shared-GL-renderer defect: a
320 x 180 source occupied a 512 x 256 texture, and fractional upscaling sampled
right-edge padding. Replicating edge guards fixes that sampling boundary without
a CPU staging copy. `CompositedSurfaceReplicatesNpotSourceAndDirtyOverlayEdges`
checks changing source colors plus dirty right/bottom/corner overlay updates in
both shader and compatibility pipelines. The workspace and both surface CTests
each passed five bounded repetitions after the correction (15 process runs),
not an unbounded retry used to conceal a failure.

## References

- [WGL_NV_DX_interop](https://registry.khronos.org/OpenGL/extensions/NV/WGL_NV_DX_interop.txt): adapter-access failure and lock/unlock synchronization requirements.
- [WGL_NV_DX_interop2](https://registry.khronos.org/OpenGL/extensions/NV/WGL_NV_DX_interop2.txt): Direct3D 10/11 resource support and restrictions.
- [WARP guide](https://learn.microsoft.com/en-us/windows/win32/direct3darticles/directx-warp): Windows software rasterization scope.
- Implementation: `src/ui/gacui/composited_video_surface.cpp` and `src/ui/gacui/resize_repaint.h`.
- Regression coverage: `tests/smoke/gacui_video_smoke.cpp`.
