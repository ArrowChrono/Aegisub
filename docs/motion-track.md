# Motion tracking

Choose **Motion Track** to draw a sampling region or resume the current track.
For a static four-corner edit, choose **Measure → Static perspective**.

To leave Motion Track and keep the result for later, switch to the Standard
visual tool (default **A** with video focus). To release the entire group,
choose **End tracking** at the end of the strip and confirm. This discards
the track, layout and repairs and returns to sampling. It keeps the current
subtitles, including any changes already applied.

## Static perspective

The blue outline with square handles belongs to the active line.
Use **Redraw** to replace it or **Reset outline** to restore
it. Tab and Shift+Tab cycle handles. The arrow keys move the selection, Alt uses
the large step, and Shift moves by 0.1 video pixels. Hold Z to magnify or H to
hide guides. Dragging previews the subtitle. Escape cancels a drag. Delete clears
the outline for redrawing. With focus on the canvas, Undo steps through draft
edits. Choose **Apply** to write the verified result to the active line in a
single document undo step. Invalid shapes stay editable.

Choose **Fit text** or **Keep font size** and a tag policy on the strip. Changing
these options recalculates the edited target. **Auto simplify** uses the simplest tags
that meet the tolerance. **In-plane only** preserves the perspective angles and allows position,
scale, shear and rotation changes. **Best fit** skips simplification and edge holds.
Set precision and shape tolerance in **Preferences → Visual Tools**. The requested
corners stay editable even when the rendered subtitle can only approximate them.

Drag a subtitle edge near a strong line or a corner near the intersection of two
edges. A ring marks a snap. Ctrl-click (Command-click on macOS) a corner or edge
to snap once without dragging. A weak match leaves the handle in place. Use the
arrow keys to fine-tune the selected handle.
Shift axis locking and Ctrl (Command on macOS) symmetric dragging bypass snapping.
Alt-click an edge to keep its two endpoints aligned during fitting. For example,
hold a sign’s top edge so the bottom absorbs the fitting error. You can still drag
the held edge. Repeat Alt-click to release it. Snapping uses the presented frame without subtitles. For native video or
baked subtitles, the tool requests a clean BGRA image for the drag. If the
presented frame cannot be matched to the editing coordinates, drag manually.

## Motion Track

Motion Track starts with a dashed green sampling region and round handles. Pause within
the selected lines, draw a rectangle over textured detail and select **Start tracking**.
To follow a tilted plane, hold Shift and drag a corner or edge handle of the
sampling rectangle. Once reshaped, drag its handles directly. The region must
stay convex. Drag inside to move it, or draw a new rectangle to clear the mask.
With the video focused, press **Delete** to clear the region. Draw a new one to
re-enable analysis. Clearing the region keeps any accepted track and its repairs.
Before tracking, the toolbar shows the region’s origin and size. Tracking samples
only the selected region. Editing it leaves subtitles and document undo unchanged.
Analysis selects **All frames**. A dashed path follows the active subtitle from
start to finish. The white dot, editable box and hit targets follow the current
output preview, including jitter reduction and the selected motion channels.
A stationary line has only a dot. Switch to **Region** to see the tracked
feature’s path instead.
When the plan is ready, the video renders a copy of the tracked subtitles. Seek to
inspect the movement. Releasing a layout drag updates the preview across the track.
The original lines stay intact until **Apply tracking**.
Choose the editing object on the strip. Clicking the other outline leaves the selection unchanged.
In **Text box**, Enter applies the verified track to the group. If an outline cannot
be written, drag its corners back or press Escape to discard the rejected edit.
Changing the layout reuses the track. Cancelling a new analysis keeps the accepted track.
Choose textured detail on the same plane as the text. For position-only tracking,
**Template refresh** on the sampling toolbar lets the tracker update its reference
as the appearance changes.

For a pan with zoom, choose **Similarity**. It measures position, uniform
scale and in-plane rotation together. In **Text box → Output settings**, leave
**Follow scale** on and turn **Follow rotation** off to keep the original
lettering angle. Both switches default to on and can be changed independently
without tracking again. They also control how the offset from the tracked
center moves. **Position only** has no measured scale or rotation to enable.

For a fade, choose **Position only** and start on a fully visible frame. Use
**Two-way** to detect both ends. When a ramp is detected, **Write fade tags**
turns on for that result. Check the preview before applying. This replaces
existing fades and eligible leading alpha animations on the tracked parts.
A single event can use `\fad`. Split events use local `\fade` ramps where needed.
Turn the option off in **Output settings** to keep the authored fade.

For a focus change, start on a sharp frame. Draw a rectangle at least 64 by 64
video pixels with textured detail in the center. **Defocus** starts on for
**Position only** and **Similarity**. Each analysis uses its own reference frame.
Poses retained from an earlier reference and interval repairs have no new
defocus measurements.

When a change is detected, the preview follows it. Toggle **Follow defocus** in
**Output settings** to compare with the original blur without tracking again.
Only **Apply tracking** writes the result. The effect combines with a uniform
initial `\blur` value. On bordered text, a single ASS layer blurs the outline.
For a soft fill too, enable **Blur fill and outline separately (create two layers)**.
The tracked portion of each affected bordered row gets a matching borderless fill.
It sits one layer above the outline when safe, or immediately after it on the same
layer to preserve stacking. Borderless rows stay single. Disable this option for
box styles, karaoke or conflicting border, shadow or alpha changes.
If a line has animated or local blur or a style reset,
turn off **Follow defocus** to keep those tags. Low texture, large focus changes
and motion smear can prevent reliable measurement. Missing frames use the
original blur.

Changes to the sampling region, model or direction apply to the next analysis.
The status names the accepted model and direction while new choices are pending.
Choose **Reset choices** to restore those two controls. Switch back to **Text box**
to edit, export or apply the accepted result.

Choose **Measure → Static perspective** on a tracked frame to try a temporary
outline at the current pose. Bound rows have a red outline and accept draft
changes only. Returning to **Motion Track** discards that temporary draft.
To remove one line, focus the video in text layout and press **Delete**, or
select a group member and choose **Text box → More actions →
Remove current line from group...**. The command stays first in the menu. It
requires a current layout, no temporary edit and an unpublished group. Removing
a line returns to sampling and leaves the subtitle text unchanged. Removing the
last line ends tracking. After Apply, a line can span several output events.
**Delete** on a bound text box then asks to end tracking for the entire group,
just like **End tracking**. The applied subtitles stay in the document.

Use the result toolbar to smooth positions over up to 15 frames on each side
for position-only tracks. **Reduce jitter** smooths position in both Compact and
Exact output, after any position smoothing and before fitting events. On Similarity
tracks it also smooths the enabled rotation and scale. The five-frame filter
accounts for sustained acceleration during pans and zooms. The preview updates immediately.
If visual tools auto-hide, move back over the video to see the updated path.
Switching modes keeps your preferences. Narrow windows move
secondary controls into **More**.
**Output settings** controls compact or exact output,
precision, effects and fades. Changing output settings rebuilds the subtitle plan
without analyzing the video again. **Apply tracking** writes the tracked group.
The track belongs to the project window and survives closing settings and switching tools.
Edits to the original text or style
refresh the layout automatically. If binding fails, select the original lines
and choose **Update layout**. Select a bound line to apply the group.
Changed endpoints must stay inside the tracked range. On a one-way track,
the untouched prefix or suffix can remain outside that range.
Before editing, select **More actions → Fit new text to the previous outline** to
retain the previous box when both versions can be measured. Leave it unchecked
to use the new text metrics. Review the resulting outline before applying.
Replacing the video or changing the timecode mapping clears the track.

**More actions** (or **More** on a narrow strip) includes actions that do not fit.
**Previous issue** and **Next issue** seek to holds and coverage gaps.
Inside the tracking range, missing and failed frames hold the previous valid
pose. A leading gap uses the first valid pose. Amber on the timeline marks
these holds. Check them in the preview before confirming Apply. No pose can be
borrowed from outside the tracking direction. A track with no valid pose or an
invalid sample cannot be applied.

**Text box** edits the active bound line. The blue outline shows the editable
target in the displayed frame. Pause on a tracked frame and choose the scope of the edit.

- **All frames** moves or reshapes the line across the track when you drag the box.
  Drag its white dot for a one-frame correction without switching scope.
- **This frame** confines box, corner and dot drags to the displayed frame.
  Pause on the problem frame, select **This frame**, drag the box into place,
  then step back and forward to check the neighbors. You can also adjust a held
  frame. **Undo repair** removes the last correction. Use **All frames** to
  leave the single-frame scope. **Apply tracking** writes the resulting group.
- **Repair** interpolates edits between fixed frames. The white dot also
  follows the range while it is selected.

Drag the border or corners to reshape the box. A rejected target remains editable and disables Apply. Escape restores
the last accepted layout.
**More actions → Use this frame as the line reference** places
the original layout at the current pose for that line. Hold H to hide guides.
**Region** shows the original subtitles while retaining the layout. Choose **Text box** to return. **Reset layout** clears the active line’s reference layout edit. A line without a
measurable outline can only show a position preview.

**Lock target view** moves the whole paused image, subtitles and editing handles
together so the target stays fixed at its reference position. Drag normally to edit in this view. **Restore view** returns
to the original camera motion. Both OpenGL renderers (including separate
subtitle passes) and native D3D11 support this preview. OpenGL needs its
scene cache. Playback and frames without a valid projection across the whole
canvas, including black bars, use the ordinary view. Locking the view never
changes the sampled video, exported frames or ASS output.

To correct just part of the motion, drag across the tracking timeline or choose
**Repair** and set two fixed frames. On an interior frame, drag the white
dot to move the line or an orange diamond to adjust a corner. Offsets interpolate
in the reference plane by frame timestamp and leave both endpoints fixed.
Loaded keyframes act as scene boundaries for range edits and retracking.
Use Exact output to avoid compact fitting error.
Hold C to compare against the uncorrected track. On frames where comparison
is unavailable the regular guides remain visible. The range must stay visible
without holds. **Undo repair** discards the last
repair independently of document Undo. Each line retains its previous keys when you select another range.
The new endpoints keep their existing offsets. Choose **End repair** to leave repair mode.

For a shared plane choose **More actions → Retrack range** after setting the range.
Both endpoints seed independent analyses. The tool compares their predictions
at the bound corners and rejects excessive disagreement (default 1.00 px).
It offers the entire direction with smaller closure error, preferring forward
on ties. Confirming replaces only the interior samples after checking the
subtitle plan. Cancellation or failed validation keeps the previous samples.

## Measuring tracking work

Run the [native tracking scenario](../tests/gui-automation/visual-tool-input-contracts.md) with `--track` and inspect the `video_ui_duration` events in the profile's `trace.ndjson`. `motion.decode_crop` measures the frame read and grayscale conversion inside the provider batch. Forward steps and the seed convert only the requested region. Backward steps decode up to 32 frames in ascending order with a 64 MiB grayscale budget. The reader reserves room for the largest predicted crop, template, pyramid levels and previous translation match before sizing the window. If fewer than two frames fit, tracking reads each crop directly. Decoder scratch space and solver allocations are separate.

The tracker crops buffered frames in tracking order using the latest prediction. Add `motion.window_crop` to include this work in the decode and crop time. `motion.registration` times each tracker step, and `motion.batch_publish` includes merging the batch and publishing its snapshot. `motion.plan_and_projection` covers plan construction and outline readback. Use `video_display.render` for display costs. The phases run on different threads and can overlap.

In the 24-frame stationary texture scenario, the initial analysis produced 24 reads and 23 tracker steps. After the first plan, dragging the text, resetting the layout and updating the translation produced three more plans and no further tracker steps. This short run does not establish long-sequence scaling.

## Synthetic comparison

The development comparison used the analytic homography and texture in
`tests/tests/motion_track_planar.cpp`, a 64×48 template, 12 frames and three
repetitions per run. Three alternating baseline/candidate pairs ran on Windows
with MSVC x64 /O2. Each trial used the seed pose as the initial estimate.
Times below are the median of the three per-step means, including amortized
reset and corner scoring. P95 is the largest of four corner errors per
successful frame, in storage pixels. A false success exceeded 1 px.

| Experiment | Successful steps / 36 | False successes | P95 (px) | Time (ms) |
| --- | --- | --- | --- | --- |
| Prepare samples and statistics in Reset | 36 → 36 | 0 → 0 | 0.020 → 0.020 | 3.46 → 4.65 |
| Coarse translation search with a 12 px initial offset | 18 → 36 | 0 → 0 | 0.017 → 0.020 | 11.34 → 3.27 |
| Exclude the known rightmost 9 columns under occlusion | 36 → 36 | 33 → 0 | 7.940 → 0.123 | 7.54 → 6.98 |

The coarse pass sampled every fourth pixel at two-pixel displacement intervals
before full-resolution refinement. The exclusion experiment knew where the
occluder was. These are repeated synthetic inputs. The shipping tracker keeps
its existing strategy pending independent annotated footage and timing data.

## Models

| Model | Motion |
| --- | --- |
| Translation | Horizontal and vertical movement, with subpixel refinement |
| Similarity | Translation, in-plane rotation and uniform scale |
| Affine | Translation, rotation, shear and independent horizontal/vertical scale |
| Perspective | A planar homography: perspective deformation of all four ROI corners |

Similarity, Affine and Perspective align a grayscale reference patch using inverse
compositional Lucas–Kanade. A reliable motion prediction is refined at full
resolution. Otherwise a coarse translation search and up to three pyramid
levels help recover larger displacements. The fit compensates for changes in
contrast and brightness and downweights occluded regions. The final check
resamples the full template support, including blocks excluded from the fit.
Similarity constrains the shape to rotation and uniform scale. It uses recent
motion to start the search. To detect a sudden stop, it compares the refined
prediction with the last measured pose using all visible samples. Rotation
and scale limits refer to the last accepted pose. The tracker measures each
corner's correction from the pose used to start the search. A missed frame
interrupts extrapolation.

For rectangular regions, the tracker also compares the same sampled points
at several reference blur widths. This protects edges during a focus change
even with **Defocus** off.
Only the separate optical measurement can change the subtitle blur. On mostly flat
patches, moving edges can be mistaken for occlusion. Similarity fits these edges
before rejecting outliers and checks any coarse proposal against the same
full-resolution samples as the prior. The search
crop expands with the predicted shape. All three models need texture and
sufficiently small changes between adjacent frames.
They do not recognize object identities, estimate 3D depth, or follow independent
objects within one ROI. Severe occlusion, an invalid projection, or an excessive
jump fails the frame.
Three consecutive failed frames stop that direction. Forward and backward passes
have independent motion priors. A one-way run checks coverage from its seed
toward the selected endpoint. Continuing it keeps previously tracked frames.

Translation searches up to three grayscale levels by normalized correlation,
then refines the peak with the same solver constrained to horizontal and vertical
motion. Only Translation supports template refresh, duplicate-frame handling
and fade detection. Exposure changes on a moving target use the compensated
residual. A static fade holds the last accepted position until recovery. Scaling an existing
`\blur` tag with the text does not measure video defocus. See [appearance measurements](motion-track-appearance.md) for how the two effects differ.

## ASS output

Exact writes a static pose for each frame and merges adjacent identical output.
Compact fits motion in actual video time, including variable-frame-rate timecodes.
Its error setting is measured in video pixels, independent of PlayRes. The default
is **1.00 video pixel** under **Allowed deviation (px)**. Existing saved
Compact error values are retained; upgrading does not reset them to the new
default. Position and pose interpolation are checked separately for
Translation/Similarity. Full geometry interpolation is checked by evaluating the
generated ASS at every tracked frame and measuring the projected geometry in video
pixels.
Compact animation windows use ASS's serialized centisecond event times. If the
selected position precision cannot meet the error budget, Apply rejects the plan
and requests more position decimals or a larger Compact error.
Position decimals also controls full geometry position tags and Compact move
endpoints. Other pose channels keep the precision needed by the geometry solver.
Exact merges positions only when they serialize identically at the selected
precision. Confirming a change to output settings rebuilds the preview.

Position fitting first tries a least-squares single `\move`. If that candidate
exceeds the maximum per-frame error, a bounded feasibility search tries other
endpoints before splitting the run. A feasible single segment takes priority
over a smaller least-squares loss that would still require multiple events.
Candidates must meet the same video-pixel error budget with coordinate-rounding
reserve, and the output still passes the final serialized ASS position check.
The search never crosses tracking-gap hold boundaries or relaxes the budget;
it does not guarantee a global minimax solution or find every feasible segment.

For Similarity, position fitting determines event boundaries. The initial pose
fit uses a 0.05-degree rotation tolerance and 0.05 ASS percentage-point scale
tolerance. If that fit needs multiple `\t` ramps, Compact also tries a single
linear or accelerated transform against the subtitle's measured geometry. Nearly
constant channels can remain static. This simplification is accepted only when
the **combined** position, rotation and scale error stays within Compact error
in video pixels at every visible tracked frame, using the serialized ASS values
and event clock. It does not independently give each channel the full budget.

Text simplification requires a font measurement provider; drawings can use their
intrinsic bounds. Mixed font/size runs, unavailable measurements, recovered text controls or
charsets, disputed brace blocks and layouts which could wrap during the
tracked zoom retain the initial strict pose fit. A homogeneous named reset
can still be measured when no other layout restriction applies.
That fallback keeps its separate position and pose tolerances; it is not a new
combined-pixel guarantee. If a single transform cannot meet the geometry budget,
multiple `\t` ramps stay in the same event rather than splitting the subtitle
for pose curvature alone. Nonlinear position paths and coverage boundaries can
still require multiple events; full geometry output retains its separate rules.

Select a group member to apply the same track again, with or without changes
to the outline, frame corrections or output settings. Each Apply builds from
the lines captured at analysis and replaces the previous output, so motion
and event splitting do not accumulate.
Manual changes to original lines, their styles or script settings invalidate
the output until you update the layout. This includes styles referenced by a reset in
only one standard renderer, and nested resets read by the geometry preview.
For example, changing Alt invalidates a preview of `\rMissing((Alt))`
even though both standard renderers use the name `(Alt`. The snapshot
retains both dependencies. Neither spelling grants permission to rewrite the reset.
Undoing an Apply also requires a fresh analysis.
An explicit Analyze after Apply starts from the currently selected subtitle lines.

## Debug data

After tracking, **Export...** on the toolbar saves a single versioned JSON file without
changing the subtitles. Export before or after Apply: it retains the original
Analyze-time selected lines, not the generated replacement events, and includes
the current apply settings and cached plan. Version 2 also records per-line
layout matrices, repair offsets, held ranges and planar quality measurements.
Export uses the model and direction of the accepted track. If the source changes,
update the layout before exporting.

The file contains the selected subtitle text, referenced styles and font names,
rendering script settings, every tracking sample and transform, reference/domain
metadata, exact CFR/VFR frame mapping, and plan output or failure diagnostics.
Video/audio, project file paths, unrelated dialogue, attachments and unrelated
script metadata are not collected. This is **not anonymized subtitle content**:
review the JSON before sharing it. The save location is chosen explicitly.

For offline debugging, `ReadMotionTrackDebugBundle` reconstructs an owned ASS
source plus `ApplyPlanInput`; passing its `file`, `targets` and `input` to
`BuildApplyPlan` replays planning without decoding video. Its `exported_plan`
provides the original output for comparison. Geometry-aware Similarity Compact
and full-geometry replay need equivalent fonts and the same text-extents provider
when the capture used platform font measurement. Without a provider, Similarity
keeps the strict scalar fit and may emit more transforms. The package does not
embed fonts or measurements. Bounds residuals describe projected geometry, not a
pixel-by-pixel comparison of rendered alpha masks.

## Geometry and source effects

Affine and Perspective compose the tracked map with the subtitle's existing
geometry. They can write position, scale, shear and all three rotation tags. The
existing perspective solver evaluates PlayRes, LayoutRes, alignment and the source
geometry before choosing a representation; a result outside the error budget
rejects the complete apply plan.
Vertical font faces retain the renderer's semantic base rotation while the
remaining transform tags follow the tracked plane.

The [geometry source reader](../src/ass/geometry_source.h) identifies pose channels, origins and clips, including malformed or escaped attachments. Routing only needs the channels. Rewriting also requests the original argument ranges, drawing scale, coordinates, animation scope and any parse failure. Motion Track decides which solver to use and whether it can preserve those attachments.

Static `\org`, rectangular `\clip`/`\iclip`, and vector clips follow the motion.
Rotated, sheared or perspective rectangles become vector paths. Drawing scales
are respected. Affine transformations preserve cubic curves; perspective curves
are subdivided with a bounded approximation error. Absolute clip paths and moving
origins cannot generally be animated by ASS, so Compact retains static segments
where needed. It may therefore produce as many events as Exact.

Full geometry apply currently requires static source geometry. Geometry animations,
animated clips, unsupported mixed text/drawing runs and ambiguous clip conversions
are rejected with a diagnostic, rather than partially rewriting a subtitle. The
font measurement and drawing restrictions of the perspective tool also apply.
Similarity also checks rotation and scale across visible text runs: different
per-run geometry is rejected instead of replacing it with one uniform transform.
Other supported local styling and resets with matching geometry retain their scope.
Disable smoothing, trajectory stabilization and border/shadow/blur scaling when
using full geometry apply; the established Translation/Similarity path retains
those options for subtitles without additional absolute or perspective geometry.

Standard source `\fad`/`\fade` and color/opacity `\t` animations keep their original
event timeline when output is split into new events. Implicit transform durations
are made explicit before the split; supported acceleration values are preserved.
The ASS core resolves paired -1 fade endpoints against the source duration.
It exchanges reversed move times and keeps transform times in source order.
Tracking checks which animations it can preserve before shifting those windows.
Nested or unsupported animations and karaoke must be made static before applying
tracking. Unsupported forms reject the complete plan with a diagnostic.

All models use the same hold policy in Motion Track. The planner checks all
selected lines before changing the document. Output over 100 generated events
requires an additional confirmation.
