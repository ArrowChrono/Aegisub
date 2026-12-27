# Sharing appearance measurements with Align Video

Translation and Similarity tracking share measurements with Align Video and Auto Blur.

## Existing contracts

- [Align Video](../src/align_video/scan.cpp) probes a selected area for timing
  boundaries. Its [ramp fitter](../src/video_analysis/visibility.h) consumes weighted
  observations ordered from outside the event toward a visible plateau.
- [Translation](../src/plane_edit/translation_backend.cpp) already measures
  visibility, holds a position through a fade and controls template refresh.
  [Motion Track](../src/motion_track/session.cpp) shares the plateau detection
  in [video_analysis](../src/video_analysis/visibility.h) and uses
  `FitVisibilityCurve` to estimate fade intervals. Other motion models can
  compensate for exposure during registration without producing fade intervals.
- Both fade fits use the same robust loss and cut comparison. Align Video
  permits one mixed exposure at a cut. Tracking fits nonlinear visibility
  curves at frame indices.
- [Planar registration](../src/plane_edit/registration.cpp) and [automatic blur
  measurement](../src/video_analysis/blur_measurement.cpp) share weighted
  [intensity statistics](../src/video_analysis/photometric_moments.h) for
  contrast gain and correlation. Each consumer sets its own texture and gain
  limits. Translation and Similarity can both use the Auto Blur estimator.
- [Apply planning](../src/motion_track/apply_plan.cpp) can write detected fades
  and scale an authored blur radius with geometric growth. A change in geometric
  scale alone is no evidence of optical blur.

## Translation and Similarity defocus

The worker takes a 64 by 64 patch at the center of a rectangular seed and
keeps it separate from the motion template. After registration, Translation
reads the matching patch on the integer pixel grid. Auto Blur fits the residual
translation and additional Gaussian width. Only a reliable fit within two
pixels of the accepted position contributes. With a valid reference, template
refresh requires a sharp measurement. Tracking can continue without a usable
blur reference.

Similarity samples the observed patch in the seed coordinates with cubic
interpolation, then converts the fitted width to storage pixels using the
measured zoom. The registration templates help find the pose and are never
used as a substitute for a successful Auto Blur measurement. In Exact output,
if geometric effect scaling is enabled, the planner combines the optical
increment with the scaled blur of each part.

The debug bundle stores `defocus` in video pixels per sample. Negative values
mean unmeasured. Reseeding clears measurements from the previous reference.
Interval repairs discard measurements inside the replaced interval because
their anchors may have different focus. The planner uses Auto Blur's scale,
curve fitting and ASS readback for each covered event at its rounded start and
end. It checks the original line for conflicts before writing a curve to any
split part. Both preview and publication use that plan.

## Proposed extension to affine and perspective planes

Keep the decoder, search direction and pose solver in Motion Track. Run a shared
measurement on the worker after proposing a pose and before accepting a template
update. Borrow the current subtitle-free analysis pixels. Preview zoom, camera
stabilization, layout corrections and renderer selection must have no effect.

1. Choose textured support inside the seed ROI. Keep an immutable, well-exposed
   reference beside the adaptive tracking template. Use the same support in
   both directions. Reject an unreliable reference and retain existing tracking.
2. For each reference-grid point, use the seed-to-current homography to sample
   the source once. Check the entire footprint, including interpolation taps.
   A crop boundary, invalid projection or insufficient support produces a missing
   observation. Never pad with black. Sample a sharp reference through the same
   local scale and filtering as a control. If the footprint varies too much for
   one blur width, reject the measurement or use smaller independent regions.
3. Feed paired 64-by-64 luminance patches to
   [`Reference::Measure`](../src/video_analysis/blur_measurement.h). Preserve
   its gain, width, residual displacement and failure reason. Store only frame,
   exact presentation time, pose confidence, visibility, calibrated extra width,
   support and validity in the immutable track result. Keep unknown distinct from
   zero visibility and zero blur. Correct resampling bias in variance space only
   after calibrating the width estimator on sharp synthetic warps. Convert to
   storage pixels before applying script scale.
4. Require consistent support and small residuals for a blur estimate. Directional
   smear, occlusion, disagreement across patches and large registration residuals
   invalidate blur. Gain alone cannot distinguish exposure from a fade. Require
   temporal evidence and compare foreground contrast against its surroundings.
   Preserve the translation backend's existing low-visibility probe when the
   patch fit fails. A held or predicted pose cannot establish recovery by itself.

## Use the measurements in two stages

**Tracking.** Start by recording observations alongside the existing translation
results. Compare failures, recovery frames and template hashes before enabling
any new decisions. Freeze template refresh on unreliable frames. Let each solver
retain its own acceptance limits, search budget and stop conditions. Reacquire
against the clean reference and resume adaptation only after a geometrically
verified match. Expose held and missing intervals on the existing timeline.
Recompute affected observations on retrack, including the adjacent plateau
windows. Discard cancelled or stale generations with the corresponding poses.

**Effects.** Keep fade and defocus independent. Enable each detected effect
for the new track and let the user disable it before applying. Use the existing
plateau helpers to qualify each endpoint. Compare `FitRamp` with the existing
visibility fit on the same observations before choosing a shared estimator.
For the trailing edge reverse the samples and reflect their timestamps to keep
time increasing. Convert the selected anchors back to source time. Never take
the union of two fits or extrapolate through missing evidence.

Use [`BuildCurve` and `PreviewCurve`](../src/video_analysis/auto_blur.h) for
supported blur samples and their coverage. Apply geometric growth once to the
authored base, then compose only the calibrated optical increment. Leave gaps
outside supported interpolation unchanged. A conflict with authored `\fad`,
`\fade`, animated alpha or blur requires explicit replacement. Otherwise keep
the conflicting effect and report it per line. Preserve timing across splits and
round only at the ASS boundary. Build one validated plan for preview and Apply
tracking. A mode switch, measurement or cancelled preview never writes the file.

## Acceptance checks

- Replay translation, similarity, affine and perspective transforms with sharp
  detail, zoom alone, known defocus, exposure steps, fades, motion smear, partial
  occlusion and recovery. Check pose error, template contamination and false
  effects against ground truth. A sharp zoom must not introduce blur.
- Exercise both directions, variable frame times, partial ranges, repeated frames,
  weak references, cancellation and retracking. Compare the existing translation
  results and Align Video timing with both effects disabled.
- Compare rendered preview and applied lines at event boundaries, split points
  and recovery frames. Verify manual animation protection, multi-line selection,
  one-step undo and identical observations across display backends.
