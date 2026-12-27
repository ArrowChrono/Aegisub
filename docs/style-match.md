# Match Styles

Load video, activate a dialogue line and open **Typesetting → Match Styles**. The reference stays fixed while you seek, play or change the selection. **Use active line** picks a new reference. Choose the shared target style explicitly. Reopening the panel raises the same draft.

VideoBox renders a temporary subtitle track on the original video. Dialogue keeps its timing and placement. By default the panel leaves all event text untouched. The frame count includes timed, non-comment references through event styles and named resets, counting each line once. Overrides may mask a change. When the count is zero, seek to a frame containing that style. While parameters change, the previous preview stays visible until the new result is ready. Apply is disabled during measurement. Turning off **Live preview** keeps the last preview available for comparison and application. Expanding **Compare sample glyphs** or undoing either toggle keeps a current preview intact. After changing a parameter, click **Preview** to refresh it. **Hold original** temporarily restores the committed track. Close to discard the draft. **Apply** commits the shared definition and any authorized inline edits in one undo step. The definition affects references across the script, including the reference line if it uses the target style.

To preview and write inline effects, select the intended dialogue, check the desired fields and enable **Also apply inline effects**. The report lists the locked line numbers. Only direct references to the target style qualify. Comments and the reference line are excluded. Seeking or changing the selection leaves the list fixed. Uncheck and recheck **Also apply inline effects** to replace the list. Changing the target, picking a reference or committing an edit clears authorization. Unsafe target overrides stop the batch.

The panel copies **Gaussian blur** (`\blur`) and **Edge blur passes** (`\be`) without scaling. A zero reference clears the corresponding effect on lines where it is active. **Outline width** and **Shadow offsets** use the visual ratio. Equal, nonnegative axes update the shared style. Unequal axes or negative shadows use `\xbord` and `\ybord` or `\xshad` and `\yshad` on locked lines. Unchecking a field restores its original values in the next preview and keeps the selection locked. Use document Undo to reverse a committed edit.

For explicit line edits, select two or more lines and choose **Selected lines...**. In that separate dialog the active line supplies the initial reference and the other selected lines are targets. Choosing another reference resamples both fields from the selection across all styles.

The reference and explicit line targets must each contain one static text segment with leading overrides and ordinary outline styles. Static position and alignment survive byte for byte. Resets, animation, drawings, effects, mixed override blocks, rotations and ambiguous commands stop the batch. Both libass and VSFilter must agree on the values. Adding the first inline font size can change VSFilter positioning. In that case leave size unchecked or create compatible new styles.

## Replace selected glyphs

With video loaded, select complete characters in the subtitle text editor and choose **Typesetting → Replace Selected Glyphs**. Type the replacement family name and adjust size and scale. **Match ink height** uses samples from the rest of the line and the selected characters. It needs usable letter or digit samples on both sides and measurable fonts.

Inline mode writes only the font, size or scale changes needed for the selection and restores those fields if text follows. **Place replacement on a separate line** keeps the selected text in an ASS comment followed by one ideographic space per grapheme. The second event inherits timing, layer and style. It keeps the original alignment and writes font, size, scale and alignment overrides only where they differ from the style. Its position uses the placeholder advances, line alignment and the two font baselines. Adjust the horizontal and vertical offsets while looking at the video. Font fallback, automatic collision placement and renderer-specific metrics can shift the result. Use a static horizontal line without automatic wrapping for a split.

## Measure and match screen text

Press **K** and choose a measurement mode in the video toolbar.

- Right-click a line or its label to copy coordinates, distance or an ASS tag. **Preview and apply tags...** opens the editable fields. The segment runs from the first endpoint to the second. Rotation uses the ASS sign convention. The shear suggestions assume a vertical edge for `\fax` and a horizontal edge for `\fay`. Check the result with the existing scale and rotation.
- Choose **Match screen text** and drag around the visible lettering. The panel starts with the rectangle centre and alignment 5. With a compatible active line, it measures that line's text in its current font and suggests a size, horizontal scale and position corrected for the ink bounds. Draw another rectangle to measure again. Font identification, blur and outline detection are outside this measurement.
- Enter text and outline colours manually in `&HBBGGRR&` format.
- Choose **Static perspective** to transfer the rectangle to the four-corner editor. This closes the parameter draft and uses the committed line as the perspective source. Move the corners and click **Apply** to write the solved geometry. **Esc** cancels a gesture or resets the outline.

Check only the fields you want. **Copy tags** copies the checked overrides. Position and movement are mutually exclusive. For complex lines, you can still copy the measured geometry and manually entered values. Applying requires one static text run with supported leading overrides. Animations, drawings, resets and explicit line breaks are unsupported.

The screen text and glyph panels clear the preview when you turn off **Live preview**. Click **Preview** after each edit. **Apply** writes the displayed draft in one document undo step and closes the panel. Reopen it after changing the active line, the document or the selected glyphs. Reopening the same segment keeps your edits. A new measurement updates the suggested fields.

## Preview and undo in all three panels

Press and hold **Hold original** to compare a current preview with the committed subtitles. Releasing the button, losing mouse capture or switching windows ends the comparison. The panel restores the same preview only while its target is valid and the video is available. Comparison never refreshes unpreviewed changes. **Apply** requires a current preview with actual changes.

With focus on a panel button, choice or checkbox, use **Ctrl+Z** to undo a parameter edit and **Ctrl+Y** or **Ctrl+Shift+Z** to redo it. Changing position and movement together counts as one edit. Edits in one visit to a text field are grouped. While typing, the text control keeps its own editing shortcuts. Even an empty panel history leaves the document history alone. Automatic measurements and sampling do not create history entries. **Sample selection** replaces the sample fields and clears their edit history. Other parameter edits remain available. Changing targets or applying clears the panel history. Undo cannot restore revoked inline permission.

Press **Esc** or close the window to discard the preview. Return focus to the subtitle editor to undo a committed change.

## What changes

Shared styles preserve the chosen typeface and weight. Choose ink height or width to fit an integer size. Matching both also adjusts horizontal scale. The percentage sets the desired visual ratio and scales outline, shadow and optional spacing. Vertical margin copies the effective edge margin. It cannot override positioning or event margins. With inline editing off, **Copy tags** still offers a complete override block such as `{\blur5}` for effects that the style cannot store. Paste it into the intended dialogue, checking for later overrides or resets. For centered and right-aligned text, nonzero spacing can move the ink. A manual `\fsp0` belongs before the last character, with spacing restored on subsequent lines. Check wrapping and shaping before editing.

In the selected-line dialog the percentage scales the reference ink height, the two border axes, Gaussian blur and any enabled signed shadow offsets. The target keeps its font and horizontal and vertical scales. For example, 75% of a four-unit outline gives three units even at 130% vertical scale. The result describes ASS parameters in the same document. Nonuniform scaling, rasterization at small radii and different blur thresholds can change the appearance. Specify ScaledBorderAndShadow explicitly for these distances. Edge blur passes are copied as a separate integer. Color, transparency and shadow controls are independent. Shadow offsets start locked.

New styles inherit the target definition, including margins and weight. Compatible final definitions share one new entry. Names start at `Matched`, then `Matched 2`, skipping existing definitions. Asymmetric outlines, negative or asymmetric shadow offsets and both kinds of blur remain inline. The entire script is checked for changed style references, including comments and unresolved names. This line workflow leaves existing definitions intact. An unsafe name or reference aborts the batch.

## Measuring ink

The panel takes up to 12 letters or digits from the fixed reference and from selected dialogue using the target style, in script order. It skips tags, drawings, comments, punctuation and ASS line breaks. If only one side has usable text, both fonts use those samples. When neither side has letters or digits, the fields start with `H|M|E`. For one or two glyphs the panel repeats the set evenly to meet the three-sample minimum. Expand **Compare sample glyphs** and click **Sample selection** to refresh after changing the selection. Changing the target style refreshes each automatically populated field and preserves manual edits. Browsing the grid leaves both fields intact. Separate 3–12 samples with a vertical bar. Keep a connected word together when shaping needs context. Use the same samples for both fonts to compare ink bounds, or specify different samples such as 山|田|中 and H|M|E for Han height versus Latin caps. For x-height try x|v|z. The panel superimposes the first samples at their ink centers. Cyan shows the reference, magenta shows the target and white shows overlap. This comparison provides no baseline or advance measurement. Samples never replace subtitle text.

The desktop tools default to a private libass instance with font scale 1. Internally the same solver can explicitly select Kasane with CPU event coverage (ABI 1.4). Installing a DLL never switches the measurement backend. Kasane measures the unthresholded A8 mask of a single-event track. libass thresholds character fragments individually before compositing the crop. Both use the same centered sample script and fitting rules.

The measurement service uses a separate render session for each fitting task. It uses the video storage dimensions when available. Without video the canvas uses LayoutRes, then PlayRes, then 384 × 288. The playback renderer is never queried. Each sample renders separately, centered at integer script coordinates, without decorations, wrapping, outline, shadow or blur. Height spans the first through last rows containing character coverage of at least 32/255. A three-pixel guard rejects clipped samples. Every sample must have ink. The upper median suppresses isolated height outliers, without dropping individual samples.

The read-only `ink::Meter::MeasureInk` API also reports width, area and density for one catalog-checked sample. Width and height use the tight 32/255 character bounds. Area sums the composited A8 coverage inside that box, including faint antialiasing, in equivalent opaque pixels. Density divides area by the box area, including internal spaces. Compare the same glyphs at matched heights. Density varies with glyph structure and does not select a weight or change the size search.

The search checks integer sizes from 1 to 1000 near the bisection result, initial proportional estimate and current size. Acceptance requires an error within the larger of one output pixel or 2% of the goal. Candidates are ranked by residual, distance to the current size and then size. The winner is rendered again. An unreachable result is reported without changing size.

The libass preflight checks the font catalog. The Kasane preflight checks a physical GDI selection for the requested family, weight, italic flag and character set, then checks the sample on that selection. Both provide catalog evidence only. The renderer's actual face and per-glyph shaping attribution remain unavailable. Default substitutions, fallback, missing or ambiguous glyphs, vertical fonts, missing runtime or catalog and unresolved transient font provenance leave size locked. See [embedded fonts](attachment-rendering.md). This measurement does not use the [Auto Blur](auto-blur.md) defocus calibration.

Match Styles reads the active ASS line. The [video fitting study](style-fit-gate.md) explains why the application does not infer ASS styles from video.

## Acceptance record

Windows x64 RelWithDebInfo, libass 0.17.5, 2026-12-26.

| Layer | Evidence and limits |
| --- | --- |
| Font selection | [StyleMatch](../tests/tests/style_match.cpp) checks Chinese–Japanese shared samples, Chinese–English caps and changing Latin text. With Arial and Han samples the catalog reported a required fallback and locked size while permitting outline changes. Returning to Latin samples permits measurement. A real Matroska attachment locks size even when the requested family differs. Clearing the set invalidates the preview and restores measurement. The isolated missing-runtime run also kept size 24 and applied outline 5. |
| Coordinates | PlayRes 640 × 360, LayoutRes 960 × 540, storage 720 × 480, output 1440 × 1080 and pixel aspect 4/3 gave nominal outline distances of 4 × 4 with scaled borders and 5.33333 × 4.5 without. Both wrote two ASS units per axis and preserved position and vertical scale. Changing pixel aspect invalidated the preview. |
| Publication | [Write and reload tests](../tests/tests/style_match.cpp) cover positioning, stale batches, unresolved named resets, bare resets, compatible style groups, save/reopen and single undo. The [candidate check](../src/ass/style_match.cpp) rereads both target interpretations. Earlier private-desktop saves without video, with libass and with CSRI/pf-xy-vsfilter_textsub produced identical dialogue entries. See [historical dialog timings](style-match-timings.md). |

### Dual-backend contract, 2026-12-27

The [parameterized tests](../tests/tests/kasane_inspection.cpp) ran on Windows x64 RelWithDebInfo with libass 0.17.5 and Kasane ABI 1.4. At 640 × 360, Arial 32, 500 ms, both measured `Hg8` at 49 × 27 with origin (296, 169). In the 1001 ms isolated drawing control the nonzero horizontal bounds were [19, 121) for libass and [20, 120) for Kasane. These observations depend on local fonts and rasterization. Compare each backend against its own composited alpha.

Run `Backends/MeasurementContract.*` with both libraries. In separate deployment copies use `Backends/MeasurementContract.*/0` with only libass and `Backends/MeasurementContract.*/1` with only Kasane. Include the executable and its top-level dependencies in each copy. Put libass in `runtimes/ass.dll` and Kasane in `csri/kasane.dll`. Check that both tests for the selected backend ran and inspect the XML properties `ass_loaded` and `kasane_loaded`. The Kasane-only run recorded 0 and 1 respectively.

### Reproduce the two environment checks

Use PowerShell 7 from the repository root with FFmpeg, a libmatroska build and the standard Windows app-local runtime layout. The second process runs a copy of the executable with its top-level dependencies, leaving out the `runtimes` directory. Verify both tests actually pass. A skip indicates a missing fixture or an available runtime in the isolated process.

```powershell
$tmp = New-Item -ItemType Directory (Join-Path build-dir ([guid]::NewGuid().ToString()))
$ass = Join-Path $tmp 'match.ass'
$mkv = Join-Path $tmp 'fonts.mkv'
Get-Content tests/fixtures/ass-language/restore.ass | Where-Object { $_ -notmatch '^(Dialogue:|Style: Alt,)' } | Set-Content -Encoding utf8 $ass
Add-Content -Encoding utf8 $ass 'Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,{\bord5}Reference'
Add-Content -Encoding utf8 $ass 'Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,{\pos(100,100)\fs24}One'
ffmpeg -v error -f lavfi -i color=size=640x360:duration=2 -i $ass -map 0:v -map 1:s -c:v libx264 -c:s copy -attach tests/fixtures/gdi-fonts/regular.ttf -metadata:s:t mimetype=application/x-truetype-font $mkv
$env:AEGISUB_STYLE_MATCH_MKV = $mkv
$bin = 'build-dir/RelWithDebInfo'
& "$bin/gtest-run.exe" --gtest_filter=StyleMatchImport.AttachedFontLocksOnlySize
Copy-Item "$bin/gtest-run.exe", "$bin/*.dll" $tmp
& "$tmp/gtest-run.exe" --gtest_filter=StyleMatch.AttributeMatchWithoutRuntime
```
