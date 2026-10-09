# GacUI native-size rounding boundary

At fractional DPI, `GuiControlHost::ForceCalculateSizeImmediately` preserves a
client size by converting native pixels to integer logical units and back.
For example, 101 native pixels at 125 percent becomes 80 logical units, then
100 native pixels. A layout-only request can therefore shrink the host.

The owned-window capture helper introduced by `feb9b3ae5a` used this API; its
additional two layout phases from `070e221cad` repeated the round trip. The
workspace host/sizing paths introduced in `6395d7cdf5` and `27e545f684` used the
same API, including the later fixed two-pass chrome measurement.

Actual diagnostic evidence exposed a detached host changing by two logical
pixels between F8 and F10: retained output changed from 980x621 to 978x619,
while frame zero, source generation one and playback state stayed unchanged.
The capture was not a passive observation of the source it claimed to compare.

Capture now calculates the composition directly, without setting client size.
Workspace layout recalculation retains the actual NativeSize, calculates the
composition, then restores NativeSize through the native API. Updated minimum
constraints remain active; the UI does not bypass monitor or minimum limits.

Explicit sizing also rounds the native result up by one pixel only where an
inverse conversion would be smaller than the requested logical size. Grow-only
sizing takes the maximum with the actual existing native client size, not its
truncated logical round trip. Monitor work-area clamp remains the final upper
bound. Both fixed chrome-measurement passes retain their original requested
video size.

## Verification boundary

The owned F7 diagnostic resize uses an explicit 807x605 native-pixel client
rather than a DPI-dependent logical request. The Overscan scenario requires
that actual client, a matching rendered canvas and the current drawn frame
before accepting an odd asymmetric letterbox. It still compares same-frame
Off/On viewport and exact 0/1/2-layer color expectations.

Content-anchor verification takes a fresh canvas/rendered-size snapshot after
ordered layout/capture processing and the actual requested pointer position.
It does not substitute normalized full-surface coordinates for a clipped or
integer-rounded IO position, and retains the two-source-pixel anchor threshold.

Final accepted native runs:
- `build-gacui/artifacts/gacui-automation-video-overscan-http-6efb826d66604a77b9362af4fe51f498`
- `build-gacui/artifacts/gacui-automation-video-pan-http-f8d40b1717034fee8cd65a34bfcc72f1`

Both scenes pass with normal exit. The primary reviewer inspected original
Overscan captures 13/14 and pan captures 4/11/12: the Off/On pair retains host,
black-bar and transport geometry; the rounded two-layer mask stays inside the
video area; anchored zoom, detached pan and resize reset have no visible
residual pan. These images support the covered geometry, not every DPI.
The 15-target aggregate is recorded in
`build-gacui/media-recent-accepted-native-gates.log`; full C++ results are in
`build-dir/media-recent-final-unit.log`. No arbitrary DPI or cross-monitor
matrix, active lock/unlock test or global desktop input is claimed.
