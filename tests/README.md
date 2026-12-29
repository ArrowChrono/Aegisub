# Tests

## Render studies

Run from the repository root in PowerShell with a .NET 10 compatible SDK and runtime, a built `gtest-run` with libass and a trusted Kasane build. RenderStudy is a standalone developer tool. The application, test targets and installers have no .NET dependency on it.

```powershell
dotnet build tests/render_study -c Release
$env:AEGISUB_BLUR_STUDY = (New-Item -ItemType Directory -Force build-dir/blur-study).FullName
$env:AEGISUB_ALIGN_STUDY = (New-Item -ItemType Directory -Force build-dir/align-study).FullName
$env:AEGISUB_FADE_STUDY = (New-Item -ItemType Directory -Force build-dir/fade-study).FullName
build-dir/RelWithDebInfo/gtest-run.exe '--gtest_filter=perspective_libass_render.auto_blur_layers:perspective_libass_render.align_video_joint_layers:perspective_libass_render.fade_quantization:perspective_vsfilter_render.fade_quantization'
dotnet run --project tests/render_study -c Release -- auto-blur
dotnet run --project tests/render_study -c Release -- align-video
dotnet run --project tests/render_study -c Release -- fade
```

Use fresh export directories and check that the producers ran. For pinterf set `AEGISUB_XY_VSF_DLL` as described under [Perspective renderers](#perspective-renderers). Repeat any study against the same exported bytes with `--input <folder>`. Defaults use `build-dir/kasane/examples/inspect/kasane-inspect.exe` and `build-dir/kasane/kasane.dll`. Override them with `--inspect` and `--dll` only for trusted builds. Auto Blur also accepts `--render-frames build-dir/kasane/render_frames.exe` for a second BGRA comparison. Each run prints its report directory under `build-dir/render-study` and preserves Inspector JSON there. A missing input, failed process, timeout or mismatched control gives a nonzero exit.

The [Fade controls](../docs/ass-renderer-experiments.md#fade-quantization-and-clipping) distinguish translating the original animation from fitting new endpoints. Only the translated clip must match the original at all shared timestamps. The fitted clip has its own fixed expectations.

- `tests/` contains the GoogleTest suite built as `gtest-run` and executed by
  `test-aegisub`. With `WITH_TEST=ON`, missing GTest makes `test-aegisub`
  and `test-aegisub-all` fail when built. You can still build `test-automation`
  separately. For CTest, use `-L gtest --no-tests=error` to reject an empty
  selection.
- `smoke/` contains native process and integration checks. The available
  targets are conditional on platform and optional backends; graphical checks
  require a usable Windows desktop and are intentionally separate from the
  fast unit-test gate. Use CTest labels `gui` and `device` for desktop and audio
  device checks. Build the corresponding executables first. On Windows,
  build `aegisub_core_link_audit` and `ass-dialogue-link-smoke` and run
  `ctest --test-dir build-dir -C RelWithDebInfo -L '^link$' --no-tests=error`
  to verify whole-archive and standalone ASS linkage outside the daily run.
- `smoke/gui-automation/` contains the GUI command and Lua scenarios,
  fixtures and CMake runner.
- `gui-automation/` contains the Windows UIA correctness and specialized Skia
  drivers, plus their shared black-box driver support.
- `fixtures/` contains source fixtures. `setup.ps1`, `setup.bat`, and
  `setup.sh` copy them into the build-tree test runtime before unit tests run.
- `support/` contains shared GoogleTest fixtures and test-only stubs.

Generated runtime data belongs under `build-dir/tests-runtime`; the source
tree should contain only test sources and reusable fixtures. On a nonzero
GoogleTest result, `gtest-run` writes the last 250 log messages to a unique
NDJSON file in its working directory. Discovery and passing runs leave no log.

## Subtitle editor and profile compatibility

Run `lagi_dialogue_lexer.*`, `lagi_syntax.*`, `lagi_word_split.*`, `lagi_character_count.*`, `subtitle_edit_ops.*` and `presentation_contract.grid_*` together when changing the token projection. Check raw byte coverage before marking drawings. In template mode a matched expression can contain either brace. Unfinished overrides remain available to caret operations while the display view recovers the text. Check both grid CPS and editor line lengths for consecutive escapes.

For override commands, run `ass_dialogue.*`, `ass_syntax_tree.*`, `ass_tag_definition.*`, `color_span.*`, `resolution_resampler.*` and `Resampling.*`. Use unequal axis scales for border and shadow roles. Check the 54 mutable signatures against the independent standard examples. Keep dialect spelling and legacy prefix matches distinct. Compare slots before and after nested clips, commas in font names, missing delimiters and excess empty arguments. On Windows also build and run `ass-dialogue-link-smoke`. It compiles the dialogue and override sources with only libaegisub.

For Skip Tags, run `lagi_skip_tags.*`, `subtitle_matcher.*` and `subtitle_match_report.*`. Start inside both adjacent hidden blocks and check the original byte range across a third block, including regex lookbehind.

Run the full GoogleTest suite for syntax, UTF-8 byte ranges, word selection,
legacy hotkey conflicts and [profile rollback](../docs/spelling-retirement.md).
On Windows with STC enabled, run the `subs_edit_stc_smoke` CTest for first-paint
styles after text splices, independent indicators, selection and undo.
LanguageHints switches the three family checks without a playback provider.
LanguageComparison compares R02, C04, F03 and O12, checks shared B02 and S03
messages and isolates negative encoding fallback. It also checks fractional
move times, reset and transform fields, compatible fsc and malformed fe.
LanguageActions checks completion with no targets. BorderActions checks the menu for every selection
and invalidates a confirmation after switching away and back.
BorderActions drives the STC menu and inspects the read-only preview via a wx
modal hook. It answers dialogs programmatically, changes the document, style,
selection or text during confirmation and injects a history capture failure.
It checks all three border commands, both S03 choices and batch undo/redo. It also drives selected-text restoration,
selection changes during confirmation, a blur window, shared font references,
history failure before style installation, and a no-op after a multi-line edit.

Run `host_boundary_policy.geometry_reads_borrow_source_blocks_without_mutable_dialogue_parsing` with `ass_dialogue.*`, `subtitle_edit_ops.*`, `perspective_ass_bounds.*`, `perspective_ass_state.*` and `visual_tool_shear_policy.*`. Run `motion_track_apply_plan.source_tracks_resets_visible_only_to_vsfilter`, `motion_track_apply_plan.source_checks_the_effective_parenthesized_reset_style` and `ass_workspace.standard_reset_prefix_uses_the_effective_argument_without_claiming_mod_dependencies` for snapshot invalidation and target-specific reset names. Pair `host_boundary_policy.geometry_transformers_consume_attachment_facts` with `visual_geometry_tags.*` and `motion_track_geometry_tags.*` for source attachments and the two transformation paths. Also build and run `ass-dialogue-link-smoke`, which compiles the dialogue adapter separately.

Run `ass_semantics.*property*` and `ass_workspace.shared_font*` for the core guards. `ass_workspace.reset_dependencies_follow_target_braces_and_comments` checks target-specific style references and old snapshot stability. `ass_workspace.shared_font_checks_only_visible_exact_resets_in_each_target_view` also checks the preview and mixed hidden and visible offsets. Pair these checks with the staged `Cycles/Semantic` macro for single and batch reads. Pair `ass_semantics.damaged_block_preserves_prior_runs_and_tracks_later_replacement` with `ass_tag_definition.unmatched_open_brace_keeps_literal_tail_and_prior_slots`. A nested opening brace invalidates the current state, while an unmatched final brace preserves the preceding style. Check rejected line slots separately with `ass_semantics.rejected_line_tags_do_not_erase_effective_geometry`.
The libass output and pinterf static-copy tests exercise all entries in
[Properties](support/ass_language_cases.h). Each generated override must match
its handwritten reference and differ from the unchanged text. Karaoke and
shadow prefixes expose secondary and shadow opacity only in the render probe.
The fixtures also distinguish parenthesized resets, a fractional bold switch
and hidden VSFilter overrides after an escaped opening brace. BorderActions
checks alias collapse before preview and after a modal callback.
The libass tests `static_border_previews_match_independent_axes` and
`position_previews_match_independent_static_anchors` compare masks against
handwritten references. The border reference requires libass 0.17.5 and
skips other runtime versions. Run `test-automation-runtime` to exercise the real
Cycles/Border macro including its rejected Lua write to `xbord`.
Run `host_boundary_policy.ass_output_and_document_edits_are_independent` and
`host_boundary_policy.ass_readers_do_not_own_edit_policy_or_candidates` to check
local include dependencies. Output and active edits can each use rewrite policy.
Readers must remain independent of all three. The `ass_measurement_reads_targets_without_edit_transactions` case checks the measure tool. `ass_workspace.target_inspection_keeps_alias_resolution_local_to_each_model` compares a batch with individual queries for a displaced style alias.

The same smoke test compares the editable and smallest output copies without
changing history. It cancels a two-row preview and exports through the native
menu using a modal hook for the destination. Run
`gtest-run --gtest_filter=ass_semantics.output_*:ass_file_app.optimized_*:perspective_libass_render.output_*:perspective_vsfilter_render.verified_static*`
for independent combination enumeration, budgets, stale or lossy exports and
renderer controls. Check that both renderer cases actually ran. MultiOutput
reports min/median/max nanoseconds across seven warm libass samples at 500 ms
for loading, frame rendering and test mask composition. The last stage is a
CPU mask reduction. Player compositing and VSFilter phase timings are unmeasured.
Run `python tests/smoke/test_grid_probe.py` for current and historical traces.

## Windows UI language layout

On an LTR Windows desktop, run the native check against a build with the Arabic
catalog at `locale/ar/LC_MESSAGES/aegisub.mo` beside the executable. Use a new
artifact directory under `build-dir/artifacts` for each run.

```powershell
dotnet run --file tests/gui-automation/language-layout-native.cs -- build-dir/RelWithDebInfo/Aegisub.exe build-dir/artifacts/language-layout
```

The check opens Aegisub in Arabic on a private desktop, selects US English
in the language dialog, then relaunches the same profile. Each launch records
the native frame and toolbar direction, the positions of File, Edit and the
first two tool buttons, and a screenshot.

## Font usage inventory

After building Aegisub, run the real-process inventory contract suite from the
repository root, using a fresh artifact directory:

```powershell
python tests/smoke/font_usage_inventory_e2e.py `
  build-dir/RelWithDebInfo/Aegisub.exe `
  build-dir/artifacts/font-usage-inventory-cli
```

The suite uses distributable fixture fonts without installing them, an
independent three-file interval-count oracle, real Windows exclusive read locks,
and bounded subprocesses. It requires Windows; source fixtures remain read-only.
See the [native inventory E2E guide](gui-automation/font-usage-inventory-native.md)
for GUI capabilities, repeatable commands, session-font authorization and known
unproved acceptance partitions. wxStyledTextCtrl is not a native Scintilla HWND;
the unsupported SCI-message proposal is not a passing GUI test.

## Plane editing baseline

Use a Windows x64 `RelWithDebInfo` build with tests and LsmasNative enabled. Stage the usual `runtimes/lsmasnative.dll` and `runtimes/ass.dll` beside the executables. The optional driver uses Python 3, NumPy, OpenCV and FFmpeg with libx264 and FFV1. It does not download inputs. Prepare the real clip once from the repository root in PowerShell and reuse those bytes across revisions.

```powershell
$dir = 'build-dir/plane-baseline'
New-Item -ItemType Directory -Path $dir -ErrorAction Stop | Out-Null
Invoke-WebRequest 'https://raw.githubusercontent.com/opencv/opencv/4.10.0/samples/data/vtest.avi' -OutFile "$dir/vtest.avi" -TimeoutSec 45
if ((Get-FileHash "$dir/vtest.avi").Hash -ne '45CDDC9490BE69345CBDAB64CA583BE65987E864CA408038E648DB99E10516CF') { throw 'Unexpected OpenCV clip' }
ffmpeg -nostdin -v error -i "$dir/vtest.avi" -map_metadata -1 -an -frames:v 300 -c:v libx264 -threads 2 -pix_fmt yuv420p -g 120 -keyint_min 120 -sc_threshold 0 -crf 16 "$dir/long-gop.mp4"
if ($LASTEXITCODE) { throw 'Could not encode the long GOP clip' }
```

Run the following with a fresh directory name for each revision. Keep the same machine, configuration, runtime binaries, Arial font file, input clip, generator versions and trial order. Avoid parallel builds and other heavy workloads during measurement.

```powershell
$cmake = ((Select-String -Path build-dir/CMakeCache.txt -Pattern '^CMAKE_COMMAND:INTERNAL=').Line -split '=', 2)[1]
& $cmake --build build-dir --config RelWithDebInfo --target plane-benchmark gtest-run --parallel
if ($LASTEXITCODE -eq 0) { python -B tests/plane_benchmark.py plane-p0 }
```

The driver writes `environment.json`, per-trial CSV, ASS copies, failure logs, synthetic videos, ground truth arrays and `summary.jsonl` under `build-dir/<name>`. Pair results by case, size, model or mode and trial number. Each timing excludes one warm-up and includes three trials. The summary uses the median and linearly interpolated 95th percentile. With three trials the percentile describes the observed range only.

- Static measurements use 100 targets per trial, 640 by 360, Arial 28 and four decimal places. `mutation_ms` includes the solve. Do not add the standalone `solve_ms` to it.
- Planning uses 25 fps, the same font and a smooth homography at 100 and 300 frames. Count every GDI extent request in planning and projection separately. The drawing run writes the same trajectory for each output mode at 24, 120 and 300 frames. It reloads the bytes and compares every corner to the raw matrix on both language models. `accepted=0` records a candidate rejected by the detached preview. Keep these failures for comparison. The Exact limit is 0.05 storage pixels and Compact uses 1 pixel. For actual libass masks run `--gtest_filter=NonTranslation/motion_track*libass_render.*` from the test runtime directory. Check the visible control and both directed distances in `artifacts/motion-render-precision/*/metrics.tsv` separately from model error.
- For a single directed Similarity run, use `plane-benchmark track-range VIDEO SEED END X Y WIDTH HEIGHT`. Frame numbers are zero-based and inclusive. The endpoints select the direction. Supply at least three frames and a rectangle in storage pixels. The CSV includes the seed and failed samples. A negative `defocus` means unmeasured. For comparisons, keep the same rectangle and count missing endpoints separately from the errors on accepted frames.
- Tracking starts in the middle of each 24, 120 or 300 frame range and runs both ways with each backend. The 768 by 576 real clip at 10 fps uses two 64 by 48 templates. Their top left corners are (398, 199) on the blue sign and (120, 8) on a window. Retain the sign even on early stops and use the window for full-range decode timings. This clip has no labeled geometry. Synthetic clips use 320 by 180 at 25 fps, seed 20261223 and a centered template. Cases isolate 12-pixel steps, varying contrast and offset, a 16-pixel occluder and projective tilt. All frames except the supplied seed count as visible, including partial occlusion. Success requires an Ok result and all four corner distances at most 1 pixel. Reported successes outside this limit are false successes. Failures and unvisited frames remain in the denominator. Corner P95 pools all four distances on all reported successes, including false ones. `worst_corner_p95` uses the maximum distance per reported frame as in the [tracking study](../docs/motion-track.md#synthetic-comparison). An empty pool has no percentile.
- `decode_crop_ms` times batch callback work, `registration_ms` sums `motion.registration`, and `plan_and_projection_ms` includes snapshot conversion, Compact planning at four position decimals and projection when a candidate exists. `total_ms` spans analysis through planning and includes dispatch. Compare stops, read counts, plan status and outlines before interpreting speed. A rejected plan has no projection cost. Peak working set covers the whole case process including warm-up and decoder state.

### Local edge and corner queries

Run `build-dir/RelWithDebInfo/plane-benchmark.exe features` on an idle machine. Each row covers 512 queries with fixed offsets from −8 to +8 storage pixels. The timer includes BGRA sampling, feature selection and fitting. Frame generation, error scoring and CSV output are outside the timed region. Keep the maximum alongside the median and P95, including scheduling delays.

The fixtures use a bright quadrant at 1080p and 4K with a sharp transition, antialiasing, blur, a rounded corner, partial occlusion or simulated block and pixel noise. Ground truth for a rounded corner is the intersection of the extended straight sides. Flat fields and repeated stripes are negative controls. A miss is an absent positive result. A false snap is any result on a negative control or an error over 0.25 px. Edge error uses the worse endpoint distance to the true line. Corner error uses Euclidean distance.

### Writeback controls

| Contract | Representative tests | Current owner |
| --- | --- | --- |
| Authorized changes preserve mixed runs and valid resets | `motion_track_apply_plan.similarity_preserves_font_color_and_reset_scope_with_equal_geometry`, `motion_track_compact_pixel.mixed_font_and_named_reset_preserve_every_run_without_optimization` | ASS evaluation supplies effective runs. The planner selects writable channels and preserves reset scope. |
| Recovery permits preview only | `perspective_ass_state.recovered_scalar_values_are_readable_but_not_writable`, `recovered_reset_names_keep_the_preview_and_write_boundary`, `motion_track_apply_plan.unsafe_placement_and_time_sources_reject_the_whole_selection` | The language core supplies argument spans and binding. Perspective capture and rewriting still check recovered scalars and named resets. Exact placement requires `ExactPlacementArguments`. |
| Geometry and coverage checks | `motion_track_geometry_apply.invalid_projective_frame_rejects_the_whole_plan_without_mutation`, `motion_track_apply_source.bounded_losses_are_reported_per_line_and_missing_end_blocks_apply`, `motion_track_apply_plan.interactive_output_holds_gaps_and_accepts_an_isolated_correction` | Strict planning rejects missing endpoints. Interactive output can hold a valid pose within the tracking direction and accept explicit frame corrections. Unsafe geometry still blocks publication. |
| Dependencies and repeated application | `motion_track_apply_plan.source_checks_the_effective_parenthesized_reset_style`, `motion_track_apply_source.changed_style_or_timecodes_rejects_reapply`, `compact_exact_round_trip_reuses_baseline_and_preserves_other_lines` | `VisitGeometryResets` still collects recovered spellings. The apply source owns live row checks and the original baseline. |

The scalar cases read `\frz12junk` as 12 degrees and `\fscx80(,150,2)` as 150 percent. Both diagnose recovered geometry and reject replacement. `\rMissing((Alt))` reads the Alt style, blocks static writeback as a named reset, and changing Alt invalidates the tracked source. Keep these checks separate when replacing consumer logic.

## Perspective language comparison

Include `motion_track_apply_source.preview_splits_compact_motion_outside_the_vsfilter_grid_budget` and `motion_track_geometry_preview.*` for the detached preview's target rejection, Compact fallback, frame interval and time quantization controls. The parameterized serialized precision suite checks the original trajectory for VSFilter grid rejection, then checks both copies on an in-budget trajectory with the independent reader. It also verifies live row identity and history isolation. The renderer smoke checks eight Exact events and two Compact events at 0.075 pixels, then one Compact event at the inclusive 0.125-pixel boundary. It reloads `exact-motion.ass` and `compact-motion.ass` at eight frame starts on black and white. At 300 ms both CSRI builds must distinguish the Compact anchor at Y = 121.875 from 122. A one-pixel horizontal shift must remain visible at every sample.

Run `gtest-run --gtest_filter=perspective_ass_state.*:perspective_apply_plan.*:*motion_track*serialized_precision*:*motion_track_independent_ass_consumer*` with GoogleTest XML output. The serialized affine and homography cases compare libass and VSFilter model values to an independent reader after ASS write and reload. For each source event the reader checks the protected drawing and projects its four corners against raw tracking matrices at each frame. The XML properties record checked corners, maximum storage-pixel error and the worst frame. These are model and geometry checks. Separate renderer tests cover sampled masks.

## Perspective preview budget

Daily runs check representative drag positions for successful solves, output
precision and error bounds. Run the full timing sweep separately on an idle
machine with the same configuration before and after a change.

```powershell
cmake --build build-dir --config RelWithDebInfo --target test-perspective-budget
```

Both checks retain the 8 ms mean wall-time limit. Keep each run's
`build-dir/tests-runtime/preview-budget.xml` before repeating it.
`costed_preview_ms` covers 100 prepared solves and `tag_solver_ms` covers
200 standalone solves. The preview also records thread CPU time to help
distinguish scheduling delays from extra computation.

## Perspective renderers

On Windows, build `test-perspective-renderers` for strict acceptance with
libass 0.17.5, xy-VSFilter 3.2.0.810 and the required fonts installed.
The target rejects an empty selection or any skip, including skips in isolated
workers. Ordinary GoogleTest runs still exercise available renderers and
report missing prerequisites as skips.

Perspective's Windows renderer checks use xy-VSFilter through its CSRI DLL.
Place the matching architecture's DLL at `artifacts/xy-vsfilter/VSFilter.dll`
and run the following from the repository root after configuring `build-dir`:

```powershell
$env:AEGISUB_XY_VSF_DLL = (Resolve-Path artifacts/xy-vsfilter/VSFilter.dll).Path
$env:AEGISUB_XY_VSF_REQUIRED = '1'
$env:AEGISUB_XY_VSF_VERSION = '3.2.0.810'
cmake --build build-dir --config RelWithDebInfo --target test-aegisub --parallel
```

To verify the production provider path, put the verified x64 DLL in the
executable's `csri` subdirectory and run the following with Arial available.
The optional second argument selects a CSRI renderer by its advertised name.
The smoke test rejects fallback and compares both providers at 999, 1000 and
1001 ms against distinct static anchors. It uses the real ASS serializer,
which the unit test executable replaces with a fixed payload.

```powershell
cmake --build build-dir --config RelWithDebInfo --target aegisub_core_smoke
& ./build-dir/RelWithDebInfo/aegisub_core_smoke.exe build-dir/provider-core pf-xy-vsfilter_textsub
```

Run `lua_assfile.*language*`, `lua_assfile.geometry_queries_*`, `lua_ass_module.*` and `ass_file_app.language_*` for staged ASS queries, read-only cancellation, source ownership and host grants. Compare R02 against the STC LanguageComparison check. The `test-automation-runtime` target loads Cycles/Semantic through the real macro loader. It samples a staged position and rectangular mask, restores the row, applies a local blur and checks that only the intended text changes in one commit.

Run the restore check from the repository root with a fresh output directory. Use an isolated executable directory containing just the intended CSRI library under `csri/`. Record its path, file version, architecture and font environment alongside the reported libass version. The requested provider name must match. For VSFilterMod use `vsfiltermod_textsub` with its own executable directory.

~~~powershell
& ./build-dir/RelWithDebInfo/aegisub_core_smoke.exe build-dir/restore-1 pf-xy-vsfilter_textsub --check-restore
~~~

The [fixture](fixtures/ass-language/restore.ass) separates R02, a B-only edit and an unselected alias. The edit uses the default model pair even when observing another CSRI binary. Each provider compares the saved and reloaded candidate with explicit borders on black and white at every 25 fps and alternating 33/50 ms frame plus boundary samples. This tests compositing, not raw alpha. Negative controls must differ during each active window. The 1000 ms reference must also differ from the previous 25 fps frame. Compare `frames.csv` per provider across four processes. A mismatch retains the first 640 × 360 BGRX frames alongside the candidate. The last CSV row identifies time and background. Replay with the same fixture and a new directory.

A separate `reset.ass` edits only B in the first window after the named style and bare border reset. The host reloads that file and compares it against explicit widths 5/8/5 on libass and 2/8/2 on the VSFilter builds. The negative changes only C to the other baseline. The remaining windows must match the original on both backgrounds. Mod observes the default pair’s output and receives no editing permission.

For each of the 22 final properties the host first rejects an expired context and checks that ABC is unchanged. It publishes the current batch, writes `property-<name>.ass` and checks the reloaded script against the published one. Each provider renders the reloaded file at 0, 500 and 1999 ms on black and white against a hand-written reference. A separate 500 ms control adds the same karaoke or shadow setup to both texts when needed to expose an otherwise hidden channel. The reference must differ from unedited ABC with that setup.

Six more candidates use the same publication, stale context and reload checks. `local-blur.ass` changes B and restores zero before C. The negative keeps the blur on C. The three `border-*.ass` files distinguish editing the common source, setting both axes and changing X only. `keep-position.ass` and `adopt-position.ass` exercise both S03 choices against the original placement and a competing static anchor.

`blur-window.ass` changes the transform to a quadratic ramp from 0 to 8 over 200–1000 ms. Compare the reloaded animation with independent static radii on both frame schedules, including samples around the original and new endpoints. At 600 ms a linear ramp gives 4 instead of 2. `shared-font.ass` changes Courier New to Arial for one direct use and one named reset. The third event retains Times New Roman. The host rejects an incomplete selection and an expired context before saving the authorized change. Nine samples on black distinguish the three windows.

The five output presets operate on two consecutive one-second copies of `Optimize` followed by unselected XYZ. Each stale export must fail before creating a file. The four exact presets compare the reloaded output with the original at every restore timestamp on black and white. Consolidation alone merges the first two windows. The blur budget allows 0.5 px of radius change per selected event. The rounded copy must visibly differ there and match an independent radius of 1, leaving the third window unchanged.

The same command exercises empty and zero family resets with three distinct installed families (Arial, Courier New and Times New Roman), relative size, scale, spacing, edge blur, shadow axes and charset restoration. The libass charset control starts with Hebrew to expose automatic direction. CSRI uses a charset change that must visibly affect the installed font selection. Indistinguishable controls fail the check. Geometry controls cover mixed soft breaks, drawing scale, baseline retention across text mode, legacy alignment, rotation and shear tag order. They compare the first placement in S03, implicit and displaced rotation centers, a 90-degree drawing rotation with different script and storage aspect ratios, five inverse rectangle animation samples, both orders of a scaled vector mask and a rectangle, and the visible coverage of two identical events on shared and separate layers. The additional geometry checks run in memory after the CSV comparisons. The combined mask has a separate last-scanline expectation for VSFilterMod 2.5.2.7.

The prefix conflict test permutes a size animation, a zero random strength, a vector mask offset and a static position in all 24 orders. The host uses MT19937 with seed `0x6c4` to select 250, 500 or 750 ms for each order. It compares the event snapshot and the rendered frame with the expected font size and position. Two separate controls change only the size or only the position. A mismatch reports the input and time.

The motion extension controls draw a rectangle and place a competing static anchor after each motion. They compare the three Mod paths with static anchors, test coincident initial points and reversed times, and distinguish a vector mask offset from a placement on the other targets.

The workspace observation at 500 ms uses the three-coordinate position followed by a depth reset and a competing anchor. It counts visible BGR changes against black. The 32 by 24 drawing covers 768 pixels on both VSFilter builds and 848 on libass with its antialiasing fringe.

For each renderer, [FormCoverage](smoke/core_smoke.cpp) checks the 59 non-function names and 27 function names against the definitions in both directions. It requires a passing frame control for every non-function name and each of the [51 argument forms](../docs/ass-language.md#parenthesized-forms). It counts the selected input command after the comparison and checks its target binding. For functions it also checks the authored argument count and read-only status. Only `blur`, `bord` and `alpha` may expose editable scalar syntax in these samples. The 22 property cases use the generated candidate as input. Other cases include opposing rotation and shear resets, separate shadow axes, karaoke, style resets and Mod prefix collisions. A reference frame or an unrelated setup tag cannot supply a missing control. This check covers the listed samples only. It does not establish a general projection for three-coordinate placement or evaluate arbitrary scripts.

The 16 entries in [OverloadFrames](support/ass_language_cases.h) pair each common transform, linear move, fade and clip argument count with a reference and a contrasting frame. The definition test checks the independent form list and model results. The two direct renderer tests and the host smoke test consume the same triples. Vector controls reverse the winding and rescale coordinates because rectangular clipping can have different edge coverage.

The VSFilter inline markup controls compare nested bold, signed font size, numeric black, persistent outline width and the millisecond karaoke clock with independent ASS controls. The language tests keep the libass literal edit path separate and check that staged Lua queries return spans in the authored text.

The renderer script controls use only [controlled.lua](fixtures/ass-language/controlled.lua), which returns fixed styles and a size selected by the event clock. Both the explicit and direct clock calls switch from size 60 to 70 at video time 2000 ms in an event starting at 1000 ms. Static styles distinguish the frames at 1999 and 2000 ms. The other two renderers retain size 40. Run from the repository root. A global named `fs20` intercepts the complete scalar spelling, while `fs20.0` remains an independent built-in control. The workspace test supplies a nonexistent path and verifies that changing the header invalidates Mod dispatch without loading any file.

The Mod texture controls use [tile.png](fixtures/ass-language/tile.png), an opaque 8×8 RGBA fixture whose red and green channels encode column and row in steps of 30, with blue fixed at 90. Run from the repository root. All four layers have static and animated offset samples. The language model receives explicit load results independently of those renderer checks.

Gradient controls sample the primary fill, a future karaoke syllable, the outline and the shadow. On standard targets, compare each gradient or texture with the unchanged layer and an ordinary channel change. Use a green shadow so that changing alpha is visible on black. The four-color rectangle checks orientation at all four visible corners and the center. Light loss from the Mod gradient alpha calculation is observable even with four equal opaque colors.

Each successful run writes a UTF-8 `forms.tsv` beside each provider's `frames.csv`. Compare the 110 case-sensitive form IDs, including both `k` and `K`. Each row records the first passing control for that form, its video time in milliseconds, the source tag's zero-based UTF-8 byte start and length, the bound name and binding, scalar syntax editability, decimal field masks, impact state, affected ranges and the complete event text. Ranges use `start+length:field:state:coverage:reason`. The model receives the 640 × 360 surface and explicit availability of the test tile. The Lua control uses the trusted fixture in the renderer only. Exact and compatible controls must have an affected range. Ignored bindings must pass `Impact::NoEffect()`. An empty range list alone cannot prove that a command is ignored. Use the binding and impact state as well. The report measures the model alongside the frame comparison. It cannot attribute pixels to one tag or authorize an edit.

The model and restore smoke share six curve forms and three jitter forms in [ass_language_cases.h](support/ass_language_cases.h). Independent form lists reject a missing or duplicated case. The model checks binding, argument count and sources. The smoke compares static placements, swapping the expected and contrasting positions for standard targets. The radial midpoint in script space differs from the observed Mod grid by one eighth of a pixel.

Jitter controls compare a seeded rectangle against static positions immediately before and at a period boundary, with a zero period and with a delayed event start. The Lua sample uses a delayed start to distinguish the video clock from event time.

Distortion controls compare normalized corner changes with independently scaled rectangles. The model also checks the middle of a trapezoid to distinguish bilinear mapping from a uniform scale.

Mod blend checks sample the BGR channels inside an opaque rectangle over gray 90 for eight named modes. They also check decimal spelling length, case, a future transform and a bare reset. The black-background text sample detects the shorter bold prefix on the other targets.

Mod random path controls compare a shared strength with three separate axis writes and use an alternate seed to expose accidental equality. Fractional strengths and animated hexadecimal seeds have independent static references. The two standard targets read the reset prefix instead.

Mod blur controls compare both orders of unequal positive strengths against the larger isotropic kernel. A zero axis distinguishes horizontal from vertical convolution. The Lua query checks the two interpolated strengths before rasterization.

Mod run controls use independent placement for horizontal and vertical offsets, an authored static orientation, depth interpolation and an early orthographic switch. The other two providers must match the shorter size and rotation prefixes. The staged Lua query checks that the Mod offset and the libass size have separate values and sources.

The moving origin controls rotate a drawing by 90 degrees. A second static origin exposes which slot the renderer used. The Mod references cover the full event and an explicit window in both orders, plus coincident times.

The legacy alignment controls use style 2 and a later `\an3`. A recovered top-left position must match `\an7`, while missing and out-of-range values retain the style. Both must reject the later alignment.

The hex controls use white with alpha 64 to distinguish reset, zero and a preceding nonzero write. Compare uppercase empty prefixes and lowercase prefixes with digits on both the primary color and alpha aliases. The animated alpha sample at 500 ms distinguishes immediate reset from interpolation toward zero.

The switch controls start with bold, italic, underline or strikeout enabled and compare an alphabetic argument with explicit on and off states. Soft breaks distinguish \qbad from \q2px. The model uses enabled style defaults and wrap mode 2 to distinguish empty resets from zero.

E09 checks both rectangle modes against integer drawings at 1:1 scale. The static and animated controls shift one edge or the whole rectangle by one pixel. Even and odd starting coordinates distinguish rounding the endpoint from rounding the interpolated value. A negative starting edge moves into view at 500 ms.

The vector mask motion comparisons use a fixed anchor and a contrasting static path. They check two, four and six arguments, reversed and equal times and duplicate offsets. Only the Mod build moves the mask. The model tests vary PlayRes independently of a 640 × 360 surface and keep rectangle occupancy separate.

The scale controls use integer endpoints sampled halfway to distinguish fractional sizes and per-axis percentages from integer-prefix parsing. They compare the two-axis extension with independent X and Y writes, and check empty resets at 0, 500 and 1000 ms. The model checks the prior axis sources and missing time separately.

The `source-{blur,bord,alpha}-{prepend,replace,remove}.ass` controls check all nine scalar source edits. Each case checks original bytes, exact patch and saved script, then compares 0, 500 and 1999 ms on black and white. Independent references use equivalent decimal spelling, separate border axes or four explicit alpha channels. Removing the only command leaves `{}` in the file and must render like plain text. These cases use uppercase `&H` for alpha. Preserving a lowercase prefix during a source edit does not make it effective on a renderer.

Run `ass_semantics.*argument*`, `ass_semantics.reset_parentheses_*` and `font_face_selection.*parenthes*` together. Check numeric suffix conflicts, leading empty slots, empty lists, source spans and the shared-font rejection separately. The source spelling and renderer argument can differ. Run the separate `font_collector_state` CTest for raw versus effective font requests and `SubtitleOutput.ParenthesizedEmphasisUsesTheRenderedArgument` for the SRT and STL bytes. Pair `SubtitleOutput.EmphasisKeepsTheFirstNonemptySlotBeforeTrailingText` with `ass_font_state.effective_switch_slots_preserve_the_original_request` and `perspective_ass_state/perspective_font_switch.*` for the same switches with omitted slots and trailing source.

The `ass_syntax_tree.command_padding_*` and `ass_semantics.padded_commands_*` cases verify UTF-8 byte offsets, whitespace leaves, position occupancy and read-only transform children. Keep `ass_workspace.spaced_reset_*` in the same run to check shared font authorization.

Run `SubtitleOutput.*` to check composed cues at millisecond boundaries. The file tests compare nested SRT tags, STL text bytes and TranStation cue flags against hand-written expectations. In the overlap fixture, B is upright and the following reset makes C italic again. Check the shared interval and the single-source tail separately.

Use the `SubtitleOutput.Stl*` file tests to check hard spaces in earlier words, a hard break immediately after a space, switching between modes 1 and 2, an empty wrap command and overlapping cues. Read the text field at byte 1040 and check 0x8A row breaks and 0x8F padding independently of the renderer controls.

For style references, compare `ass_style_resolution`, `ass_semantics` and `ass_workspace` on a space and a tab after the backslash, a trailing tab and a space before the style name. Rename Alt to Longer after a multibyte character. Check the exact resulting bytes, the old snapshot after changing the outline and the refusal to change a shared font through a padded reset.

The aggregate `test-aegisub-all` runs `test-font-collector-state` separately from `gtest-run`. Its recording lister checks the family, character and charset on each side of a padded reset. Pair `relative_size_uses_the_effective_slot_without_replacing_its_source` with `ass_font_state.signed_size*` and `font_variant_audit.recovered_relative_size_blocks_style_changes` to verify the requested height, original spelling and rejected style change. `font_face_selection` checks the scale, inherited style and stop point for a preceding bold override.

Run `font_face_selection*` with `ass_semantics.scale_and_size_readers_are_target_specific` and `ass_semantics.combined_scale_prefix_is_immediate_on_standard_targets`. Check the order of reset and animation, missing closing parentheses, inherited animation and exact insertion bytes. A fifth transform argument must leave inherited animation protected. A bare axis inside a valid transform requires inserting the new value after the transform while preserving the other axis. On Windows, run `dotnet run --file tests/gui-automation/select-font-enhancements-native.cs -- EXE NEW_ARTIFACT_DIRECTORY` to check the live preview, saved events, undo and per-axis warnings in the native dialog.

Run `lua_assfile.language_batch_*`, `lua_assfile.read_only_language_*`, `lua_assfile.language_query_*` and `automation_neutral_runtime` together. Compare ordered Lua samples with the single-query results, including R02 reset sources, repeated requests, staged style and header changes, UTF-8 spans, coroutine calls and results retained after cancellation.

The `automation_neutral_runtime` scalar cycle checks a staged move and origin in shared and separate delayed transforms on all three language targets. At 500 ms the move must already be halfway through its own 1000 ms window and the origin must be set. The cycle also runs Karaskel on a copy of a staged row. Verify top-level marker precedence, literal backslashes after comments, nested transforms, UTF-8 effect names, furigana and carry-over without changing the staged row.

Run `host_boundary_policy.ass_readers_do_not_own_edit_policy_or_candidates` to check the local include closure of the readers and the location of edit checks. Run `host_boundary_policy.ass_consumers_use_the_core_scanner_and_text_projection` after moving ASS consumers. It checks production includes and tokenizer calls separately from the legacy compatibility tests.

Run `ass_semantics.family_slot_and_zero_are_resolved_before_trimming`, `ass_font_state.family_slot_and_zero_are_resolved_before_trimming` and `visual_geometry_link.family_reset_restores_vertical_font_restrictions` together. Keep a horizontal override after a reset as the positive scale control. Check the translated clip coordinates separately. Run `ass_semantics.transform_family_is_static_even_before_its_window`, `ass_semantics.vertical_text_depends_on_the_target_and_visible_runs`, `visual_geometry_link.transform_family_obeys_static_write_order`, `visual_geometry_link.either_target_can_require_vertical_text_protection` and `host_boundary_policy.linked_geometry_consumes_source_facts_and_evaluated_font_direction` with the staged `Cycles/Semantic` macro. The policy test guards against local parsing in the linker. Run `visual_geometry_link.pose_changes_require_content_on_both_sides_to_split_runs` to distinguish a trailing drawing reset from one followed by text. Check that whole-line translation remains available. `origin_only_endpoint_reports_pose_conflict_first` and `leading_reset_writes_rotation_before_combined_scale` check the rejection reason when multiple restrictions apply. Behavior tests cover the transform clock, drawings and the HTML target split. `ass_font_state.family_round_trip_preserves_effective_slots_and_padding` checks that a space or tab after the closing parenthesis cannot drop the effective family.

For Perspective, run `perspective_ass_state.zero_family_restores_event_font_and_preserves_visible_runs` and `perspective_ass_state.recovered_axis_suffix_is_preview_only`. Check both Apply and direct rewriting. Compare font resets against an explicit event family and use the preceding family as a negative control.

Run `motion_track_stabilize.similarity_uses_the_effective_scale_and_rejects_target_conflicts` with `motion_track_debug_bundle.*`. Check that a twofold zoom after a bare `\fsc` uses the restored scales, a padded reset retains its spelling, and one ambiguous line cancels the selection.

Run `motion_track_stabilize.growth_*` and `motion_track_stabilize.compensation_covers_text_before_the_first_override`. Reverse the single-axis and paired commands, compare the visible runs with compensation enabled and disabled, and use a colored shadow on black for the pixel controls.

Run `perspective_ass_state.recovered_position_and_origin_are_preview_only` to check the preview coordinate, Apply blocker and direct rewriter together. Keep a signed valid placement as a positive control.

Run `motion_track_apply_plan.unsafe_placement_and_time_sources_reject_the_whole_selection` with a valid first row and a malformed second row. Require zero events and unchanged sources even when the renderer can recover an anchor. Check ordinary signed coordinates separately.

Run `ass_compat_parse.float_prefix_allows_only_one_leading_sign`, `visual_geometry_link.repeated_signs_recover_zero_but_do_not_authorize_linked_edits` and `motion_track_apply_plan.unsupported_source_animation_rejects_all_selected_mutations` together. Check positive and negative references separately from the zero fallback. Keep malformed style loading separate from override recovery.

Run `visual_ass_edit.unsafe_mask_sources_block_direct_and_selected_edits` with `visual_edit_controller.vector_invalid_selected_or_active_geometry_blocks_the_entire_batch_and_rebind_recovers`. Pair `rect-fractional-edge` and `vector-zero-level` with the valid handles in `rect-corner` and `vector-node` under both standard providers. Check capture immediately after the press and compare the saved ASS. For compact paths compare the translated coordinates and render against a spaced reference and a control with signs removed.

Run `motion_track_geometry_tags.*`, `visual_geometry_tags.*` and `motion_track_apply_plan.recovered_clip_*` together. Check byte preservation on failure, including a valid origin before an invalid mask, an incomplete outer transform, and a second selected line that invalidates the whole plan. Compare the fractional rectangle against independent integer references on each renderer. For a level-2 vector plus an inverse rectangle, compare the translated result to a hand-authored level-2 reference at native size and downscaled. Test both missing masks and stale coordinates. Re-encoding at level 6 can change coverage despite matching script coordinates.

Run `perspective_ass_state.recovered_pose_*`, `perspective_ass_state.animated_pose_*`, `motion_track_apply_plan.source_checks_the_effective_*`, `motion_track_apply_plan.similarity_rejects_recovered_*` and `font_face_selection.parenthesized_reset_*`. Verify the resolved style after a leading empty slot, preserved source bytes, snapshot invalidation on style changes and independent rejection by the rewriter.

Run `visual_edit_controller.static_pose_*`, `visual_ass_edit.empty_pose_axes_*`, `ass_semantics.pose_exponents_*` and `visual_geometry_link.recovered_pose_*` with both shear overflow cases. Check the first run separately from later text and animated values. For linked clips, include a combined scale reset with a letter suffix, an invalid single axis and a duplicate rotation written with both `fr` and `frz`. Each rejected plan must leave the entire edit list empty. Compare each axis with a hand-authored decimal reference and omit it in a negative control. Mod uses integer prefixes for axis scale.

Run `visual_edit_controller.rectangular_and_vector_masks_*`, `visual_ass_edit.writing_one_mask_*` and `visual_ass_edit.clip_writes_*` with the vector handle suite. Reverse the path and rectangle directions independently. Check exact bytes in later blocks, nested transforms and rejected empty slots. For frame comparisons remove each mask separately and require both controls to differ from the mixed result.

Run `visual_ass_edit.writing_one_override_*` and `visual_ass_edit.explicit_position_*` for manual writeback. Check the exact font spelling, parameter spaces, empty block and later movement. Reapplying the same position must leave the output unchanged.

Run `visual_ass_edit.first_valid_placement_*` and `perspective_ass_state.*` with `motion_track_apply_plan.*` for shared placement. Include `visual_edit_controller.toggle_*` and `visual_geometry_link.*`. Check that replacement preserves `\moves3` and `\movevc` after the new anchor. Reverse the order as a control on both standard renderers. Contrast escaped placement and fade commands with escaped plain text in the second selected row. When toggling a position to a stationary move, check both handles, the overlapping square corner and the absence of a hit at the later position. A five-argument move followed by a valid position permits a static preview while still blocking Perspective Apply. A nonnumeric start or overflowing end must fail strict capture. In `motion_track_apply_plan.seed_uses_serialized_event_boundaries_for_whole_line_motion`, the 5–1005 ms event writes as 10–1010 ms. The frame at 510 ms must use the exact midpoint.

Run `ass_tag_definition.alignment_*`, `motion_track_apply_plan.alignment_*` and `visual_ass_edit.geometry_read_*` for alignment. Check both orders of `\a` and `\an`, invalid prefixes that still occupy the first slot, and `\alpha` as a negative control.

Run `OverridePosition.*` and `subtitle_edit_ops.*` for cross-row style commands. Check both directions across drawings and compare the written tag with the intended text boundary. Clear Text must preserve the original bytes of every retained block.

Run `align_video_fade.*` and `motion_track_fade.*` together. Verify both replacement and stripping with a mixed transform, later animated alpha, channel-specific alpha, empty blocks and padded arguments. Compare both ramps against a stale first fade because the plateau can match.

Run `export_framerate_transform.*` with padded movement times, nested fades, empty fade slots, numeric and literal suffixes after the closing delimiter, and a second row whose karaoke time overflows. Compare exact source bytes and both endpoints of the earlier row after failure. Exercise ordinary `GetText()` separately from export. Pair `Resampling.scales_absolute_size_slots_and_preserves_signed_deltas` with `ass_semantics/size_dependency.*` and `perspective_ass_state.signed_font_size_uses_the_effective_slot_and_current_height` to check source bytes, dependencies and write refusal independently.

Use `Resampling.*` to compare compact paths, tab-separated cubic endpoints, incomplete tails and animated inverse clips. For a level-2 clip, a (10,20) script offset adds (20,40) before resizing. A later invalid level must leave earlier rows, headers, styles and undo history unchanged.

Compare the `drawing_*` cases in `ass_dialogue`, `ass_semantics`, `lagi_character_count` and `Resampling` with `ass_syntax_tree.parenthesized_drawing_*` and `SubtitleOutput.DrawingProjection*`. Check that only the drawing payload scales and that SRT and STL both retain the following text.

Run `lua_ass_module.argument_slots_*` for empty slots, nested commas and owned arrays. `automation_neutral_runtime` exercises Clean Tags on literal commands, nested positioning, six-argument motion, vector clips, adjacent syllables and cancellation after a staged edit.

Run `automation_neutral_runtime` from the repository root to exercise the bundled Strip tags macro. Check literal braces, empty blocks, drawings, malformed input, the untouched second row and a single history entry.

For karaoke, compare `ass_karaoke`, `subtitle_edit_ops`, `export_framerate_transform` and `lua_assfile` with the staged `ass-cycles.lua` macro. Check that the legacy script sees 800–1200 ms for the last syllable in `{\k20}A{\kt80\K40}BBBB` and that each target reports 80–120 cs at half sweep. Test overflow in the numeric prefix, conversion to milliseconds, addition to the event start and accumulation. Keep the first row intact when the second row cannot split.

The timing controls reuse the hand-written H01–H07, M01–M02, T01–T02, C01–C03, O04, F01, F05 and B02 frames from the [language cases](support/ass_language_cases.h). Each provider must match the reference and differ from the negative at the specified millisecond. The production CSRI path handles conversion to ticks. Additional controls check nested size and rectangle clocks, static mask replacement, reversed motion and transform windows, empty animated resets, the time reader with and without explicit acceleration, fractional karaoke timing, empty syllables and multi-glyph sweeps. The Arial lam-alef control checks a joined presentation form, an intervening non-joiner and the difference between a sweep and an instant switch. A separate drawing moves on black at every active timestamp and restarts in each event. It must match the static placement and differ from a one-pixel shift. At 1328 ms both CSRI builds also distinguish x = 407.875 from 408.

For the optional provider study, use a fresh output directory per process. The third argument enables CSV output after the boundary checks. Pass all CSV paths from the same study to the reader in one command. It checks the provider set, frame order, positive BGR mass and static drift. Each pass must match the first pass of the first report in mass and horizontal centroid for each provider, sample and time. First and warm draw times are reported separately per process. The load time repeats in the CSV for each frame of the same event. The study has no speed threshold. See the [measurement conditions and limitations](../docs/ass-language.md#provider-study-and-decision).

```powershell
& ./build-dir/RelWithDebInfo/aegisub_core_smoke.exe build-dir/provider-study pf-xy-vsfilter_textsub --render-study
python tests/smoke/ass_render_study.py build-dir/provider-study/render-study.csv
```

For the [ASS language matrix](../docs/ass-language.md#capability-and-evidence-matrix), run the same binary with the environment above. The hand-written definition samples check name coverage and binding, the run cases check resets and provenance, and the G01–G14 and H01–H07 controls compare both binaries with contrasting frames. H08 checks an unclosed fade in libass only. J01 checks repeated static channels. Run both renderers' `output_timed_experiments_disagree_between_samples` for static joins, fade restarts, held positions and transform endpoints. Pair these with `ass_file_app.optimized_*` for file round trips and `ass_semantics.output_*` for the independent candidate sets. Keep the model and renderer results separate.

```powershell
& ./build-dir/RelWithDebInfo/gtest-run.exe '--gtest_filter=ass_tag_definition.*:ass_semantics.*:ass_workspace.*:perspective_libass_render.language_*:perspective_libass_render.output_copies_match_independent_color_and_axes:perspective_vsfilter_render.language_*:perspective_vsfilter_render.verified_static_*' '--gtest_output=xml:build-dir/ass-targets.xml'
```

Also run `perspective_vsfilter_render.verified_static_copies_match_visible_controls`
with the pinterf 3.2.0.810 binary. The isolated CSRI worker checks all three
border intents, both S03 choices and every generated output copy against
handwritten controls. It compares BGR on black at 500 ms in a 2 s event,
640 × 360 script and frame, scaled borders, Arial 40, 100% scales, alignment 7,
white fill and green outline of width 2 with no shadow. The fourth byte is
unspecified. A version skip supplies no evidence. BorderActions also mutates
a VSFilter-only style alias during confirmation and checks the field and both
values in the warning. The CSRI controls cover an HTML comment hiding a
position and a font element overriding both border axes.

Check that both frame tests ran. Each sample compares the input with a static
reference and a visibly distinct control. C04 uses opposite red references
for the two renderers at 3 ms. The libass case requires API 0.17.5 and
records the loaded module, font provider and selection in XML. The CSRI
worker checks the loaded path, identity and file version. For a separately
verified build of xy commit `532b7569` made with its version script, set
both the DLL path and version `3.1.0.775` explicitly. That source still
advertises the generic VSFilter/TextSub 2.39 identity. A version number
alone cannot prove source provenance. Record the artifact origin and hash.
Without renderer binaries the model suites can run independently.

The version pin identifies the DLL used to establish the current renderer
regressions; set it to the exact file version under evaluation. The checks
also verify the CSRI renderer identity and report its version, without falling
back to another renderer. An absent DLL skips these checks in ordinary unit
runs; `AEGISUB_XY_VSF_REQUIRED=1` makes absence a failure. A configured but
unloadable DLL, wrong renderer identity, or version mismatch always fails.
Without an explicit DLL, discovery checks the executable's `csri` directory.
Each renderer test runs in its own child process with a 30-second deadline;
a timeout fails the test and terminates the child with a bounded cleanup wait.
The drawing matrix covers `\p2`, positive and negative `\pbo`, alignment,
and unequal script/output resolutions. The text matrix covers Latin, CJK,
vertical CJK, explicit line breaks, and spacing; each case verifies its requested
GDI face and reports an explicit font skip if that face is unavailable.
The text cases also cover unequal X/Y output scales with unrotated and rotated
glyphs, keeping glyph size and character spacing under their distinct renderer
scaling rules. Use
`--gtest_filter=*perspective_vsfilter*` when running only these checks, since
the parameterized suites include an `xy/` prefix.
The existing `perspective_libass_render` cases provide secondary compatibility
coverage. Neither renderer's pixel checks claim subpixel text layout accuracy.

Run the Windows UIA correctness driver directly after building Aegisub:

```powershell
dotnet run --file tests/gui-automation/gui-automation-uia-correctness.cs `
  --artifacts-path build-dir/dotnet-artifacts/gui-automation-uia/RelWithDebInfo `
  -- `
  --exe build-dir/RelWithDebInfo/Aegisub.exe `
  --open tests/smoke/gui-automation/trim-selected-input.ass `
  --artifacts build-dir/gui-automation-uia-correctness/RelWithDebInfo
```

The entry point runs UIA in a supervised worker process. `--timeout-seconds`
also bounds worker stalls (clamped to 10-30 seconds); a stalled worker and the
Aegisub process it started are terminated together.

## Style Manager confirmation focus

See the [confirmation focus E2E guide](gui-automation/style-manager-confirm-focus-native.md).
It verifies on a private desktop that all three Style Manager confirmation dialogs
(Transfer, Move review, Delete review, Clean review) open with keyboard focus on Cancel,
that immediate Enter dismisses them without publishing any style change, that an explicit
confirmation publishes exactly once, and that Tab navigation still reaches the Clean
preview's strategy radio group:

```powershell
dotnet run --file tests/gui-automation/style-manager-confirm-focus-native.cs -- build-dir/RelWithDebInfo/Aegisub.exe build-dir/artifacts/style-manager-focus
```
