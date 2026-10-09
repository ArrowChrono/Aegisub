# GacUI content zoom, pan and Reset Pan

Content zoom/pan is separate from the specified window zoom and the docked image
scroll container. Gac reuses the wx-independent math in
`video_display_layout.h`; this port does not change those shared algorithms.

## User interaction

The existing Video scroll-action options control docked wheel behavior:

- Default ordinary wheel changes specified zoom in 12.5-percent steps, with the
  same 12.5-percent minimum and without an artificial 300-percent ceiling.
- Default Ctrl wheel scales content around the pointer. Content zoom is clamped
  to 0.125 through 10, subject to the actual OpenGL viewport size limits.
- Default Shift wheel pans content; horizontal and vertical axes, reverse zoom
  and swapped-pan option values use the same shared action resolution as wx.
- Ctrl+Shift performs no action.
- Captured middle drag pans content. Hover leave is not capture loss; the drag
  ends on release, actual lost capture/focus, close, source opening, owner rebind
  or entry into color picking.

Detached mode permits middle pan at content zoom one. Its wheel changes the
specified fitted-window zoom through the shared detached preset-step helper.
Actual detached target resize, explicit detached zoom/AR changes and dock/undock
clear content transform. Docked AR changes retain the transform and reclamp it
against the new base viewport.

The existing main-menu and context `video/pan_reset` routes share one command.
Reset restores content zoom one and normalized pan zero, preserving specified
zoom and image-scroll positions. Successful source replacement clears content
transform after the new frame reaches the surface; failure or cancellation
retains the accepted source transform.

## Rendering and coordinates

The actual physical base viewport is transformed using shared top-origin math,
then converted to the final bottom-origin GL viewport. Logical pointer/delta
coordinates are converted once using the existing monitor X/Y scales. Video,
subtitles and Overscan use that final viewport together. Copy Coordinates,
color picking and its magnifier convert the final viewport back to top-origin;
they must not treat GL `y` as a screen-top coordinate.

User Save/Copy raw/rendered frame exports remain source-size offscreen captures,
not display-transform captures. Diagnostic RGBA and native screenshots include
the display transform.

Candidate user transforms are checked against the real OpenGL viewport limits
before mutation. Non-action resize/DPI changes constrain content zoom only when
necessary for those limits. This does not repair the separate pre-existing
boundary where an extreme specified zoom itself can exceed the base viewport
limit after a DPI change.

## Validation

The representative `gacui_video_pan_http_smoke` uses the existing HTTP runner on
an owned inactive desktop, with bounded process/request/scenario timeouts.
It retains nonuniform checker pixel mapping, source-anchor observations, native
scroll-thumb and middle-drag inputs, Reset Pan state, detached resize and export
artifacts. The final scene passes with normal process exit:
`build-gacui/artifacts/gacui-automation-video-pan-http-e854a88fda3c48ffb76d01bf0c8cbed0`.

The primary reviewer inspected the original baseline, anchored-zoom, captured
boundary-drag, clamp, detached-pan, actual detached-resize and redocked captures.
The exposed background is black rather than a retained old image; video controls
remain outside the image. Actual detached resize produces a 783x496 surface with
content zoom one and both pan components zero. Captured boundary input matches
independently computed normalized deltas. Both Reset routes restore transform
while retaining specified zoom two and nonzero horizontal/vertical scroll
positions 36/45. Diagnostic selected pixels match both source checker colors;
user raw/rendered PNGs retain 640x360 source geometry and selected source pixels.

Media Commands exercises actual context clicks and native keyboard shortcuts
against nondefault content transforms, including repeat suppression and local
coordinate clipboard observations. Eleven other fresh native gates pass:
Color Picker, Playback, Workspace, Video Session, Editor, Export, Timeline Files,
Linked Timelines, Dummy Video, Video Aspect and Overscan. The complete C++ gate
runs 2,825 cases: 2,789 pass and 36 existing conditional skips. Changed C++ runs
clang-tidy with no new owned modernize/performance findings. Production
AegisubGac is rebuilt with `AEGISUB_GACUI_AUTOMATION_TRIAL=OFF` after automation.

Logs: `build-gacui/content-pan-native-run-4.log`,
`build-gacui/content-pan-native-run-1.log` (Media pass and superseded scene error),
`build-gacui/content-pan-related-gates.log`,
`build-dir/content-pan-full-unit.log`, and
`build-gacui/content-pan-production-final-build.log`.

## Coverage limits

No fractional-DPI/cross-monitor or GPU-limit fault-injection run is claimed.
The scene covers cancelled and successful source replacement, not failed-source
replacement. The transformed color-picker/magnifier mapping is inspected but not
exercised by this scene; the existing Color Picker gate is not a substitute for
that specific combination. Save PNG is exercised, not real user clipboard
publishing. Capture loss without subsequent input or focus change has no new
Windows subclass and is not independently tested. The own-desktop query reports
receives_input=false; no actual session lock/unlock is performed or claimed.
