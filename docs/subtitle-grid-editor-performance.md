# Subtitle grid and editor measurements

## Reproduce a comparison on Windows

Use PowerShell 7 and Python 3. Build both versions with the same wxSTC, Skia and tracing support. Use `4a431782d` for the instrumented baseline and `bcf7bc487` for the combined changes. Keep the executables and matching DLLs outside any directory being rebuilt. From the repository root, use a fresh artifact directory for each run and launch one probe at a time.

```powershell
$exe = 'build-dir/RelWithDebInfo/Aegisub.exe'
$root = 'build-dir/perf/example'
pwsh -File tools/gui-resize-probe.ps1 -Executable $exe -Scenario Down -Backend wx -TextCase Short -Artifacts "$root/down"
pwsh -File tools/gui-resize-probe.ps1 -Executable $exe -Scenario Bands -Backend skia -TextCase Ass -Artifacts "$root/bands"
pwsh -File tools/gui-resize-probe.ps1 -Executable $exe -Scenario Pixels -Backend wx -Artifacts "$root/pixels"
python tools/summarize-grid-probe.py "$root/down" "$root/bands" "$root/pixels" --samples -o "$root/summary.json"
```

Pass `-BuildConfig RelWithDebInfo` for a copied binary outside the configuration folder. `result.json` records the executable hash and version, fixture hash, dimensions, options and requested backend. The checkout revision describes the script's working tree. Use the executable hash to identify the tested build.

The probe launches a private GUI test host on an inactive desktop with a disposable profile and `AEGISUB_PERF_TRACE=video,log`. It posts key messages and sends mouse messages to the application's own windows. It waits for paints to settle between actions. The default 20 ms interval is the initial wait before a readiness check. Input-to-paint time starts at dispatch and ends at the trace event for the first completed paint. This excludes the settling delay after painting and the display compositor.

| Scenario | Input and checks |
|---|---|
| `Down` | 60 successive Down keys. The scrollbar position separates stationary and scrolling windows. |
| `Click` | 60 alternating clicks on source rows 0 and 12. `-ClickGap` sets the distance. |
| `Type` | 60 keys cycling through `abcdefg`. Save after measurement and verify the complete first line. |
| `TimeDrag` | 60 waveform motions across the next line's start. Verify the saved end time. `-VerifyGridSurface` also exercises undo and redo. |
| `Bands` | Warm all three shapes, then run full, contiguous, sparse, sparse, contiguous and full in blocks of ten. |
| `Pixels`, `VideoPixels` | Compare each stable grid with a forced full repaint on the same backend. Keep the BMP pairs for diagnosis. |
| `MultiEdit` | Ctrl-select two lines and type three keys in a burst. Check both saved lines and an untouched neighbor after the edit, undo and redo. |

Use `-VerifyGridSurface` separately from timing runs. The probe copies the existing window surface before requesting a full repaint. The summary checks the actual backend of both paints. Run `Resize` without a grid scenario to exercise the original resize probe, including `-PlainTextEditor`.

The summary pairs events in non-overlapping action windows using the Windows monotonic clock. It excludes paints before the first matching synchronous handler completes. `input_to_both_ms` takes the later first paint within each input window, then computes nearest-rank percentiles. A missing paint has no latency sample. The JSON keeps missing, extra, coalesced and fallback counts, plus individual frames with `--samples`. A burst contributes a single latency observation. Inspect these counts even when the script succeeds. A legacy trace can lack work counters or editor timing fields.

## Paired run on 2026-12-12

Windows x64, MSVC RelWithDebInfo, wxWidgets 3.3.1, default STC rendering, 120 DPI. The 1500 × 1000 window gave a 1478 × 708 grid with 1457 px of drawable width, a 20 px row and Tahoma 8 pt. The editor used the system GUI font at 10 pt. The visible columns were line number, start, end, CPS, style and text. Override mode 1 replaced tags. Audio timing used the waveform layout.

Both builds used the same 2,000-row ASS files. Rows start every two seconds and last 1.7 seconds. `Short` mixes Chinese, Latin and Arabic. `Ass` repeats a fragment with border, color, bold and a line break 64 times. Their SHA-256 prefixes were `2484721CAF` and `DCC06C2A0C`. The baseline was `076814faa` with matching work counters and paint logging. The binaries were built before committing the respective source changes, so their embedded versions both refer to `076814faa`. The executable SHA-256 prefixes were `D09C311A` before and `921169AA` after.

For each of `Down`, `Click`, `Type`, `TimeDrag` and `Bands`, run wx Short, wx Ass, Skia Short and Skia Ass. Pair adjacent builds for each combination. Start with before/after, after/before, after/before and before/after for `Down`, then reverse all four pairs for each subsequent scenario. Repeat `Down` and `Type` with `-Dictionary probe`, starting with the reversed order for `Down` and keeping that order for `Type`.

The main comparison requested `en_US` on a system without `en_US.aff`. To repeat the ready-dictionary run, use a disposable runtime with `dictionaries/probe.aff` containing `SET UTF-8` and a UTF-8 `dictionaries/probe.dic` containing four lines, `3`, `Hello`, `字幕` and `مرحبا`. Check `first_paint_spell_ready` for every group. This small Hunspell fixture exercises word splitting, dictionary lookup and error ranges. Its latency does not predict that of a full language pack.

## Navigation and typing

The 56 serial runs produced 3,360 measurement windows, 1,680 per build. Every group used its requested backend. No expected grid or editor paint was missing, coalesced or extra in these runs. No navigation event recomputed column widths. Each Down run had 32 stationary and 28 scrolling samples. Click and Type each had 60 samples.

Times below are **P50/P95 in ms, before → after**. Handler time covers the key or mouse handler for navigation and the STC change callback for typing. To grid and To both start at input dispatch. In all 2,400 windows requiring both controls, the editor finished last, so To both also gives the editor latency. Grid host measures the grid paint itself.

### No ready dictionary

| Backend and text | Action | Handler | To grid | To both | Grid host |
|---|---|---:|---:|---:|---:|
| wx Short | Down, still | 1.73/11.77 → 0.68/1.15 | 10.52/35.95 → 2.14/3.08 | 12.17/47.81 → 3.48/5.11 | 8.61/15.74 → 1.17/1.86 |
| wx Short | Down, scroll | 2.13/3.41 → 1.11/1.98 | 13.08/15.83 → 3.31/5.96 | 15.18/18.39 → 4.98/12.22 | 10.53/12.86 → 1.99/3.29 |
| wx Ass | Down, still | 4.26/6.38 → 0.89/1.29 | 122.89/135.29 → 7.57/9.18 | 132.85/146.83 → 16.90/18.85 | 117.50/130.78 → 6.58/7.95 |
| wx Ass | Down, scroll | 5.32/8.54 → 1.48/3.65 | 132.68/147.12 → 17.55/19.75 | 143.61/161.90 → 28.37/42.58 | 127.56/141.17 → 15.85/17.30 |
| Skia Short | Down, still | 1.79/3.72 → 0.86/2.14 | 5.99/8.45 → 1.82/3.47 | 7.99/10.66 → 3.85/5.94 | 3.89/4.54 → 0.67/1.09 |
| Skia Short | Down, scroll | 2.36/3.07 → 1.25/2.89 | 6.79/9.18 → 2.47/4.22 | 8.65/12.84 → 4.64/7.58 | 4.31/5.61 → 1.03/1.34 |
| Skia Ass | Down, still | 3.79/8.17 → 0.98/4.10 | 13.09/17.43 → 2.23/7.04 | 19.21/23.43 → 7.29/23.75 | 8.93/11.04 → 0.98/1.46 |
| Skia Ass | Down, scroll | 4.96/6.94 → 1.58/6.00 | 16.97/21.41 → 4.50/12.33 | 23.46/29.67 → 10.85/19.10 | 12.05/15.15 → 2.80/3.22 |
| wx Short | Click | 1.81/2.70 → 0.70/1.48 | 11.27/15.39 → 2.45/4.03 | 13.16/17.59 → 4.17/6.18 | 8.89/12.14 → 1.33/1.87 |
| wx Ass | Click | 4.28/6.06 → 1.04/1.40 | 122.56/134.25 → 8.43/10.62 | 133.31/144.85 → 17.80/21.69 | 117.96/129.16 → 6.92/9.12 |
| Skia Short | Click | 1.82/2.53 → 0.74/2.02 | 5.61/7.61 → 1.73/3.07 | 7.69/10.38 → 3.58/6.26 | 3.29/4.25 → 0.58/0.76 |
| Skia Ass | Click | 4.44/10.30 → 1.09/5.63 | 15.06/23.10 → 2.43/7.99 | 22.52/31.62 → 8.35/15.97 | 10.32/12.19 → 0.93/1.30 |
| wx Short | Type | 0.46/1.08 → 0.46/0.80 | 3.00/4.75 → 2.43/3.15 | 4.41/6.55 → 3.87/4.74 | 1.35/1.87 → 0.90/1.12 |
| wx Ass | Type | 0.60/1.00 → 0.59/0.98 | 9.15/11.75 → 5.32/7.09 | 20.29/27.46 → 14.17/19.18 | 7.41/10.19 → 3.67/4.78 |
| Skia Short | Type | 0.44/0.88 → 0.48/0.86 | 2.31/3.41 → 2.15/4.07 | 3.75/5.48 → 3.58/5.68 | 0.81/1.08 → 0.63/0.85 |
| Skia Ass | Type | 0.62/1.21 → 0.61/1.06 | 3.71/5.61 → 3.22/4.22 | 10.13/16.14 → 8.36/11.95 | 1.90/2.60 → 1.56/2.02 |

### Ready Hunspell fixture

| Backend and text | Action | Handler | To grid | To both | Grid host |
|---|---|---:|---:|---:|---:|
| wx Short | Down, still | 1.67/2.26 → 0.84/1.84 | 10.65/13.87 → 2.36/3.36 | 12.45/17.30 → 3.91/7.51 | 8.82/11.36 → 1.31/1.80 |
| wx Short | Down, scroll | 2.33/2.97 → 1.14/1.85 | 13.02/16.74 → 3.32/4.00 | 15.30/19.68 → 4.98/5.84 | 10.60/13.55 → 2.00/2.35 |
| wx Ass | Down, still | 3.78/5.30 → 2.11/22.94 | 117.87/149.63 → 10.03/30.88 | 127.83/163.41 → 21.60/41.58 | 114.22/144.86 → 7.58/9.33 |
| wx Ass | Down, scroll | 4.07/7.00 → 2.60/3.90 | 120.29/138.28 → 18.27/21.83 | 130.77/150.44 → 29.37/33.78 | 114.40/134.19 → 15.46/18.69 |
| Skia Short | Down, still | 2.11/3.97 → 1.07/3.87 | 5.88/8.50 → 2.07/4.89 | 7.92/12.07 → 4.46/12.47 | 3.57/4.69 → 0.74/1.07 |
| Skia Short | Down, scroll | 2.53/5.24 → 1.39/2.50 | 7.09/10.47 → 2.68/3.95 | 9.35/15.26 → 4.85/6.28 | 4.38/5.12 → 1.05/1.30 |
| Skia Ass | Down, still | 3.67/18.09 → 2.42/5.26 | 13.70/30.55 → 3.98/6.91 | 19.99/36.75 → 11.49/15.92 | 9.60/12.75 → 1.12/1.64 |
| Skia Ass | Down, scroll | 4.86/6.60 → 2.74/11.54 | 18.48/22.95 → 5.67/14.84 | 25.87/35.46 → 13.12/22.46 | 13.14/15.83 → 2.67/2.97 |
| wx Short | Type | 0.46/0.98 → 0.46/0.69 | 2.93/4.76 → 2.36/2.98 | 4.84/7.04 → 3.95/5.13 | 1.34/1.82 → 0.93/1.18 |
| wx Ass | Type | 0.62/1.05 → 0.68/1.67 | 10.05/12.22 → 6.17/8.51 | 22.13/29.62 → 18.69/27.07 | 8.12/9.61 → 4.32/5.33 |
| Skia Short | Type | 0.44/0.78 → 0.53/1.46 | 2.48/3.20 → 2.52/7.82 | 4.39/6.08 → 4.67/11.00 | 0.87/1.07 → 0.68/1.19 |
| Skia Ass | Type | 0.65/1.51 → 0.85/2.15 | 4.11/6.07 → 4.38/10.70 | 11.80/16.62 → 13.85/22.63 | 2.23/2.84 → 2.02/2.57 |

### Work per edit

Before the change, navigation projected 36 rows and submitted text for 35. Typing projected 36 and submitted two. The new counts were two projected and two submitted on stationary Down and Click, four on scrolling Down, and one on each keystroke. Each of the 1,200 new editor windows had one basic parse, one style preparation and one style write. Each of the 480 typing traces finished basic parsing and the synchronous change callback before style preparation, writing and paint completion.

In the first implementation (`C64205A3`), counting eagerly checked spelling. With the dictionary ready, dense typing handler medians rose from 0.50 to 1.29 ms on wx and from 0.51 to 1.15 ms on Skia. The final code shares drawing-marked tokens with the counter and defers word splitting and spelling until styling or word selection needs them. The following dense typing measurements separate the final preparation and write phases from paint duration. Spelling operations count the indicator clear and range fills. They are independent of the single syntax write.

| Backend | Dictionary | Parse | Prepare | Write | Spelling | Operations | Editor paint, before → after |
|---|---|---:|---:|---:|---:|---:|---:|
| wx | off | 0.086/0.128 | 0.040/0.058 | 0.006/0.010 | 0.005/0.010 | 1 | 10.22/13.73 → 8.08/9.96 |
| Skia | off | 0.092/0.129 | 0.042/0.059 | 0.006/0.010 | 0.005/0.007 | 1 | 6.02/8.09 → 4.59/6.53 |
| wx | ready | 0.113/0.144 | 0.826/1.064 | 0.010/0.014 | 0.049/0.060 | 130 | 11.27/15.37 → 11.20/15.00 |
| Skia | ready | 0.128/0.159 | 0.969/1.255 | 0.011/0.013 | 0.054/0.067 | 130 | 7.10/9.67 → 8.25/11.74 |

### Repeatability and tail latency

The main comparison showed slower dictionary-enabled typing on Skia and large tail changes in some Down runs. We fixed two additional pairs per case in advance and reversed the order for the second pair. All 1,440 additional windows had the expected handlers, frames and backend. The table reports time to both first paints in ms. The dictionary was ready unless indicated. The pooled column recomputes percentiles over all three comparisons, including the main run, with 180 keystrokes or 96 stationary and 84 scrolling Down samples per build.

| Case | Repeat 1 | Repeat 2 | All three |
|---|---:|---:|---:|
| Skia Ass, Type | 9.50/12.89 → 9.41/12.63 | 10.35/14.37 → 8.96/10.77 | 10.35/15.66 → 9.83/18.84 |
| Skia Short, Type | 4.36/5.79 → 4.31/6.97 | 4.28/7.26 → 3.76/6.28 | 4.35/6.08 → 4.23/8.89 |
| wx Ass, Type | 20.13/23.96 → 16.44/28.39 | 23.31/30.52 → 19.85/26.95 | 22.13/29.35 → 18.69/27.23 |
| wx Short, Type | 6.90/13.54 → 4.63/8.21 | 6.03/8.81 → 5.82/18.24 | 5.90/11.14 → 4.67/11.90 |
| Skia Ass, Down still, no dictionary | 26.87/41.76 → 10.15/26.94 | 26.51/43.20 → 7.30/9.75 | 24.24/40.71 → 8.23/18.88 |
| Skia Ass, Down scroll, no dictionary | 32.28/67.86 → 11.89/15.31 | 27.46/35.24 → 10.21/12.61 | 28.49/44.17 → 10.91/16.64 |
| wx Ass, Down still | 133.33/154.81 → 23.72/42.78 | 139.31/167.23 → 20.18/23.14 | 134.89/162.86 → 21.45/38.35 |
| wx Ass, Down scroll | 136.59/157.55 → 29.86/35.46 | 143.94/187.45 → 31.84/43.36 | 137.01/169.60 → 30.10/39.18 |

The pooled typing medians fell on both backends. P95 rose on Skia for both inputs and on wx for short text. For dense Skia typing, all ten slowest new windows came from the main run. Their median style write took 0.012 ms. The editor paint and the interval between grid completion and editor paint also varied. The traces do not establish the cause of the tail increase. On wx, two dense navigation events with the dictionary ready spent 13.54 and 18.69 ms on spelling indicators. A single syntax write still leaves one fill per error. The main run also shows that dense contiguous bands did not get faster. They submitted the same three rows on both builds.

## Timing drags

Each waveform run used a 1478 × 508 grid and 60 motions. Round trip measures the synchronous mouse message. The timing path coalesces changes at idle. Each new run projected one row on 54 motions and two on the six motions that changed the neighbor's collision state. Work counts are median projected rows / text rows / layout queries.

| Backend and text | Round trip | To grid | Grid host | Work |
|---|---:|---:|---:|---:|
| wx Short | 1.64/2.37 → 1.57/2.74 | 11.34/16.42 → 5.85/8.61 | 6.23/8.28 → 0.76/1.08 | 26/25/104 → 1/1/4 |
| wx Ass | 1.39/3.00 → 1.47/2.89 | 78.84/89.35 → 8.70/15.99 | 73.92/82.94 → 3.61/6.85 | 26/25/79 → 1/1/3 |
| Skia Short | 1.53/3.20 → 1.50/2.43 | 7.90/11.56 → 5.53/7.21 | 2.53/3.26 → 0.45/0.65 | 26/25/260 → 1/1/10 |
| Skia Ass | 2.47/5.21 → 1.82/7.58 | 17.33/26.54 → 6.59/15.77 | 9.26/12.08 → 0.70/1.45 | 26/25/210 → 1/1/8 |

## Forced redraws

Each shape had 20 samples. Requests spanned 1,478 px. The scrollbar reduced the actual width to 1,457 px in every sample. Full used y = [0, 708), with 1,046,424 requested and 1,031,556 actual pixels. Contiguous used [80, 128). Sparse used [80, 104) and [480, 504). Both band shapes requested 70,944 pixels and updated 69,936. The separated bands intersect four rows and the contiguous band intersects three.

Work counts use wxDC text extent calls on wx and per-frame differences in cumulative layout hits plus misses on Skia. Compare counts within one backend. Grid host times exclude the probe's wait between invalidations.

| Backend and text | Shape | Grid host | Projected / text / queries |
|---|---|---:|---:|
| wx Short | full | 12.79/17.22 → 9.06/11.59 | 36/35/144 → 35/35/144 |
| wx Short | contiguous | 2.00/3.55 → 1.55/1.92 | 36/3/12 → 3/3/12 |
| wx Short | sparse | 7.90/11.12 → 1.88/2.37 | 36/22/88 → 4/4/16 |
| wx Ass | full | 125.83/152.57 → 113.03/126.97 | 36/35/109 → 35/35/109 |
| wx Ass | contiguous | 12.32/13.21 → 12.41/13.79 | 36/3/9 → 3/3/9 |
| wx Ass | sparse | 75.38/82.22 → 13.95/17.79 | 36/22/66 → 4/4/12 |
| Skia Short | full | 3.60/4.43 → 3.22/3.87 | 36/35/360 → 35/35/360 |
| Skia Short | contiguous | 0.74/1.05 → 0.69/0.87 | 36/3/30 → 3/3/30 |
| Skia Short | sparse | 1.90/2.51 → 0.74/0.94 | 36/22/220 → 4/4/40 |
| Skia Ass | full | 9.63/12.07 → 9.23/10.33 | 36/35/290 → 35/35/290 |
| Skia Ass | contiguous | 1.18/1.43 → 1.27/1.72 | 36/3/24 → 3/3/24 |
| Skia Ass | sparse | 6.02/8.19 → 1.62/2.04 | 36/22/176 → 4/4/32 |

## Internal redraw lock

A separate wx experiment kept analysis outside the redraw lock and varied only the internal freeze on Windows. Both builds passed the native editor smoke test. Each run used 60 Down keys with 32 stationary samples. The short run used frozen then unlocked, the dense run unlocked then frozen. Numbers are P50/P95 in milliseconds.

| Text | Synchronous edit box, frozen | Synchronous edit box, unlocked | Both first paints, frozen | Both first paints, unlocked |
|---|---:|---:|---:|---:|
| Short | 1.38/2.12 | 0.59/1.89 | 3.89/5.87 | 3.51/4.93 |
| Ass | 1.91/3.94 | 0.90/1.79 | 19.11/29.26 | 17.72/22.65 |

Windows now leaves Scintilla to schedule its redraw and preserves any outer freeze. Other platforms keep the internal lock. Native paint notifications captured the expected text and byte styles on every observed paint, including the first after a nested thaw. These checks cannot establish the absence of visible flicker on all displays.

## Decisions

Keep wx as the default and Skia as an option. On dense stationary Down, Skia's median grid host time was 0.98 ms, including a measured median of 0.51 ms for text rasterization. Scrolling introduced new layouts, with a 1.07 ms layout median and a 2.80 ms grid host median. These are separate distributions. The existing DirectWrite layout cache already serves repeated labels. Full-window dense redraws still cost 113.03 ms on wx versus 9.23 ms on Skia. A Windows-only DirectWrite prototype reusing that cache and the shared DIB would be worth a separate experiment if removing the Skia dependency becomes a requirement. The current workload does not justify maintaining another renderer.

Defer a formatted text and CPS cache. Single-line changes touch one row plus any affected neighbors, and the traces do not isolate a large residual cost attributable to formatting. Before introducing a cache, time `FormatSubtitleGridText` and `CalculateSubtitleGridCps` separately. A cache would need to track text, duration, override display, character exclusions and CPS preferences.

Keep analysis on the UI thread. Moving it to a worker would require isolated ICU break iterators, a safe dictionary lifetime and access policy, cancellation on destruction and a version check for delayed results.

## Correctness and limits

- Scrolling a page with the original build left 1,457 pixels different on both backends. The entire difference was the shared rule at y = 20. The scroll rectangle introduced in `d074864a81` starts one pixel below the rule. The scroll path now invalidates that pixel row explicitly. Exposing just the edge projected zero rows. The probe retained the BMP pairs for the original failure.
- The final grid comparison had zero differing pixels in 122 checks per backend. Each backend covered 19 selection, folding, scroll and exposure actions, three video actions, 60 Down keys, 12 timing moves plus undo and redo, six dense clicks, eight dense keystrokes per dictionary state, and four multi-edit actions. Video seeks delivered frames 18 and 4. In a separate drag test on both backends, Windows reported capture before cancellation and no capture afterward. The final active row was the preview target and the grid matched a full repaint. Four rapid Down keys and three burst edits each coalesced to one grid paint and one editor paint in the correctness runs. The saved ASS checks verified typed text, timing and multi-row undo/redo.
- A separate desktop check switched identical `$alpha $alpha` text between a dialogue and a template comment. The template changed 1,299 editor pixels. Returning to dialogue left only a 1 × 24 px strip at the caret. Clicking the red swatch opened the color picker, which was then cancelled. Re-exposing two bands after scrolling matched a full grid repaint. Desktop resize checks also matched a full repaint with short and dense text and the plain text editor.
- The Windows STC smoke test covered UTF-8 byte styles and caret positions, unrelated indicators, switching two working dictionaries and disabling spelling, late styling, word selection, Lua mode, nested freeze, wrapping and scrolling. It passed a UTF-8 payload through the paste handler and immediately switched lines after typing. It did not change the system clipboard. Physical IME composition, other platforms and interactive display flicker were not verified.
- `test-aegisub` ran 3,141 tests in RelWithDebInfo with 3,118 passes and 23 configuration-dependent skips. A prior concurrent run exceeded the 8 ms wall-time budget in `perspective_apply_plan.costed_preview_stays_inside_mouse_move_budget` at 22.33 ms per solve. Three isolated repeats and the idle full run passed without changes to that test. The exact reason for the outlier is unknown. A separate build of `Aegisub` with all four Skia options disabled succeeded. That check covers compilation and linking only.
