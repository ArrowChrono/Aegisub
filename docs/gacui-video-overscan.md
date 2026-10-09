# GacUI Overscan display boundary

The Video menu uses the existing `video/show_overscan` command and
`Video/Overscan Mask` option. The entry is enabled only for accepted video;
its XML selection mark follows the option. Changing the option invalidates the
surface without changing the frame, subtitle draft or history.

## Rendering contract

The mask is the last display-only pass, after video and subtitle composition.
The effective display aspect ratio selects the same two layers as wx:

| Display AR | First layer (horizontal, vertical) | Second layer |
| --- | --- | --- |
| > 1.75 | (0.1, 0.05) | (0.035, 0.035) |
| <= 1.75 | (0.067, 0.05) | (0.033, 0.035) |

Percentages are combined across both edges. Each layer independently blends
RGB (30, 70, 200) at alpha 0.5 outside the wx cubic boundary, inside the final
video viewport. Their overlapping exterior therefore has combined alpha 0.75.
Four corner fans and four side quads avoid requiring a stencil attachment.
The control points and ordinary logical-DPI sampling match wx; a tiny viewport
uses at least one segment rather than the old zero-step division.

The mask follows the full video composition through docked scroll clipping and
the centered fitted viewport in detached mode. It does not color black bars.
Physical viewport coordinates are converted to logical coordinates for sampling
and back once, independently for each DPI axis.

User raw/rendered Save and Copy frame still use the separate offscreen
video/subtitle path, not this display pass. Diagnostic `CaptureRgba()` includes
the mask and reads the last completed display texture.

## Verification

Reproduce the representative private-desktop HTTP scene with the existing
RelWithDebInfo build and `gacui_video_overscan_http_smoke` CTest target. The scene
retains native captures, RGBA display observations, selected user PNG pixels,
viewport/AR/scroll state and `video-overscan-critical-results.json` under the
build artifact directory. It uses owned native window IDs, no desktop switch,
no global mouse/keyboard injection and no real clipboard.

The final scene passes with normal process exit:
`build-gacui/artifacts/gacui-automation-video-overscan-http-1b0c2c7759c343378e86db4f6f336bd7`.
The original captures were reviewed for AR branches, curved corners, two layers,
scrolled clipping, detached black bars, redocking and the cleared video host.
Diagnostic pixels independently verify 0/1/2 mask layers; both native scroll
positions change (horizontal 36, vertical 45). The user PNGs retain source
640x360 geometry, exclude mask pixels, and contain 77 yellow subtitle pixels
whose corresponding raw pixels remain gray. Playback advances from frame 60,
then native seek reaches frame 1. Close disables the menu and clears the drawn
frame without changing subtitle data/history.

The related Playback, Media Commands, Workspace, Video Session, Editor, Export,
Timeline Files, Linked Timelines, Dummy Video and Video Aspect gates pass. Media
Commands was rerun after extending its exact selection-mark inventory to include
Overscan. The complete C++ gate runs 2,825 cases: 2,789 pass and 36 existing
conditional skips. Changed C++ files ran clang-tidy with no new owned
modernize/performance findings. Production AegisubGac builds with
`AEGISUB_GACUI_AUTOMATION_TRIAL=OFF` after the native checks.

Logs: `build-gacui/overscan-http-final.log`,
`build-gacui/overscan-related-gates.log` (nine passes and the superseded inventory
failure), `build-gacui/overscan-media-gate.log` (fresh inventory pass),
`build-dir/overscan-full-unit.log`, and
`build-gacui/overscan-production-final-build.log`.

The scene does not establish fractional-DPI or cross-monitor parity, user
clipboard publishing, or every source-format/driver combination. Save/Copy share
the inspected offscreen path, but only native Save PNG is exercised here. The
owned desktop query reports receives_input=false; no actual session lock/unlock
is performed or claimed.
