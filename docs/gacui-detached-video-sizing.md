# Detached video sizing

Detached autosize keeps the requested video region separate from transport,
seek, status and zoom controls. Manual resize continues to report live aspect-fit
zoom; docked reattachment restores the specified docked zoom. Width and height
are not persisted beyond the wx position/maximized-state contract.

The host-sizing implementation introduced by `27e545f684` added only six units
to requested width and used `videoContent.GetCachedMinSize().y` as control height.
That minimum did not include the actual layout chrome. A native trace showed
cached height `20`, while real client-minus-display height was `107` at a wide
layout and `135` after Flow controls wrapped at a narrow width. Consequently
successive AR changes shrank video height `360 -> 273 -> 158 -> 43`. Actual
horizontal chrome was `24`, not `6`.

The correction measures complete display bounds in the same logical units as
client size. Two fixed layout/resize passes first establish target width, then
measure its width-dependent chrome and satisfy the original captured video
target. Both passes retain that target, and both use the existing monitor clamp.
There is no unbounded convergence loop, no cached-minimum approximation, and no
global replacement of live zoom with docked zoom.

The detach transition also restores the saved specified zoom before emitting its
initial size request, after layout-extension events can change the fit readout.
Subsequent AR/zoom changes still use current effective zoom, preserving the
existing free-size behavior.

Fresh native AR evidence retains height `360` through `5.0`, `4:3` and
`853x480`, with video regions `1800x360`, `480x360` and `640x360` respectively.
The detached original capture shows the complete video and fixed controls.
Artifacts are under
`build-gacui/artifacts/gacui-automation-video-aspect-http-47a9c05a41d5476487bc4ffafcf3c9ea`.
Related media sizing scenes also preserve source/decode/history authority.
This does not remove legitimate fit reduction when the screen cannot contain the
requested region, or claim additional monitor/DPI coverage beyond those scenes.
