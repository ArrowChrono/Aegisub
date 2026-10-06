# Easy-layout colour form trial

The GacUI 1.5.0.0 colour form uses the predefined `ez` namespace for its ten
numeric spinners: RGB, HSL, HSV and decimal alpha. Each spinner replaces two
nested authored tables with one two-column, two-row `ez:Layout` grid. The
text field spans both rows; a fixed 16-DIP column contains the two equally
weighted arrow buttons.

This removes 140 lines of repetitive XML without moving layout construction
into C++. Existing control names, control types, fonts, bindings and keyboard
handling remain unchanged. Resource initialization builds the layout; the
controller does not call `BuildLayout` or replace the controls.

## Layout boundaries

Each independent spinner explicitly sets `Padding="0"` and `Border="false"`.
The easy-layout defaults would otherwise add spacing that the original compact
form did not have. `Border` controls exterior spacing, not a drawn frame.

The surrounding group boxes and tables still own label alignment, row heights,
group spacing and the paired ASS/HTML/alpha fields. In particular, the named
`alphaRow` remains a table because the controller manages its visibility.
Spectrum, sliders, preview and recent-colour geometry are not converted.
ASS remains RGB-only `&HBBGGRR&`, with alpha edited independently.

## Acceptance and retained evidence

The initial Red-only trial used the unchanged native colour-picker suite, then
compared its actual output with the accepted 1.5.0.0 baseline. In all three
representative layout stages, control bounds, logical and physical client size,
and DPI matched exactly; the captured bitmaps were pixel-identical. Only after
that result was the same conversion applied to the other nine structurally
identical spinners.

Final acceptance uses the existing colour-picker and editor native suites,
including ancestor containment, numeric edits and stepping, colour-space
selection, independent alpha, sampling, preview, acceptance and cancellation.
The comparison preserves the control geometry contract, not the composition
ancestry that this refactor intentionally simplifies. No assertions or timeout
bounds are relaxed and no replacement unit tests are introduced.

Both final native suites passed. The final three-stage comparison also retained
exact control bounds and client sizes. The full conversion is not bitmap-identical:
four to five pixels at spinner edges differ by at most two channel levels in the
captured images. The original captures and unfiltered difference were visually
reviewed; there is no visible displacement or clipping. The comparison manifest
retains every differing pixel rather than suppressing the differences or claiming
byte-level rendering equivalence.

Runs use an inactive private desktop and owned input/clipboard services. The
recorded validation DPI is 120; this trial does not claim a separate run at every
Windows scaling setting. Reproducible captures, bounds, results and comparison
manifests are retained under the build directory. The new Windows automation
transport is a separate experiment, not a prerequisite or an implied result of
this layout conversion.
