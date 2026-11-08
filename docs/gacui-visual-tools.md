# GacUI visual tools: first batch
For the current five editing tools, missing tool families and staged follow-up,
see [the current inventory and plan](gacui-visual-tools-next.md). Reusable
sharing and performance lessons are in the
[visual-tools memory](../.github/Memories/visual-tools-shared-port.md).
The first-batch text below remains historical evidence, not the current global
capability list.

The accepted first-batch contract below remains the Drag/rectangular-Clip
baseline. The current Z-rotation/X/Y-scale implementation and its scoped Windows/OpenGL
acceptance are recorded in the
[rotation/scale batch topic](gacui-rotation-scale-batch.md). That narrow
follow-up does not authorize the other deferred tools or certify its new modes
using the historical results below.

## Scope

The workspace places the supported main visual tools in a vertical rail to the
left of the video, following the wx video panel: None, Drag, then rectangular
Clip. The position/move subtool occupies the separate bottom of that rail and
is visible only for Drag. Its icon shows the target conversion, while its
selected state reflects whether the active line has a move. None is the default. Rotation, scaling, vector clip,
measurement, motion tracking, and text-label drawing are outside this batch.

The GacUI host adapts the shared CPU-side `visual_edit::Controller` and ASS
editing helpers. The host retains selection, pointer capture, preview scheduling,
toolbar state, and document-history ownership. The shared editing code owns the
drag and rectangular-clip interaction rules and ASS tag interpretation.

## Shared Drag and Clip commands

`video/tool/drag` and `video/tool/clip` select the existing tool owner and report
radio state from that owner. Configured shortcuts work in the docked and detached
hosts. Selection requires accepted video, no source/keyframe job, a usable
presentation and the visible enabled actual video host; existing shared modal
command guards still apply. Tool selection itself does not require committing
body/timing drafts. `video/tool/cross` remains unknown: None is not established
as an equivalent wx crosshair tool. No default shortcuts or duplicate tool menus
are introduced.

A tool change calls the existing `SetMode`/`Finish` transition. A legal unreleased
preview is finalized as one history transaction before the new mode is selected;
it is not unconditionally cancelled. Existing edit permission/revision rejection
and capture retirement remain in that owner.

`SmallCommandsVisualHotkeysPreserveDraftsAndFinalizePreviewOnce` in the bounded
`gacui_small_commands_smoke` combination checks configured keys and actual rail
state, body/timing preservation, hidden/modal/source-opening guards, a captured
preview with current drawn evidence followed by one exact Undo/Redo transaction,
and detached key routing. This exact stage passed in the final combined
RelWithDebInfo follow-on run recorded in
[small-command verification](gacui-main-toolbar.md#small-command-follow-on-verification).
The switch assertion checks Finish, capture release and one committed revision
before pointer-up; pointer-up must not commit again. Undo/Redo compare the exact
before/after text captured around that transaction. The original
`small-commands-visual.bmp` is retained with the HTTP evidence. The intermediate
visual-command commit was not independently GUI-tested, and earlier visual-tool
results are not used to certify these new command routes.

Preview setup uses the ASS editor's actual smart typing: a leading opening brace
wraps a nonempty selection rather than replacing it literally. This scenario
therefore freezes the actual resulting text and drawn handle before the preview;
it does not certify the helper as a literal-text replacement API. Draft
preservation is asserted separately before that setup, while transaction and
Undo/Redo equality use the resulting immutable before/after values.

## Rendering and input

The visual overlay is part of the existing composited video surface:

```text
BGRA source frame -> selected OpenGL or libplacebo video renderer
                 -> independent OpenGL subtitle overlay
                 -> overscan and immutable visual-tool snapshot
                 -> shared D3D11 texture -> interop unlock
                 -> GacUI parent composition draws the video and controls
```

The video backend preference selects the primary renderer when the surface is
constructed. The subtitle overlay remains on the established OpenGL path. Both
renderer choices retain the parent-composition presentation boundary described
in [Composited Video](gacui-composited-video.md); visual tools add no visible
child window, second swap chain, or normal-path CPU readback.

Pointer input and tool geometry are in the video display's logical coordinates.
The viewport transform accounts for the actual rendered viewport, pan, zoom,
and independently scaled X/Y dimensions. Hit-testing uses the snapshot whose
draw has completed. A pending snapshot is not interactive until the surface
reports that exact snapshot as drawn. The presentation context associates
subtitle packets and visual snapshots with the active frame and interaction.

## Preview, commit, and lifetime

- Pointer motion updates controller-owned draft values. It does not directly
  mutate the committed subtitle document.
- A host timer coalesces draft preview submissions. Preview packets carry an
  interaction identity and immutable tool snapshot through the existing video
  session and compositor.
- Releasing an interaction applies its draft through the document's validated
  visual-edit transaction, producing at most one undoable change. An empty
  draft produces no document history entry.
- Selection changes, document changes, frame changes, viewport changes, tool
  changes, capture loss, and host shutdown are explicit synchronization or
  interaction-finalization boundaries. Stale drafts must not overwrite a newer
  document revision.
- Terminal rendering errors discard preview state without automatically retrying.
  The next explicit frame or subtitle operation restores the committed mirror
  before accepting new packets.
- Native pointer capture and timer callbacks are retired before their owning
  video host dependencies. The video session owns subtitle preview delivery;
  the visual controller does not own the source document or renderer.

The position/move command is available only for Drag when an active subtitle
line exists, editing is allowed, and the displayed snapshot matches the current
presentation context. Toolbar selection is explicit because the XML buttons
disable automatic selection. Tooltip controls remain declared in XML, and
their text uses the host localization service.

## Validation

The registered `gacui_visual_tools_smoke` and
`gacui_visual_tools_compatibility_smoke` scenarios exercise actual native input,
completed snapshot identity, captured pixels, mixed-tag normalization,
style/alignment/margin fallback, selection, undo/redo, stale drafts, capture
loss, source replacement, and subtitle rebinding. The optional
`gacui_visual_tools_libplacebo_smoke` runs the same behavior with the selected
libplacebo renderer and rejects fallback. The document and video-session smoke
scenarios cover atomic edits and preview ownership independently.

The continuous-drag source-upload reuse case specifically requires actual
`libass` with `PremultipliedOverlay`. It switches only that final case and waits
for its new renderer and current frame to be drawn before taking counter
baselines. Earlier provider-neutral cases retain their configured provider.
The shader and forced GL compatibility-pipeline variants still execute all
120 samples, 48 selected rows and incremental-sync/history assertions. GL
compatibility-pipeline coverage is not CSRI coverage: CSRI uses baked frames and
intentionally disables decoded-source upload reuse. The integration retains the
original failed counters rather than treating that intended reupload as a
product regression or relaxing the reuse assertion.

Build the affected application, unit-test, and smoke targets using the existing
build configuration, then run the registered scenarios. Keep generated reports
under the build directory's artifacts area and report the exact tests and
configuration actually run. Historical source-worktree results do not establish
acceptance of a later integration.

A DPI-message case does not establish acceptance across multiple physical
monitors. Captured compositor pixels do not prove physical desktop presentation
or support on every GPU, remote desktop, or non-Windows platform. The native
throughput scenario does not measure end-to-end input latency or independently
prove the timer's coalescing interval.
