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

The summary pairs events in non-overlapping input windows on the Windows monotonic clock. For navigation and typing it requires a synchronous handler in that window. The first grid and editor paints must start after the handler finishes. With native timing enabled, the editor request must also fall inside a handler for that action. `input_to_both_ms` takes the later of their completion times for each window. Percentiles use nearest rank over those individual values. A missing endpoint leaves the latency absent. A burst contributes a single observation. Inspect missing, extra, coalesced and fallback counts even when the probe succeeds. Add `--samples` to keep the matched frames and their work counters.

E5 traces identify an STC text update by `update_id`. The first paint records its latest request time, how many updates it absorbed, and whether the request followed a committed change or `SetTextTo`. An unrelated caret paint has no request time. `sync_to_paint_ms` starts at the last completed handler before that paint. `paint_queue_wait_ms` starts at the request, which can be earlier during navigation.

`wait_grid_ms` sums the durations of grid paints contained in the interval from that last handler to STC paint entry. `wait_other_ms` is the remainder, including Windows dispatch, logging and other UI work. When there is exactly one such grid paint, `wait_before_grid_ms` and `wait_after_grid_ms` split the remainder at its boundaries. The start is estimated from the host log timestamp and duration. When exactly one Skia renderer record falls within the host paint, `skia_to_host_ms` measures the gap between the renderer and host log timestamps. This includes delivery of the renderer log and release of the paint DC. It is already part of `host_ms`.

`paint_outside_style_ms` subtracts only the enclosing `STYLENEEDED` duration from native paint time. The word split and aggregate lookup timings are inside analysis. Spelling writes are separate. Adding all the nested durations would double count work. The native return timestamp precedes log delivery. Legacy traces use the enclosing paint scope when native boundaries are unavailable, so they cannot establish request provenance or queue time.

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

## E5 editor tail latency

**Keep the diagnostics and the existing drawing behavior.** In the original problem case, Skia Ass typing with the small dictionary, reducing median spelling writes from 130 to one per key raised P95 from 12.72 to 15.04 ms in the pooled sample. All four pairs were slower. Trials targeting the scrollbar, bitmap size and repeated redraw requests also failed the acceptance criteria. The traces distinguish three delays that need separate measurements. They occur during the first use of GDI+ fonts, while waiting for the editor to paint, and inside the paint itself.

### Controls and repeatability

The starting revision was `fb9c50b9c`. The original executable was `CC7B6ACC`, the same revision with detailed tracing was A (`CEBE3723`), and B (`4C8A5F1D`) added only a Windows spelling indicator experiment to A. These are SHA-256 prefixes. Each executable ran from a separate directory with its matching DLLs. The host ran Windows 11 Pro build 26300, MSVC RelWithDebInfo, 120 DPI, default STC technology, the fonts above and a 1500 × 1000 window. The editor client was 1456 × 75 for Short and 1435 × 75 for Ass. The latter had a vertical scrollbar. The two 2,000-row fixtures had SHA-256 prefixes `1271D51E52` and `16537BF1F6` respectively.

Use `-Dictionary absent` with no matching files, the four-line `probe.dic` above, and LibreOffice's `en_US` Hunspell dictionary (49,568 declared entries, `.dic` prefix `F0B1A234BD17`, `.aff` prefix `E746C882DD6F`). Verify the requested renderer against the actual host frames and check `first_paint_technology` and `first_paint_spell_ready`. No keystroke text or individual words are written by the STC timing code.

To measure the cost of tracing, compare the original with A on Skia Ass Type and `probe`. Use the same enclosing `subs_edit_stc.paint` completion in both versions, including the cost of delivering the timing log. Four pairs in original/A, A/original, A/original, original/A order gave pooled P50/P95 of 10.71/15.63 and 10.90/15.42 ms over 240 inputs each. The 0.20 ms median increase includes all added instrumentation. A's four P95s at this endpoint ranged from 13.41 to 15.81 ms. The P95 difference was within that spread.

With A's native endpoint, the same four runs had P95s of 13.06, 13.16, 14.51 and 15.27 ms. At fixed width all 240 paints covered 107,625 pixels and had 19 wrapped lines. The pooled P95 was 14.51 ms, with 130 indicator operations per input. A separate all-correct dictionary reduced the count to one clear per input, with P95 14.82 ms. To reproduce it, use a UTF-8 affix file like `probe.aff` and a 67-entry dictionary containing 字幕, 行, 字, 幕, 幕行, 字幕行, bold and the first 60 nonempty prefixes of the repeated `abcdefg` input sequence.

At `-BaseWidth 1050` the dense editor crossed from 27 to 28 wraps on key 35 with both dictionaries. Each paint covered 43,340 pixels. That key took 11.01 ms with errors and 9.00 ms without errors, compared with run P95s of 10.21 and 8.09 ms. Short at width 900 crossed from one to two wraps on key 59 (6.64 ms, run P95 5.61 ms). A width change also changes the invalid area. These observations do not isolate the cost of wrapping.

### Locating slow inputs

In a preliminary pass through all 24 cases the editor finished last in all 1,440 windows. No editor paint was missing or repeated. Between handler completion and STC paint entry, the only recorded events were one grid host frame per window and its nested renderer frame on Skia. Other wait remains unattributed. The ten slowest Skia Ass Type inputs with `probe` spent 0.047–0.059 ms writing spelling indicators. The slowest took 15.68 ms, including 1.10 ms to complete the change, 1.86 ms in the grid host, 4.95 ms of other wait, 1.10 ms inside deferred styling and 6.67 ms elsewhere in the native paint. No redundant editor refresh was evident in that path. The trace cannot separate native line layout, glyph drawing and time spent descheduled inside the paint.

Navigation showed a different pattern. The maximum spelling write took 17.39 ms on Skia scrolling Down and 17.14 ms on wx stationary Down with `probe`. The corresponding lookup totals were 0.099 and 0.059 ms. With `en_US` the maximum writes were 6.43 and 5.86 ms respectively. The largest lookup total in the preliminary pass was 0.242 ms. These results motivated testing indicator writes while leaving lookup policy unchanged. B walked the live Indicator 0 runs after Scintilla moved the ranges. It compared the current text and byte intervals with the prepared spelling plan, changed only differing spans and rebuilt on uncertain boundaries. Work counts include actual clear and fill calls.

### Paired results

After warm-up, run each combination of dictionary, text, action and backend serially in AB, BA, BA, AB order. Use the default 60 inputs and 20 ms initial settling interval. Compute nearest-rank P50/P95 within each run and again over each build's pooled input windows. For each group, compare the pooled P95 gain with the range of its four A P95s. Require fewer operations, a lower P95 in at least three pairs, a pooled gain larger than that range and no repeatable regression in the controls. This is a screening rule for a noisy desktop measurement.

The 192 runs produced 11,520 non-overlapping windows. The requested backend, dictionary readiness, default STC technology and active rows matched throughout. Each window had one synchronous handler and one paint of each control, with no missing, extra, merged or fallback frames. The editor always finished last. Its first visible line stayed at zero even when the grid scrolled. Short had one visual line and 34,944 invalid pixels. Ass had 19 and 107,625 respectively.

Cells show pooled **P50/P95 in ms for A → B**. Parentheses count pairs with a lower B P95 out of four. Each build contributed 240 typing, 128 stationary Down and 112 scrolling Down samples per row.

| Grid and text | Dictionary | Type | Down, stationary | Down, scrolling |
|---|---|---:|---:|---:|
| Skia Ass | probe | 9.75/12.72 → 10.09/15.04 (0) | 7.73/10.34 → 7.50/9.32 (4) | 10.17/13.53 → 10.21/12.86 (2) |
| Skia Ass | en_US | 8.83/15.56 → 9.36/12.51 (2) | 9.47/14.11 → 8.48/15.46 (2) | 12.66/16.77 → 11.34/13.64 (4) |
| Skia Ass | absent | 9.47/15.08 → 10.08/15.04 (2) | 6.78/12.33 → 7.19/12.00 (2) | 10.41/15.42 → 9.48/15.20 (3) |
| wx Ass | probe | 14.58/19.88 → 14.04/19.01 (1) | 17.05/22.94 → 18.11/25.95 (2) | 26.47/33.11 → 28.46/42.77 (0) |
| wx Ass | en_US | 19.01/29.41 → 17.06/23.36 (3) | 21.07/32.09 → 22.93/36.12 (2) | 30.70/54.83 → 37.09/53.62 (1) |
| wx Ass | absent | 16.44/22.91 → 16.85/29.83 (0) | 28.23/46.68 → 19.93/35.55 (4) | 32.80/44.51 → 31.11/51.71 (2) |
| Skia Short | probe | 4.09/6.22 → 4.10/9.30 (0) | 3.45/7.18 → 3.40/12.85 (2) | 4.76/9.47 → 4.49/10.62 (2) |
| Skia Short | en_US | 3.78/5.41 → 3.73/6.03 (2) | 2.90/7.73 → 2.66/4.29 (3) | 3.71/6.12 → 3.61/5.82 (3) |
| Skia Short | absent | 3.53/5.42 → 3.57/5.23 (3) | 2.91/8.12 → 2.94/5.06 (3) | 3.49/6.30 → 3.71/5.55 (0) |
| wx Short | probe | 4.56/8.03 → 4.99/9.32 (0) | 4.19/8.33 → 3.98/10.32 (1) | 6.04/11.95 → 6.19/20.99 (1) |
| wx Short | en_US | 4.58/7.73 → 4.84/7.77 (3) | 3.41/7.87 → 3.53/5.76 (2) | 4.87/6.54 → 5.03/7.05 (2) |
| wx Short | absent | 3.81/5.93 → 3.83/6.67 (1) | 3.33/5.52 → 3.35/5.40 (2) | 4.52/6.15 → 4.32/7.19 (1) |

Skia Ass Type P95s for `probe` were 13.33 → 13.61, 12.68 → 12.72, 12.59 → 15.36 and 12.24 → 14.71 ms. The pooled increase of 2.32 ms exceeded A's 1.09 ms range. For `en_US` the pairs were 20.47 → 11.89, 11.01 → 15.66, 12.00 → 11.02 and 10.71 → 12.80 ms. The pooled gain of 3.05 ms was within A's 9.76 ms range. With `probe`, both short typing groups and wx Ass scrolling Down got slower in every pair. On dense Down, Scintilla's replacement had already removed most previous ranges. Median writes fell only from 129 to 126 with `probe` and from 65 to 63 with `en_US`. Even wx Ass Type with no dictionary varied substantially despite both builds issuing one clear. The measurements establish insufficient benefit and leave the cause of the slow frames unresolved.

For Skia Ass Type on A, compare the ten slowest windows with the ten closest ranks around the median. With `probe` the slowest ten came from rounds 1–4 in counts of 4, 2, 3 and 1. With `en_US` the counts were 8, 0, 1 and 1. Seven of the eight first-round outliers occurred on keys 35–44. The following medians are separate distributions in ms. Spelling writes are included in styling.

| Dictionary and sample | To both | To sync | Grid work | Other wait | Styling | Other paint | Spelling writes |
|---|---:|---:|---:|---:|---:|---:|---:|
| probe, middle | 9.76 | 0.93 | 1.53 | 1.16 | 0.79 | 4.97 | 0.042 |
| probe, slow | 14.59 | 1.17 | 1.81 | 2.52 | 1.01 | 6.94 | 0.050 |
| en_US, middle | 8.83 | 0.75 | 1.39 | 1.12 | 0.79 | 4.47 | 0.023 |
| en_US, slow | 19.55 | 2.51 | 2.02 | 6.48 | 1.02 | 7.41 | 0.029 |

The next table breaks down the same samples by handler and styling work. Dispatch covers the interval from sending the input to entering the change handler, including any native work before the callback. Commit and count are inside the handler. Splitting and lookups are inside deferred styling. The median number of lookups was 193 in each group.

| Dictionary and sample | Dispatch (ms) | Handler (ms) | Commit (ms) | Count (ms) | Split (ms) | Lookups (ms) |
|---|---:|---:|---:|---:|---:|---:|
| probe, middle | 0.245 | 0.605 | 0.232 | 0.320 | 0.552 | 0.072 |
| probe, slow | 0.388 | 0.702 | 0.295 | 0.387 | 0.748 | 0.082 |
| en_US, middle | 0.222 | 0.534 | 0.190 | 0.281 | 0.553 | 0.096 |
| en_US, slow | 0.925 | 1.480 | 0.612 | 0.765 | 0.695 | 0.128 |

### Separating Windows waits from drawing

Replaying the original Skia Ass Type traces with `--samples` splits the gaps on either side of the grid paint. On A with `en_US` the middle ten inputs spent a median 0.53 ms before the grid and 0.53 ms after it. For the slowest ten these rose to 3.18 and 3.14 ms. Inside the grid paint, the median `skia_to_host_ms` only rose from 0.10 to 0.12 ms. With `probe` the two outer gaps rose from 0.56 and 0.53 ms to 1.36 and 1.53 ms. With no ready dictionary they rose from 0.70 and 0.67 ms to 1.77 and 6.12 ms. The large gaps also occur without lookups.

On the same host, sample the private test process's UI thread and align its Windows thread state, wait reason and context switch counter with the probe clock. Exclude the settling interval between inputs. In four runs of the unmodified `0D756107` build with `en_US`, the median interval between samples was 0.52 ms. These figures describe the sampled runs only.

| Skia Ass Type | Both (ms) | Gaps outside grid (ms) | Native paint (ms) | Inputs with a resource wait in either gap |
|---|---:|---:|---:|---:|
| Middle ten | 11.52 | 1.48 | 7.07 | 0/10 |
| Slowest ten | 19.58 | 5.29 | 10.22 | 10/10 |

In four earlier runs without last-call queries, one of the middle ten and nine of the slowest ten inputs showed the same wait. In the second set, 56 of 240 inputs showed `WrResource` in the gaps. Last-call snapshots included `NtUserEndPaint` on 15 inputs and `NtGdiCreateCompatibleDC` on 14. Of 156 resource-wait samples, 12 call queries failed and three raced a state change. A snapshot can miss short waits, and a longer gap offers more chances to observe one. These counts give neither the total wait time nor the lock owner. Kernel ETW was unavailable with the current permissions. The UI thread was running in 155 of 175 samples inside the slowest ten native paints.

One 47.77 ms input spent 27.37 ms between the Skia and host records. The UI thread was in `NtWaitForAlertByThreadId` in 30 samples spanning 24.83 ms with no change to its switch counter. The [Skia record](../src/subtitle_grid_renderer_slot.cpp) goes through [synchronous info log delivery](../libaegisub/common/log.cpp) before the paint DC is released. To check interference, use the same instrumented wxSTC and UI-thread message hooks for four pairs with `AEGISUB_PERF_TRACE=video,log` and `video`. Measure from the last change handler to STC paint entry, including the grid. `WrAlertByThreadId` appeared on 38/240 inputs with log tracing and 0/240 without it. Resource waits persisted on 39/240 without log tracing, including nine of the slowest ten inputs ranked by time to STC window procedure return. These controls implicate logging in some outliers. They cannot assign that entire 27.37 ms gap to logging.

For each of the ten slowest inputs without log tracing, take the median at the same key position in the other three runs. The fixtures, text drawing calls, line counts, translucent rectangles, swatches and spelling drawing counts matched by position. The median time from handler completion to STC paint entry was 5.34 ms in the slow sample and 3.17 ms in these controls. From STC paint entry to return the medians were 8.00 and 6.42 ms. The UI thread was running in 131 of 138 samples during these ten paints.

The message hooks recorded the same order on all 240 inputs. Of the slowest ten, five showed a resource wait between handler completion and dequeuing the grid paint, six between dequeuing the grid and scrollbar paints, four between the scrollbar and a native edit field, and one between that field and STC paint entry. An input can appear in several counts. These intervals include dispatch and intervening work. They cannot establish which control held a resource.

A separate experiment clipped single-row grid invalidation to exclude the scrollbar. Scrollbar paints fell from 60 to zero, and 88 grid surface checks matched full repaint. Across 48 normal runs, Skia Ass Type P95 changed from 12.09 to 12.12 ms with `en_US` (2/4 wins) and from 10.48 to 11.07 ms with `probe` (1/4). The clipping change was discarded.

### Inside wxSTC on Windows

Use private copies of wxWidgets 3.3.1 for attribution. Accumulate counts and elapsed time per `ScintillaWX::DoPaint`, emitting the counters after the run. Four Skia Ass Type runs with `en_US` and the default GDI editor gave these nearest-rank medians over 240 inputs. Rows overlap where indicated.

| Work per keystroke | Calls | Time (ms) |
|---|---:|---:|
| Scintilla wrapping | 1 | 0.087 |
| wx text drawing | 280 | 2.361 |
| ↳ `DrawAnyText` including `ExtTextOut` | 280 | 1.556 |
| ↳ Bounding box update including `GetTextExtent` | 280 | 0.703 |
| Spelling indicator drawing | 14 | 0.293 |
| Color swatch drawing | 13 | 0.945 |
| All translucent rectangles including swatches and brace highlights | 15 | 1.055 |
| ↳ Constructing `wxGCDC` | 15 | 0.859 |
| ↳ Setting colors and drawing the rectangle | 15 | 0.168 |

Rank these 240 inputs by time to both controls and compare the slowest ten with the same key positions in the other three runs. The median per-key increase was 4.34 ms from handler completion to STC entry, including the grid, and 2.15 ms inside native paint. Within that paint, text drawing increased by 0.60 ms, translucent rectangles by 0.30 ms and wrapping by 0.29 ms. Each delta is the median of ten paired differences. The counts matched by key position. Ranking by native paint duration alone selects a different sample and raises the median text drawing delta to 1.15 ms.

In four pairs with the original DLLs, disabling color swatches reduced Skia Ass Type P95 from 12.75 to 12.18 ms (3/4 wins). The 0.57 ms gain was within the 2.12 ms baseline range. This was a diagnostic control. The drawing candidates preserved both features.

The grid backend changes how much work the editor does. Both wx grid and wxSTC use `wxBufferedPaintDC`. In `src/common/dcbufcmn.cpp`, `wxSharedDCBufferManager` reuses a sufficiently large bitmap across windows. For every translucent rectangle, `SurfaceImpl::AlphaRectangle` constructs a new `wxGCDC`. In `src/msw/graphics.cpp`, `wxGDIPlusRenderer::CreateContext(const wxMemoryDC&)` initializes every alpha byte of the selected 32-bit bitmap when it lacks an alpha channel, then resets the alpha flag. The next rectangle repeats the scan. The editor's dirty rectangle does not bound it.

### First paint in a new process

Two baseline Skia Ass warm-ups without a dictionary failed the window-size check before any measured input. The captured bounds were still 1250 × 875 when the probe expected 1500 × 1000. In the Type and Down traces, the initial `set_text` requests waited 46.19 and 46.11 ms, then spent 1,301.44 and 1,325.51 ms in native paint. Both recorded 22 wrapped lines and 90,450 dirty pixels. Separate warm-ups reached the requested size. Keep the two failed traces separate from the warmed pairs. They do not contain the inner timings below.

In wxWidgets 3.3.1, `SurfaceImpl::AlphaRectangle` creates a `wxGCDC` to draw a rounded rectangle. Even though this operation only needs a pen and brush, `wxGCDCImpl::SetGraphicsContext` applies the default font. On Windows this reaches `wxGDIPlusFontData::Init` and the GDI+ font constructor that takes a family name.

To distinguish the first family lookup from font creation, time `GdipCreateFontFamilyFromName` and `GdipCreateFont` separately in private copies of the Windows SDK inline wrappers used to build wxCore. Record the first call and the sum per STC paint. Before the first input, match `phase=first_paint_complete source=set_text` to the enclosed `ScintillaWX::DoPaint` by timestamp. In seven fresh Ass processes, native paint took 343.59–802.46 ms. The first family lookup alone took 337.48–794.78 ms and accounted for at least 96.68% of each paint. The runs covered both grids and all three dictionary states. The Short control made no such calls and painted in 2.21 ms. Across the following eight inputs per Ass process, **all** family lookups combined took at most 0.072 ms per input.

A diagnostic switch skipped just the default font assignment inside `AlphaRectangle`. Both conditions used identical instrumented DLLs and a fresh process per launch. Fix the window at its initial 1250 × 875 size and run Skia Ass Type with `en_US` in AB, BA, BA, AB order. The first paint had 252 text runs, 14 translucent rectangles, 12 swatches and 12 spelling draws in every run. The table shows the duration of that initial editor paint in ms. The median of the four launches, averaging the middle two values, fell from 864.26 to 7.61 ms.

| Pair | Normal | First family lookup inside normal paint | Skip rectangle font setup |
|---|---:|---:|---:|
| 1 | 922.40 | 915.27 | 8.13 |
| 2 | 998.63 | 992.12 | 7.10 |
| 3 | 806.12 | 799.51 | 6.52 |
| 4 | 366.23 | 357.93 | 9.48 |

All 36 grid and 32 post-key editor RGB comparisons matched. Two of four initial editor screenshots differed in a 1 × 24 px strip at the caret. The same two states occurred among the four normal launches. Two additional pairs captured the 1185 × 75 client area from the paint buffer before `DoPaint` returned. All four first frames matched exactly and none was abandoned. These capture runs are excluded from the timings.

### A wxSTC-only first-paint experiment

**Keep the stock dependency.** The following experimental patch avoids initializing a GDI+ font when drawing a translucent rectangle. This consistently shortened the first paint containing color swatches. The next operation that needs a GDI+ font can still incur the cost. Subsequent typing and navigation failed the E5 acceptance criteria.

#### Reproducing the candidate

Use two private copies of the same wxWidgets 3.3.1 source. Save the diff with LF endings as `alpha.patch`. From the second copy only, run `git -c core.autocrlf=false apply --check alpha.patch` and then `git -c core.autocrlf=false apply alpha.patch`.

In `src/common/dcgraph.cpp`, the constructor taking a graphics context adopts it and calls `DoInitContext` directly. Both paths use the same memory DC factory and transform setup. The adopted context skips the default font, pen and brush. `AlphaRectangle` immediately sets its own pen and brush and still uses `wxGCDC::DrawRoundedRectangle`, including its size adjustments. `wxGCDCImpl` deletes the adopted context on destruction. A null context leaves the DC invalid in either constructor. DirectWrite, gradient drawing and other platforms retain their original code paths.

```diff
--- a/src/stc/PlatWX.cpp
+++ b/src/stc/PlatWX.cpp
@@ -402,9 +402,15 @@
                                  ColourDesired fill, int alphaFill,
                                  ColourDesired outline, int alphaOutline,
                                  int /*flags*/) {
 #if wxUSE_GRAPHICS_CONTEXT
+#ifdef __WXMSW__
+    // This only draws a shape. Adopting the context avoids resolving the
+    // default GDI+ font family during the first indicator paint.
+    wxGCDC dc(wxGraphicsContext::Create(*static_cast<wxMemoryDC*>(hdc)));
+#else
     wxGCDC dc(*(wxMemoryDC*)hdc);
+#endif
     wxColour penColour(wxColourFromCDandAlpha(outline, alphaOutline));
     wxColour brushColour(wxColourFromCDandAlpha(fill, alphaFill));
     dc.SetPen(wxPen(penColour));
     dc.SetBrush(wxBrush(brushColour));
```

For each side, recompile `PlatWX.cpp` with the same MSVC release settings (`/MD /O2 /Oi /Gy /DNDEBUG`) and relink wxSTC with the same remaining objects. Use separate application directories. With LF endings, the original and patched source hashes began with `E789CCD0` and `3DBD794C`. This comparison used rebuilt, uninstrumented wxSTC DLLs A (`A6E97C23`) and B (`1E2F6390`), the restored Aegisub executable (`BCB45295`) and stock wxCore (`D092CA40`). Verify the loaded DLL paths and hashes in each process. Both passed all ten native STC smoke checks.

The [manifest](../vcpkg.json) requests wxWidgets, the [Windows release triplet](../cmake/x64-windows-release.cmake) links it dynamically, and [CMake](../CMakeLists.txt) finds its STC component. The [portable package](../build/package-win-portable.thirdparty.json) includes DLLs from the build output. A release would need an upstream fix or a versioned vcpkg port change and a rebuilt, tested package. The shared installation, normal build directory and packaging rules still use stock wxWidgets.

#### First paint and readiness

Use the E5 fixtures and fonts. Warm each side with a separate eight-input launch, then start a fresh process per run in AB, BA, BA, AB order. The launch and first-switch tables give medians in ms over four launches per side, averaging the middle two. System caches can be warm. Measure launch before resizing to 1500 × 1000 for the input runs.

In a private copy of the [probe](../tools/gui-resize-probe.ps1), sample `ClockNs()` just before `CreateProcessW`. Poll every 10 ms for [ready.json](../src/main.cpp) and a visible main window. Record **ready** at entry to the grid scenario. Identify the first `set_text` completion before any input. **Paint** is its native duration. **Both** measures from launch to the later of that completion and the first grid host frame with text and active row zero. **Settled** measures from launch through `WaitForPaint(grid, editor, 15)` before resizing. It includes probe overhead, UI thread pings and two checks for empty update regions. These measurements stop short of confirming that the compositor displayed the frame.

| Grid, fixture and action, dictionary | Ready A → B | Paint A → B | Both A → B | Settled A → B |
|---|---:|---:|---:|---:|
| Skia Ass Type, en_US | 280.67 → 294.98 | 355.50 → 6.64 | 650.05 → 315.33 | 693.41 → 342.40 |
| wx Ass Type, en_US | 534.06 → 620.56 | 840.75 → 13.17 | 1556.06 → 749.03 | 1593.24 → 799.27 |
| Skia Ass Type, probe | 301.24 → 275.49 | 599.99 → 6.59 | 918.14 → 293.20 | 968.56 → 323.55 |
| Skia Ass Type, absent | 322.27 → 304.57 | 391.81 → 7.16 | 738.94 → 339.21 | 778.63 → 377.92 |
| Skia Ass Down, en_US | 271.81 → 277.40 | 452.52 → 6.15 | 798.41 → 298.44 | 838.97 → 324.20 |
| wx Ass Down, en_US | 269.17 → 288.17 | 349.10 → 8.81 | 692.86 → 369.99 | 735.22 → 420.88 |
| Skia Short Type, en_US | 260.33 → 263.08 | 2.28 → 2.14 | 263.34 → 245.27 | 316.20 → 320.11 |
| Skia Ass Type, en_US, tracing off | 301.74 → 355.31 | — | — | 742.30 → 423.31 |

In all 24 traced pairs starting on Ass text, B finished the first editor paint and reached the two-control endpoint sooner. Native paint ranged from 339.09 to 1,003.23 ms in A and 5.97 to 20.15 ms in B. The probe observed readiness before both controls completed in all 48 launches. The ready signal does not establish a startup gain. Type and Down label separate batches. Neither action had started at these endpoints. The variation between batches rules out comparing grid backends by these timings.

The separate trace-off control allowed Type with an empty `AEGISUB_PERF_TRACE` in the private probe. Each launch saved eight typed characters. All four pairs settled sooner, but without traces the backend, spelling state and native endpoints cannot be confirmed.

#### First navigation to a swatch

In [New-GridFixture](../tools/gui-grid-scenarios.ps1), use Short for row zero and Ass for all subsequent rows (fixture `2B9477F9EB`). The first Down switches from 50 to 3,008 UTF-8 bytes. Every first switch had two editor paints with the same update ID. Only the first carried the `set_text` request. The second had `source=none updates=0` as the client width changed from 1456 to 1435 pixels. Count it separately and keep the first switch out of the warmed distribution.

| Grid, dictionary | First Down to both, ms | First Down through second paint, ms |
|---|---:|---:|
| Skia, en_US | 361.99 → 12.42 | 366.69 → 17.38 |
| Skia, en_US, independent repeat | 752.29 → 10.97 | 756.81 → 15.00 |
| Skia, en_US, pause after first switch | 567.59 → 11.32 | 572.39 → 15.47 |
| wx, en_US | 816.27 → 36.16 | 832.38 → 49.25 |
| Skia, probe | 378.02 → 10.63 | 382.96 → 14.74 |
| Skia, absent | 364.56 → 10.94 | 370.14 → 15.19 |

All 24 pairs improved at both endpoints. The pause batch adds a single `WaitForPaint(grid, editor, 500)` between the first and second Down to check sensitivity to input timing. Both builds use it after the measured first switch.

#### Subsequent input latency

The 13 traced batches yielded 6,240 inputs in 104 measured processes. All had one matching handler, one grid frame, the expected backend, dictionary state and default editor technology. There were no missing, merged, wrong-row or fallback frames. The editor finished last throughout. The 48 first switches above account for all 48 extra editor paints. After separating those switches, 6,192 inputs remain. Typed characters were checked in the saved ASS files.

Each cell gives pooled **P50/P95 in ms** for A → B, followed by B's P95 wins out of four and the range of A's four P95s in ms. Ass starts dense. Mixed starts on the short row. Each side contributed 240 keys per Type case, 128 stationary and 112 scrolling samples per Ass Down case, or 124 stationary and 112 scrolling samples per Mixed case.

| Grid, fixture, dictionary | Type | Stationary Down | Scrolling Down |
|---|---|---|---|
| Skia Ass, en_US | 8.82/12.96 → 8.74/11.96 (3, 3.03) | 7.94/12.64 → 7.75/10.73 (3, 6.99) | 9.08/13.24 → 9.31/13.41 (1, 8.26) |
| wx Ass, en_US | 22.46/31.58 → 21.89/31.92 (2, 11.13) | 16.11/20.72 → 16.01/19.65 (3, 5.23) | 22.02/28.95 → 21.70/28.06 (2, 4.92) |
| Skia Ass, probe | 8.64/12.83 → 8.17/11.73 (3, 3.76) | — | — |
| Skia Ass, absent | 8.33/11.75 → 8.10/12.42 (1, 2.51) | — | — |
| Skia Short, en_US | 3.98/5.93 → 3.75/6.00 (2, 1.52) | — | — |
| Skia Mixed, en_US | — | 7.65/10.66 → 7.95/13.24 (0, 1.88) | 8.76/12.18 → 9.45/15.14 (0, 1.91) |
| Skia Mixed, en_US, independent repeat | — | 7.52/11.57 → 7.44/11.03 (3, 6.20) | 8.54/12.08 → 9.08/12.40 (1, 2.85) |
| Skia Mixed, en_US, pause | — | 8.02/13.52 → 7.26/9.07 (4, 7.22) | 8.62/13.12 → 8.45/11.09 (3, 4.25) |
| wx Mixed, en_US | — | 31.03/53.26 → 26.51/54.06 (1, 44.18) | 34.83/62.59 → 35.57/58.50 (1, 30.73) |
| Skia Mixed, probe | — | 7.44/9.84 → 7.21/9.73 (2, 2.37) | 8.62/11.92 → 8.57/11.78 (2, 2.12) |
| Skia Mixed, absent | — | 6.62/9.38 → 6.27/8.56 (3, 1.48) | 7.80/10.47 → 8.11/10.94 (1, 1.70) |

**None of the 21 groups cleared the E5 improvement threshold.** In the first Skia Mixed en_US batch, both groups were slower in all four pairs. Both pooled P95 increases exceeded their baseline ranges. On scrolling, P95 rose in input-to-sync (3.06 → 3.58 ms), grid host (2.81 → 3.36 ms), post-grid wait (1.15 → 1.82 ms) and native paint (5.59 → 7.09 ms). These component percentiles can come from different inputs and cannot be added. One independent four-pair repeat with identical settings did not reproduce either threshold crossing. The cause remains unknown. The pause and dictionary controls changed the conditions, so they cannot rule out a regression in the original case.

#### Drawing equivalence and deferred work

With the uninstrumented DLLs, 186 editor and 186 grid RGB pairs matched across both grids, including line wrapping and scrolling. Another 18 editor pairs matched during selection, resizing, scrolling and partial invalidation under wx/GDI, Skia/GDI and wx/DirectWrite. B passed MultiEdit save, undo and redo on both grids, the spelling and synonym menus, the color picker and the plain editor check. These isolated desktop checks do not cover visible flicker or real IME composition.

Relink the same two `PlatWX.cpp` objects with a separate capture build of `ScintillaWX.cpp` and stock wxCore. Copy the client RGB pixels before `DoPaint` returns and match the capture timestamp to the enclosing native paint. On both grids, all four initial pairs, 16 input pairs and both additional first-switch paints matched exactly. All matched paints completed without abandonment. Each dense initial buffer (1185 × 75) contained 7,932 swatch fill pixels, 1,566 outline pixels and 459 pure red pixels. Six additional test images matched for 24- and 32-bit bitmaps with ordinary, clipped and translated/scaled drawing. Each exercised 35 rectangles with varying corner radii, fill and outline opacity, including one-pixel dimensions.

After copying the dense initial frame, explicitly construct an ordinary `wxGCDC` on a separate 32 × 32, 24-bit memory DC twice. The first construction took 0.19 and 0.04 ms in A, **729.95 and 811.89 ms** in B. The second took under 0.07 ms in all four processes. This deliberately exercises another font user. It does not show that a particular Aegisub command will pay that cost. All capture and forced-construction runs are excluded from the performance tables.

### Scintilla line buffering

The first drawing experiment (`742BA750`) added `SetBufferedDraw(true)` to the Windows GDI editor in the E5 baseline (`0D756107`). Scintilla draws each visible line into a bitmap of the editor width and line height, then copies it into wxSTC's buffer. The grid keeps its existing buffering. Separate instrumented runs counted pixels visited in the GDI+ alpha initialization loop, text runs and indicators.

| Ass Type, `en_US` | Backing bitmap per translucent rectangle | Median pixels initialized per input | Median time initializing alpha (ms) |
|---|---|---:|---:|
| wx grid | 1478 × 708 → 1435 × 24 | 15,696,360 → 516,600 | 3.574 → 0.131 |
| Skia grid | 1435 × 75 → 1435 × 24 | 1,614,375 → 516,600 | 0.386 → 0.165 |

Each cell compares one 60-key diagnostic run per build. Both drew a median 280 text runs and 15 translucent rectangles, including 13 swatches. The candidate added five copies per dense input, including the margin. The Short fixture had no translucent rectangles and gained two copies, making it an important regression control.

A separate inactive desktop comparison captured the editor client pixels after each input. All 146 RGB comparisons matched across builds. They covered 12 wx Ass keystrokes, 36 wx Ass line changes including four scrolling steps, 38 Skia Ass keystrokes at width 1050 and 60 Skia Short keystrokes at width 900. Both narrower cases crossed a wrap boundary.

**Discard line buffering.** With the original wxWidgets DLLs, 192 warmed runs produced 11,520 complete windows. All had the expected backend, dictionary readiness and STC technology. The editor finished last in every window. Four of the 36 groups passed the improvement screen. Two controls were slower in all four pairs, with a pooled loss beyond the baseline range. The table includes these six results and the three other dense typing cases with a working dictionary. The range is the largest minus the smallest baseline run P95.

| Grid, text, action | Dictionary | Pooled P95 in ms | Wins | Baseline range in ms |
|---|---|---:|---:|---:|
| wx Ass Type | en_US | 18.82 → 14.04 | 4/4 | 0.18 |
| wx Ass Type | probe | 21.91 → 17.08 | 4/4 | 17.03 |
| wx Ass Down stationary | absent | 18.38 → 14.06 | 4/4 | 2.67 |
| wx Ass Down stationary | probe | 20.39 → 17.51 | 4/4 | 1.83 |
| wx Ass Down scrolling | probe | 32.82 → 28.26 | 4/4 | 4.29 |
| Skia Ass Type | en_US | 12.34 → 12.42 | 3/4 | 3.53 |
| Skia Ass Type | probe | 14.10 → 12.72 | 1/4 | 6.51 |
| Skia Ass Type | absent | 10.15 → 12.51 | 0/4 | 1.40 |
| Skia Short Down scrolling | en_US | 4.36 → 6.07 | 0/4 | 0.99 |

### Isolating the wx grid bitmap

The next candidate supplied a reusable bitmap to the Windows wx grid's `wxBufferedPaintDC`. It left Scintilla's buffering alone. With instrumented DLLs, wx Ass Type with `en_US` initialized a median 1,638,000 pixels per key in 0.354 ms, down from 15,696,360 in 3.574 ms. Text, indicator and copy counts stayed the same. Skia still initialized 1,614,375 pixels.

**Discard the private bitmap.** The six-case screen (`0D756107` → `3E2A5434`, original DLLs) captured 2,880 complete inputs in 48 runs. No group cleared the improvement threshold. One short-text control crossed the regression threshold.

| Grid, text, action | Dictionary | Pooled P50/P95 in ms | Wins | Baseline P95 range in ms |
|---|---|---:|---:|---:|
| wx Ass Type | en_US | 13.78/18.18 → 10.66/15.39 | 4/4 | 2.84 |
| wx Ass Type | probe | 14.52/30.55 → 11.81/32.00 | 2/4 | 25.19 |
| wx Short Type | en_US | 3.70/5.94 → 4.16/17.00 | 1/4 | 2.93 |
| wx Ass Down stationary | en_US | 16.71/21.28 → 14.98/50.71 | 2/4 | 7.80 |
| wx Ass Down scrolling | en_US | 25.93/35.46 → 24.71/39.79 | 2/4 | 9.32 |
| Skia Ass Type | absent | 7.38/10.19 → 7.39/10.22 | 2/4 | 4.82 |
| Skia Short Down stationary | en_US | 2.78/4.18 → 2.75/6.96 | 2/4 | 1.04 |
| Skia Short Down scrolling | en_US | 3.65/5.48 → 3.51/5.44 | 2/4 | 3.26 |

The third wx Short Type pair went from 7.70 to 31.64 ms at P95. On the candidate's slowest key (54.13 ms), 15.49 ms elapsed through the handler, 10.00 ms before grid paint and 18.30 ms after it. Grid and editor paint accounted for only 2.7 and 7.6 ms.

Both backends passed all 19 `Pixels` actions on the candidate. In a separate comparison, five scenarios matched across builds in 126 editor and 126 grid captures. **The sixth scenario failed.** At width 900 with wx Short Type, all 60 grid captures matched a full repaint of unchanged content. The trace had no change handlers, the saved text lacked the typed prefix and the candidate exited with Windows heap corruption status `0xC0000374`. Equal partial and full paints alone cannot establish correct input. Windows retained the error report without a dump. Two CDB runs per build and one additional run without CDB per build did not reproduce that exception. In the two CDB pairs all 120 editor and 120 grid captures matched across builds, including the wrap transition. The latter candidate run failed on key 58 when the entire full-paint capture retained the unreadable-pixel sentinel during device-change notifications. The heap error and missing input remain unexplained.

### Why indicator updates stall on navigation

In the private bitmap trial, the 33rd and 34th keys of the last wx Ass Down run took 138.31 and 140.61 ms. The second spent 28.26 ms in spelling writes and 28.24 ms in color swatch writes. Both operations run inside [ApplyStyles](../src/subs_edit_ctrl_stc.cpp) before the line switch returns. A separate investigation on the E5 baseline isolated work common to both.

In wxWidgets 3.3.1, Scintilla's `Editor::NotifyModified` calls `InvalidateRange` on indicator changes outside a paint. `Window::InvalidateRectangle` in `src/stc/PlatWX.cpp` calls `Refresh(false, &r)`. On Windows, `wxWindowMSW::Refresh` calls `RedrawWindow` with `RDW_INVALIDATE | RDW_ALLCHILDREN`. During typing, deferred styling runs inside Scintilla paint and skips this invalidation path.

To measure this, time `SCI_INDICATORCLEARRANGE` and `SCI_INDICATORFILLRANGE` in a private wxSTC build. Record nested client-size queries, refresh times and rectangles in memory, then write the counters on shutdown. Match the UI-thread samples to each refresh by monotonic timestamp. For each dense Down key, the spelling and swatch rectangles were all the same 1435 × 75 client area. The counts below exclude unrelated invalidations.

| Input | Keys | Spelling refreshes per key | Swatch refreshes per key |
|---|---:|---:|---:|
| wx and Skia Ass Down, en_US | 240 | 65 | 65 |
| Skia Ass Down, probe | 60 | 129 | 65 |
| Skia Ass Down, absent | 60 | 0 | 65 |
| Skia Short Down, en_US | 60 | 4 | 0 |
| Skia Ass Type, en_US | 60 | 0 | 0 |

On key 6 of the second Skia Ass Down run with `en_US`, both controls took 43.58 ms. Of 13.49 ms spent writing spelling indicators, 13.17 ms was inside refreshes and 0.035 ms in client-size queries. All 25 samples taken inside those refreshes showed `WrResource` with the last call matching `NtUserRedrawWindow` on this Windows build. Swatches spent 2.62 of 2.85 ms inside refreshes, with four of five samples showing the same wait. This localizes a long delay to the redraw requests on a separate baseline run. It cannot identify the lock owner or reconstruct the earlier 140.61 ms input.

### Coalescing identical invalidations

The next single-change trial (`7AD840BA`) forwarded the first non-erasing rectangle immediately during Windows `SetTextTo` styling. It skipped repeated requests for that same rectangle until another message arrived or styling ended. A separate wxCore build counted actual `RedrawWindow` calls from `wxWindowMSW::Refresh` on the editor window. Match each call to its enclosing wxSTC refresh, then match that refresh to its indicator command and input. The table covers 60 inputs per case and build. Times include both spelling and swatch updates.

| Input | Calls from indicators | All editor refresh calls | P95 of both indicator updates in ms |
|---|---:|---:|---:|
| Skia Ass Down, en_US | 130 → 0 | 134 → 4 | 0.513 → 0.114 |
| wx Ass Down, probe | 194 → 0 | 198 → 4 | 0.623 → 0.144 |
| Skia Short Down, en_US | 4 → 1 | 7 → 4 | 0.043 → 0.020 |
| Skia Ass Type, en_US | 0 → 0 | 3 → 3 | 0.092 → 0.084 |

On every dense line change the preceding syntax style write had already invalidated the same full editor rectangle. On Short it had issued no such invalidation, so the first spelling request was still necessary. The sequence of indicator commands, requested rectangles, text lengths, line wraps, visible lines and invalidated pixel counts matched on both builds.

**Discard invalidation coalescing.** With the original DLLs, 48 warmed runs yielded 2,880 line changes. Each had one matching handler, grid frame and editor paint, with the requested backend, dictionary state and default editor technology. The editor finished last throughout. None of the 12 groups met the improvement criteria. Skia Short scrolling crossed the regression threshold. The table gives pooled P95 in ms, pair wins and the range of the four baseline P95s.

| Down input | Dictionary | Stationary | Wins | Range | Scrolling | Wins | Range |
|---|---|---:|---:|---:|---:|---:|---:|
| Skia Ass | en_US | 10.54 → 10.82 | 1/4 | 10.85 | 13.99 → 15.39 | 1/4 | 5.40 |
| Skia Ass | probe | 8.97 → 8.25 | 4/4 | 1.27 | 11.99 → 11.84 | 2/4 | 1.03 |
| Skia Ass | absent | 13.91 → 10.50 | 3/4 | 6.24 | 16.31 → 14.28 | 2/4 | 6.57 |
| Skia Short | en_US | 4.97 → 10.42 | 1/4 | 9.05 | 6.10 → 10.14 | 1/4 | 1.42 |
| wx Ass | en_US | 20.85 → 19.55 | 3/4 | 7.22 | 31.37 → 32.32 | 2/4 | 5.25 |
| wx Ass | probe | 20.94 → 18.79 | 2/4 | 3.23 | 30.73 → 29.46 | 2/4 | 11.19 |

For dense navigation with either working dictionary and either grid, combined spelling and swatch writes exceeded 1 ms on 27 of 960 baseline inputs and zero of 960 candidate inputs. To see why this reduction was insufficient, take the seven stationary Skia Ass inputs with `en_US` at or above each build's P95. Median writes fell from 4.01 to 0.05 ms. Median wait outside the grid rose from 1.59 to 3.69 ms and editor paint rose from 4.80 to 5.13 ms. These are independently ranked tails. They do not show that a wait moved from one phase to another.

### Verification and limits

Run `python -B -m unittest discover -s tests/smoke -p test_grid_probe.py` for the 16 synthetic pairing checks. They cover stale requests, paints crossing handler boundaries, missing events, bursts, legacy traces, grid paints crossing the last handler and missing, stale or ambiguous renderer events.

We replayed 682 distinct traces through the summarizer from `fb4687e7a` and the updated version with `--samples`. All previous sample and group fields matched across 38,041 windows. In 37,747 windows the two outer gaps were nonnegative and summed to `wait_other_ms`. In 21,038 windows a nested Skia record gave a delay within the host duration. Only 28 of these delays exceeded 1 ms, with a maximum of 73.81 ms in a discarded line-buffering run. The replay includes separate diagnostic and control runs, so these counts verify the parser and cannot estimate the frequency of stalls in ordinary use.

The first E5 build (`0D756107`) and the restored RelWithDebInfo build (`BCB45295`) used the original wxWidgets DLLs. Both passed `subs_edit_stc_smoke` and the isolated desktop checks for Type, Down, MultiEdit, menus, color and the plain editor. For each build, `test-aegisub` ran 3,145 tests with 3,108 passes and 37 skips. Two skips depended on Windows and the Skia build. The others needed xy-VSFilter (17), LsmasNative (13), AviSynth (4) or libplacebo (1). The original E5 C++ changes had no changed-line clang-format replacements or clang-tidy diagnostics.

After reverting the trials, 186 pairs of editor captures and 186 pairs of grid captures matched between the two builds. They covered both grids, narrow windows, wrapping and scrolling. Another 18 editor surface pairs matched across ordinary painting, dragging, shrinking, growing, scrolling and band invalidation with wx/GDI, Skia/GDI and wx/DirectWrite.

The native smoke suite captures text, byte styles, indicator masks and swatch values on the first paint following a splice. It checks both ends of a line, replacement, clearing, combining marks, emoji, dictionary changes, deferred styling, Lua, double-click selection, nested freeze and wrapping. The logic suite also checks template mode and lookup counts.

The first MultiEdit run timed out saving after undo. The trace recorded Windows sharing violation 32. An isolated file test reproduced the open handle when PowerShell stopped enumerating `File.ReadLines` after three rows. The probe now closes the reader before the next save. Three runs on A, a Skia Ass check on the first E5 build and two restored-build runs verified the two selected rows and unchanged neighbor after the burst, one undo and redo. Three changes shared one editor paint in each burst.

Both restored MultiEdit runs drew 29 text rows for a two-row edit. [SetSelectedRows](../src/subs_edit_box.cpp) supplies a single row only for a selection of one. With multiple rows, [OnSubtitlesCommit](../src/base_grid.cpp) invalidates the text-dependent column rectangles. In the wx Ass run with `en_US`, the burst took 126.00 ms, including 108.20 ms in the grid host and 10.38 ms in the editor. The Skia run used `probe`. These are correctness observations with different dictionaries and do not support a backend comparison.

The inactive desktop probe checked the spelling correction from `orbyt` to `orbit` with en_US and the synonym `trajectory` for `orbit` using a small test thesaurus. A combined popup script could not reliably move to the next word after closing a menu, so each menu was checked in a separate host. A swatch click opened Select Color, which was cancelled. The plain editor passed the resize paint policy and its grid matched a full repaint.

The Windows host reported a GE278URX and a PHL 245E1. The probes did not exercise either physical display with a real input method. Composition, confirmation, cancellation, candidate-window placement and visible flicker during rapid line changes still need observation on the visible desktop, with the active dictionary and display recorded. No other platform was tested.
