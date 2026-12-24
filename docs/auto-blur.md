# Auto Blur

1. Select a dialogue or two existing layers with the same start and end. Pause on a sharp frame inside the event and choose **Typesetting → Auto Blur…**.
2. Click textured detail on the same focal plane, at least 32 storage pixels from each edge. The picker shows the original frame. For a moving point, enable the first row's `\move` displacement. Otherwise keep the point fixed. Reopen the tool to change the reference, point or path.
3. Set base blur, strength, smoothing radius in milliseconds and preview frame. **Adjust** returns to these controls without decoding the sequence again. Choose a defocused frame to assess the peak. The reference frame stays at base blur.
4. For ordinary bordered text, enable the two-layer option for a blurred fill and outline. Leaving it off keeps one row. With two existing rows, identify the outline and fill. The base controls follow document order. Each row keeps its own shadow, layer and placement.
5. Check the rendered frame and coverage. A plus marks an interpolated frame and a minus marks a frame held at base blur. **Apply** commits the preview in one undo step. Cancel the settings dialog to leave the document unchanged.

Base blur defaults to the static tag or zero. Replacing animation requires explicit confirmation of the displayed reference-time value or a manual base for each row. Use the same sharp reference when repeating an edit. Avoid applying Motion Track's blur scaling to the same property. The tool leaves Motion Track and Lua unchanged.

## Align to Video

Pause on a sharp, fully visible stroke of the original lettering. Select the subtitle row, choose **Typesetting → Align subtitle to video** and click the stroke. Enable fade detection for gradual appearance or disappearance. Blur detection starts off. For blur, choose a detailed area at least 32 storage pixels from each edge. A blank margin outside the displayed frame cannot submit a point.

After scanning, select timing, fade and blur independently. A cut or a single mixed frame leaves existing fade tags alone. An uncertain blur estimate does not prevent using timing or fade. The default blur scope is the whole event. **Blur outline only** keeps the fill at its original blur on a separate layer. Review automatic placement and choose the fill layer when prompted. Existing blur transforms or conflicting alpha animation may require deselecting an effect.

Compare the proposed times with the original times and check how many frames yielded a blur measurement. Choose **Apply** to commit the selected results in one undo step, then play the interval in the main video window to check the result. Keeping the old event times clips new animation to that interval. Changing the start moves untouched animations with the row. Cancel or reopen after changing the video, timecodes or source row.

The scanner reads BGRA patches and the full anchor cross in bounded batches. It fits each fade against actual frame times and compares the ramp with a hard cut and a cut with one mixed frame. Missing observations have zero weight. Decoding failure on a required frame aborts the scan. Motion Track keeps its own sample and endpoint rules. Both tools round newly fitted fade endpoints to the nearest integer. The [renderer study](ass-renderer-experiments.md#fade-quantization-and-clipping) shows why these can differ from a translated original fade.

### Offline alignment check

Build `gtest-run` and the Kasane Inspector described below. Run from the repository root in PowerShell. The test exports the planned events and checks libass. Inspector checks seven timestamps per event for a 400 ms fade with 600 ms blur transitions, mid-event defocus, fade alone and a separate outline. The JSON reports include effective paint opacity, layer order and coverage. RenderStudy also checks the A8 masks and the BGRA composite.

```powershell
$env:AEGISUB_ALIGN_STUDY = (New-Item -ItemType Directory -Force build-dir/align-study).FullName
build-dir/RelWithDebInfo/gtest-run.exe --gtest_filter=perspective_libass_render.align_video_joint_layers
dotnet run --project tests/render_study -- align-video
```

## Measurement and limits

Each 64 × 64 luminance patch comes from raw video. The central 32 × 32 region is registered with a four-pixel integer search and subpixel refinement. Gaussian templates cover additional widths through 4 storage pixels. A positive gain and offset absorb brightness changes. A poor reference, flat or periodic texture, a cut, displacement outside the search area, and inconsistent local matches can leave frames uncovered. Only one weak frame between similar reliable matches at most 120 ms apart is eligible for interpolation. Smoothing uses actual timestamps and stops at uncovered frames.

The mapping assumes approximately Gaussian defocus. Strength multiplies the additional width before combining it with the base in quadrature. The source's absolute blur is unknown. For other kernels, adjust the manual conversion and check the preview. Auto Blur and Align to Video use the same default for every preview renderer, 1.13 times the layout-to-storage height ratio. This factor comes from a joint fit through zero using the inner and outer 10–90% edge widths measured below for libass and Kasane at blur 1, 2.5 and 4. A Gaussian edge spans about 2.563 standard deviations in that interval. Nonuniform scaling or a different renderer build can require manual adjustment.

The curve uses the saved ASS start and event-relative integer milliseconds. Simplification checks sample times and preserves the transitions into and out of gaps. Both standard ASS targets must read back within 0.026 blur units. Resets, local blur, mixed transforms containing blur, unmodeled markup and nonempty event effects can block the edit. Splitting also rejects karaoke, opaque boxes and competing opacity, border or shadow writes. An explicit position permits an adjacent same-layer fill when advancing a layer would cross another event or overflow. With automatic placement, review the overlapping rows, set the fill layer and check for collisions before applying.

## Offline renderer checks

Use a trusted Kasane build containing the C++20 example in `examples/inspect`. Build targets `kasane-inspect`, `kasane_c` and optionally `render_frames` from the same revision. Run from the Aegisub root after building the tests.

~~~powershell
$env:AEGISUB_BLUR_STUDY = (New-Item -ItemType Directory -Force build-dir/blur-study).FullName
build-dir/RelWithDebInfo/gtest-run.exe --gtest_filter=perspective_libass_render.auto_blur_layers
dotnet run --project tests/render_study -- auto-blur --render-frames build-dir/kasane/render_frames.exe
~~~

The study uses the same ASS bytes and samples at 0, 150, 300, 900, 1350 and 1500 ms. Kasane Inspector records effective run values, paint order, source alpha and the composite. [RenderStudy](../tests/README.md#render-studies) targets .NET 10, keeps JSON reports under `build-dir/render-study`, compares A8 masks against static controls and checks the composite against reversed layers. The optional second executable checks BGRA equality. Each backend is compared with its own reference.

At 640 × 360 output, storage, PlayRes and LayoutRes the observed edge widths were as follows.

| Renderer | Blur | Outer px | Inner px |
| --- | ---: | ---: | ---: |
| Kasane 406edf9 | 1 | 2.292 | 2.381 |
| Kasane 406edf9 | 2.5 | 5.650 | 5.972 |
| Kasane 406edf9 | 4 | 8.812 | 9.215 |
| libass 0.17.5 | 1 | 2.463 | 2.571 |
| libass 0.17.5 | 2.5 | 5.342 | 5.696 |
| libass 0.17.5 | 4 | 8.793 | 9.345 |

The separate xy-VSFilter test uses the existing CSRI worker and compares only defined BGR bytes. Version 3.2.0.810 matched all six static controls. See [renderer setup](../tests/README.md).
