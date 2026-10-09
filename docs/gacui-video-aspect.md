# GacUI display aspect ratio

## Display behavior

The Override AR submenu routes Default, 4:3, 16:9, 2.35 and Custom through the
Gac video adapter. XML radio markers reflect accepted mode, not optimistic clicks.
The custom form uses `ez:Layout`, the existing `ParseCustomAspectRatio` parser,
and the stock message service for invalid input. Empty input, Cancel and Escape
do not change the display ratio. Completion is guarded by source generation and
the form lifetime; errors do not optimistically commit a new mode.

The surface separates raw source AR from a display override. Rendering and
canvas sizing use the override, but provider geometry and raw capture dimensions
remain unchanged. Docked mode preserves specified zoom and the existing scroll
container; detached mode fits a centered letterbox viewport to the window.
Detached validation does not reject a ratio using a saved docked zoom that the
fit renderer does not consume.

Successful source replacement resets the display override only after the new
frame metadata has reached the surface. The reset succeeds before mode and
generation are committed. AR commands remain disabled before that first frame,
so a user's new selection cannot be overwritten by a delayed source reset.
Failed or cancelled source replacement retains the accepted source mode.

## Native verification

`gacui_video_aspect_http_smoke` passes using a real Dummy source and native
submenu hover, preset selection, custom parsing, blank cancellation, actual
error messages, detach/dock and source replacement. It records unchanged raw
provider geometry, viewport fit, subtitle history, screenshots and a small
critical-results file. It does not use file hashes or whole-file comparisons.

Fresh evidence:
`build-gacui/artifacts/gacui-automation-video-aspect-http-47a9c05a41d5476487bc4ffafcf3c9ea`.
Root reviewed the original menu, compact four-line custom form, stock error,
docked display and complete detached display captures. XML uses separate prompt
labels rather than numeric character entities, which the resource reader did
not decode into line breaks. The visual review also exposed the existing
host-chrome sizing defect described in `docs/gacui-detached-video-sizing.md`.

The initial isolation failure is addressed by querying the owned thread desktop
with `UOI_IO`, not by disabling the guard or opening Winlogon's input desktop.
Actual scene evidence records `receives_input: false`, no global input and normal
bounded shutdown. See `docs/gacui-private-desktop-automation.md`.

High zoom / GL viewport-limit combinations, additional DPI, and owner destruction
during the nested error message remain outside this representative scene.
Overscan and content zoom/pan are separate ports, not supplied by AR.