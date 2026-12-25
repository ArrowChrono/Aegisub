# Motion tracking

Choose **Plane editing (Perspective and Motion Track)** to adjust a single subtitle. The current outline
is selected on entry. Use **Redraw** to replace it or **Reset outline** to restore
it. Tab and Shift+Tab cycle handles. The arrow keys move the selection, Alt uses
the large step, and Shift moves by 0.1 video pixels. Hold Z to magnify or H to
hide guides. **Advanced** controls the tag policy, precision and held edge.
Apply uses the verified outline from the generated tags.

Choose **Add tracking** to sample motion without moving the subtitle. Pause within
the selected lines, draw a rectangle over textured detail and select **Start tracking**.
To follow a tilted plane, hold Shift and drag a corner or edge handle of the
sampling rectangle. Once reshaped, drag its handles directly. The region must
stay convex. Drag inside to move it, or draw a new rectangle to clear the mask.
Changing the ROI fields in Settings also selects a rectangle. Tracking samples
only the selected region. Editing it leaves subtitles and document undo unchanged.
The first track uses the edited text corners as its layout. Click the text or sampling
rectangle to switch objects. Use **Adjust text** or **Select region** when they overlap.
The video canvas accepts Enter to apply the verified result. If an outline cannot
be written, drag its corners back or press Escape to discard the rejected edit.
Changing the layout reuses the track. Cancelling a new analysis keeps the accepted track.
Use **Suggest region from text** in Settings to start from the visible outline
when its bounding box fits inside the frame and the sampling size limits.
Choose textured detail on the same plane and adjust the rectangle as needed.
Changing the model or direction disables Apply. Choose **Restore last track**
to restore both settings without analyzing again. Adjusting the sampling
rectangle leaves the previous results available.

Before applying a track, choose **Follow track → Static only (whole line)**
to use the current tracked outline as a static draft for the active line.
Choose a visible frame with a valid pose. Static write restrictions still
apply to moving or animated subtitles. Switch back to **Follow track** to
recover the tracked layout without writing either draft. Only one line can
have a static draft at a time. Return that line to **Follow track** before
applying the group. Once the group has been published, its output rows stay
bound to the original track.

Open **Settings** for precise coordinates at the displayed frame, output mode,
precision, smoothing and debug export. The track belongs to the project window
and survives closing settings and switching tools. Edits to the original text or style
refresh the layout automatically. If binding fails, select the original lines
and choose **Update layout**. Select a bound line to apply the group.
Changed endpoints must stay inside the tracked range. On a one-way track,
the untouched prefix or suffix can remain outside that range.
Before editing, select **... → Fit new text to the previous outline** to
retain the previous box when both versions can be measured. Leave it unchecked
to use the new text metrics. Review the resulting outline before applying.
Replacing the video or changing the timecode mapping clears the track.

Use **Try tracking** in Settings for a short test of the selected region. It
samples up to 12 frames on either side of the displayed frame, stopping at
fixed frames and scene boundaries without replacing the accepted track. The trial checks the selected model and suggests changes
when the seed has too little contrast, edges run mostly in one direction, or too few samples remain visible.
It never changes the model automatically. Loaded keyframes serve as conservative
scene boundaries for trials and repairs. Check the keyframe list first if it
includes encoding keyframes within a shot.

After tracking, **...** opens Settings and the actions that did not fit in the
strip. **Previous issue** and **Next issue** seek to holds and coverage gaps.
An interior loss can hold the preceding pose only when tracking succeeds again.
Uncovered endpoints prevent Apply.

**Adjust text** edits the active bound line. The blue outline shows the editable
target in the displayed frame. Dragging it changes the reference layout across
the track. A rejected target remains editable and disables Apply. Escape restores
the last accepted layout.
**... → Use this frame as the line reference** places
the original layout at the current pose for that line. Hold H to hide guides.
**Select region** returns to sampling without moving
the text. **Reset layout** clears the active line’s reference layout edit. A line without a
measurable outline can only show a position preview.

**Lock view** is available for paused OpenGL video when the composited scene
cache includes subtitles. It maps the preview to the original seed and maps
the pointer back to the video. Playback, native D3D11, separate subtitle passes
and frames without an invertible pose use the ordinary view. The image and
handles also return to ordinary view if the projection crosses the camera
plane anywhere on the canvas, including the black bars. Locking the view
does not change the sampled pixels or the ASS output.

Choose **Repair range** and set two fixed frames. Drag an orange handle on an
interior frame. Offsets interpolate in the reference plane by frame timestamp.
Hold C to compare against the uncorrected track. On frames where comparison
is unavailable the regular guides remain visible. The range must stay visible
without holds. **Undo repair** discards the last
repair independently of document Undo. Each line supports one fixed range with
multiple interior keys. Choose **Whole track** to leave repair mode.

For a shared plane choose **... → Retrack range** after setting the range.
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
Similarity constrains the shape to rotation and uniform scale. On mostly flat
patches, moving edges can be mistaken for occlusion. Similarity fits these edges
before rejecting outliers and checks any coarse proposal against the same
full-resolution samples as the prior. The search
crop expands with the last accepted shape. All three models need texture and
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
residual. A static fade holds the last accepted position until recovery.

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

Compact, Exact and the other output options reuse the same Analyze data, including
after Apply. Switching an output option lets you preview or apply again without
retracking. Each Apply builds from the subtitle lines captured at Analyze and
replaces the previous output, so motion and event splitting do not accumulate.
Manual changes to original lines, their styles or script settings invalidate
the output until you update the layout. This includes styles referenced by a reset in
only one standard renderer, and nested resets read by the geometry preview.
For example, changing Alt invalidates a preview of `\rMissing((Alt))`
even though both standard renderers use the name `(Alt`. The snapshot
retains both dependencies. Neither spelling grants permission to rewrite the reset.
Undoing an Apply also requires a fresh analysis.
An explicit Analyze after Apply starts from the currently selected subtitle lines.

## Debug data

After Analyze, **Export debug data...** saves a single versioned JSON file without
changing the subtitles. Export before or after Apply: it retains the original
Analyze-time selected lines, not the generated replacement events, and includes
the current apply settings and cached plan. Version 2 also records per-line
layout matrices, repair offsets, held ranges and planar quality measurements. Changing the model/direction
or editing the source requires a matching valid analysis, just as for Apply.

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

The same coverage rule applies to every model: a failed gap bounded by good samples
holds the previous good pose; missing coverage at either end prevents Apply. All
selected lines are planned before mutation, and more than 100 generated events
requires the existing event-count confirmation.
