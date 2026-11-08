# Visual overlay text foundation

## Scope and ownership

This batch supplies text measurement and drawing to the Gac composited video
surface. It does not add Cross, Shear or Measure modes, or activate their
preferences. The shared interface, OpenGL delegation and Windows implementation
are also maintained on exp. wx continues to use its existing `OpenGLText` adapter.
Implementation and correctness validation are complete. On 2026-11-09 the user
accepted the remaining frozen wx performance difference and authorized committing
this batch and proceeding to Cross. The measured gate miss remains recorded
below; acceptance is an explicit exception for this batch, not a passing sample
or a waiver for future rendering changes.

`OpenGLTextVideoOverlayDrawContext` borrows a required `VideoOverlayTextRenderer`.
The renderer must outlive the draw context. This adapter derives from the
existing `OpenGLVideoOverlayDrawContext` and overrides only the two text methods.
The original base retains its layout, constructors and explicit unsupported-text
error, so wx's existing legacy adapter needs no new state or initialization.
Nontext submissions keep their existing paths.

`OpenGLVideoOverlayText` retains COM references to injected DirectWrite, D2D and
WIC factories. Gac supplies its existing factories and default UI family. D2D is
used only for CPU text rasterization; the overlay is still composed by OpenGL.
All methods and destruction belong to the creating thread, with COM initialized.
Construction, measurement and `SetScale` need no GL context and issue no GL calls.

The first draw binds an instance to its current WGL context and reads capabilities
for that instance. Draw under a missing or foreign context fails. The owner must
destroy the renderer while its GL context is current if masks have been uploaded.
Gac does this in `release_context`, before context destruction. Output resize does
not destroy the cache. Surface recreation constructs a new renderer; there is no
automatic device-loss recovery or global GL cache.

## Text and coordinate contract

- Text and family names are UTF-8. Invalid encoding is rejected by the existing
  charset converter. An empty family resolves to the injected default family.
- `size` is a positive point size, converted once to DIPs by `96 / 72`. Bold and
  italic are applied to the DirectWrite format. Whole-string, no-wrap layout
  supports shaping, fallback, newlines and trailing whitespace.
- `MeasureText` returns ceil of DirectWrite's width including trailing whitespace
  and height in logical canvas units. Empty text returns `{0, 0}`. Colour,
  outline and raster DPI do not change those metrics.
- Drawing uses the same layout at logical `(x, y)`. Glyph overhang can extend
  outside the advance/line-box extent. Raster allocation includes overhang and
  padding, so italic ink is not clipped to the measured advance.
- Raster scales are independent positive finite x/y values. Gac passes actual
  target DPI and logical allocation separately; it does not derive logical
  dimensions by dividing a rounded physical extent.
- Colour uses ASS transparency: `0` is opaque and `255` is invisible. Fill and
  optional black outline both obey it. Outline is a one-logical-pixel square
  dilation with fractional raster-boundary interpolation, excluded from metrics.
  This differs from the old wx four-offset, always-opaque outline.

The CPU LRU retains at most 32 layouts. The GPU LRU retains at most 32 pairs of
fill/outline masks and 16 MiB of mask texels; temporary raster/upload storage is
additional. Masks own their layout identity. Colour and outline changes reuse
the same mask. Scale changes defer mask retirement until the next draw under the
owner context. Oversized rasters fail before bitmap allocation.

One label submits one fill quad and optionally one outline quad. The local GL
guard restores changed state, including texture/shader/unpack state, while
preserving caller scissor and colour masks. Projection and modelview remain
owned by the surrounding canvas/pass. This supports shapes before and after text.

wx's old byte-wise UTF-8 handling, unapplied italic setting and ignored outline
option are pre-existing limitations outside this batch. This feature does not
claim pixel equality between the two text implementations.

## Reproducible validation

Use the repository's configured CMake executable and preserve each build
directory's configuration:

```powershell
cmake --build build-postmerge-four-tasks --config RelWithDebInfo --target video-overlay-text-smoke gacui-visual-tools-smoke AegisubGac test-aegisub --parallel
ctest --test-dir build-postmerge-four-tasks -C RelWithDebInfo -R '^video_overlay_text_native$' --output-on-failure
tests/smoke/run-gacui-runtime-smoke.ps1 -Executable build-postmerge-four-tasks/RelWithDebInfo/gacui-visual-tools-smoke.exe -ArtifactsRoot artifacts/visual-text-port/gac-opengl -Suite visual-tools -TimeoutSeconds 180
```

The native CTest has a 60-second process timeout and writes JSON plus PPM images
under its build directory. Gac's supervisor uses an isolated desktop, a bounded
scenario deadline and actual matching drawn frame/snapshot identities. Its text
scenario records native/D2D layout, label extents and RGBA/BMP images.

Fractional-DPI simulation must set both the native notification and the owned
D2D target DPI. `WM_DPICHANGED` alone changes Gac native coordinate conversion,
but a newly created D2D canvas reads actual OS DPI. The fixture records actual OS
DPI separately, injects the target once after native layout and checks its
identity/DPI throughout the step. This is not a real monitor transition.

## Validation results, 2026-11-09

The RelWithDebInfo builds of `AegisubGac`, wx `Aegisub`, and both text smoke
targets succeeded. Gac's full C++ suite ran 2,928 tests: 2,916 passed, 12 skipped,
zero failed. exp ran 2,930 tests: 2,928 passed, two skipped, zero failed.
The Gac skips are eleven disabled independent Skia drawing cases and one
Unix-only native-library case. exp skips the Skia-unavailable assertion because
that backend is available in its configuration, and the Unix-only case.

Final native CTest passed all 15 internal cases in both branches. Gac OpenGL,
forced fixed-function and libplacebo each passed all 22 visual-tool cases.
Every Gac run produced ten layout records, ten DPI-injection records and fifty
label-geometry records across two surface owners. The text cases are:

| Requirement | Evidence |
| --- | --- |
| CPU-only measurement, empty/trailing/multiline and default/style metrics | `MeasurementWithoutContextMatchesDirectWrite`, `FontStyleAndDefaultFamilyMatchDirectWrite`, `MeasurementAndScaleChangesLeaveGlErrorsUntouched` |
| Invalid input and absent capability | `InvalidSizesScalesAndUtf8AreRejected`, `ContextWithoutTextRendererRejectsTextOperations` |
| Actual Unicode/style pixels, colour, alpha and outline | `UnicodeMultilineAndTrailingWhitespaceRenderActualPixels`, `FontStyleSizeAndRgbChangesReachRenderedPixels`, `EmptyTextAndFullyTransparentTextDrawNoPixels`, `AssAlphaAndOutlineAffectPixelsWithoutChangingMetrics` |
| 100/125/150/200 percent and anisotropic raster DPI | `FractionalAndAnisotropicDpiPreserveLogicalMetrics` |
| Caller GL state, shape interleave, owned scissor and alpha mask | `TextRestoresCallerGlStateAndShapeInterleaving`, `OwnedOverlayPassPreservesScissorAndAlphaMask` |
| Cache pressure and context identity/recreation | `WarmCacheAndBoundedStressPreserveGlyphPixels`, `WrongContextRejectedAndScaleInvalidationIsCpuOnly`, `FreshRendererSurvivesContextRecreation` |
| Actual Gac video/text composition and repeated DPI transitions | `VisualToolsNativeTextMeasuresAndDrawsStylesAtSimulatedFractionalDpi` |
| Destruction/recreation with identical metrics and pixels | `VisualToolsNativeTextRecreatesSurfaceWithoutMetricOrPixelDrift` |

All changed C++ translation units were checked using separate compile databases
and the repository clang-tidy configuration. New modernize/performance findings
were corrected; other repository/vendor diagnostics remain nonblocking.
Independent final review found no remaining blocker. Native and Gac screenshots
were visually inspected in addition to the pixel/geometry assertions.

This run covers Windows with the current local graphics stack. Other operating
systems, real monitor transitions, other GPUs, and the existing wx text quirks
were not validated or repaired by this batch. The five existing tool modes do
not yet call the new text capability in normal editing; the native scene is its
explicit integration consumer.

## wx performance

The final implementation was measured against the frozen pre-change exp
executable using the same native isolated-desktop driver, four held XY poses,
16 warmups and 192 measured synchronous redraws per pose. Each measured request
was checked to contain exactly one snapshot Draw followed by one Frame, with
stable document and capture. Both processes exited normally. This is a
nontext regression check; wx's legacy text renderer was not replaced.

There were exactly five starts: one contaminated baseline, the first quiet
pair, then one pair after the adapter boundary changed. All traces and failures
are retained. The final candidate had to satisfy both the earlier frozen caps
and the new same-pair formula caps, taking their minimum.

| Pose | Reference Draw P95 ms | Final Draw P95 ms | Frozen/effective Draw cap ms | Reference Frame P95 ms | Final Frame P95 ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Neutral | 0.0734 | 0.0767 | 0.0698 | 16.4958 | 16.4461 |
| NormalXYZShear | 0.0643 | 0.0627 | 0.0708 | 16.4371 | 16.4703 |
| EdgeOn | 0.0654 | 0.0600 | 0.0742 | 16.4306 | 16.3988 |
| NearCamera | 0.0637 | 0.0557 | 0.0639 | 16.5129 | 16.4492 |

Same-pair formula gates pass 4/4 Draw and 4/4 Frame. Neutral's same-pair Draw
change is approximately +4.5%; the other Draw poses improve. Against the
additional frozen caps, Draw passes 3/4 and Frame passes 4/4: Neutral exceeds
its 0.0698 ms cap by 0.0069 ms. The new reference itself also exceeds that
old cap. The source of this drift is unknown; it is not grounds to discard
the failure, infer a product cause or claim complete fixed-cap acceptance.
No further sampling or automatic retries were performed.

The user accepted this result on 2026-11-09 after reviewing both the same-pair
passes and the frozen-cap miss. The exception closes this batch's acceptance;
future batches must establish and validate their own performance evidence.

Final revision evidence: `wx-refined-comparison.json`,
`wx-refined-identity.json` and `wx-refined-{reference,candidate}` under
`artifacts/visual-text-port`. The original base header and implementation were
also compared with the parent revision and remain unchanged before the appended
text adapter. This source fact does not establish performance causality.

## Failures retained during implementation

- The first native run stopped at malformed UTF-8. Live CDB inspection identified
  `agi::charset::BadInput`; the fixture had incorrectly expected `std::exception`.
  The fixture now expects the exact project exception and reports it correctly.
  Production rejection did not change.
- Native shape-interleave comparison initially drew an antialiased rectangle
  once in the reference and twice in the candidate. The corrected reference
  uses the same two draws; the exact per-channel pixel assertion is unchanged.
- Review caught a zero clip-plane limit passed to the owned-pass fixture before
  that case ran. It now queries the current context's actual capability.
- The first two Gac text attempts exposed the native-message/D2D-DPI distinction
  above. Native layout evidence was added before correcting the simulation.
- The first wx performance capture overlapped a build. Its results are retained
  as contaminated and cannot set the performance acceptance limits.
- The first quiet wx pair passed three Draw and all four Frame gates. NearCamera
  Draw P95 was 0.0647 ms against a 0.0639 ms limit, a 0.0008 ms miss. No cause was
  established. The final adapter preserves the original wx base layout instead
  of adding a nullable text dependency to it. A second pair was authorized only
  after that source change, with a five-launch total ceiling including the
  contaminated capture. Its effective limits are the smaller of the previous
  frozen caps and the new paired formula caps; the earlier miss is retained.

Runtime results and final source/binary receipts are retained under
`artifacts/visual-text-port`. Native pixel checks do not prove exhaustive Unicode
glyph fidelity, all modern GL state combinations, or a measured GPU-memory
ceiling. Those limits remain distinct from source review and cache policy.
