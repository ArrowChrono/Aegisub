# Subtitle grid and editor measurements

## Current grid renderers

wx is the default on every platform. On Windows, enable **Use DirectWrite for the subtitle grid** in Preferences and restart, or launch with `AEGISUB_SUBTITLE_GRID_BACKEND=native`. Set the override to `wx` to force wx. A failed native measurement or paint switches only that grid to wx. Linux and macOS use wx.

The Windows opt-in uses system DirectWrite parameters and a persistent 32-bit bitmap. The old `Subtitle/Grid/Skia/Enabled` setting migrates to `Subtitle/Grid/Native/Enabled` when the new key is absent. An explicit backend takes precedence over `AEGISUB_ENABLE_SKIA_SUBTITLE_GRID`, which still overrides the preference for old launchers. The legacy backend name `skia` selects native. Unknown names select wx. The old ClearType setting has no effect.

The current probe accepts `-Backend native` and `-Backend wx`. The summarizer also reads archived Skia traces. The measurements and commands below refer to the revisions tested at the time. Use their matching probe scripts to reproduce historical Skia runs. The [Windows trial](#windows-native-grid-trial-on-2026-12-21) predates removal of Skia Grid and did not establish pixel or latency equivalence. Audio Display and Lua Drawing can still use Skia independently.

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

The probe launches a private GUI test host on an inactive desktop with a disposable profile and `AEGISUB_PERF_TRACE=video,log`. It posts key messages and sends mouse messages to the application's own windows. It waits for paints to settle between actions. The default 20 ms interval is the initial wait before a readiness check. Input-to-paint time starts at dispatch and ends when the first matching paint completes. This excludes the settling delay after painting and the display compositor.

| Scenario | Input and checks |
|---|---|
| `Down` | 60 successive Down keys. The scrollbar position separates stationary and scrolling windows. |
| `Click` | 60 alternating clicks on source rows 0 and 12. `-ClickGap` sets the distance. |
| `Type` | 60 keys cycling through `abcdefg`. Save after measurement and verify the complete first line. |
| `TimeDrag` | 60 waveform motions across the next line's start. Verify the saved end time. `-VerifyGridSurface` also exercises undo and redo. |
| `Bands` | Warm all three shapes, then run full, contiguous, sparse, sparse, contiguous and full in blocks of ten. |
| `Pixels`, `VideoPixels` | Compare each stable grid with a forced full repaint on the same backend. Keep the BMP pairs for diagnosis. |
| `MultiEdit` | Use `-MultiEditSelection Adjacent`, `Separated`, `Folded` or `Scrolled`. Ctrl-select two lines and type three keys. Check the saved range through the following neighbor after editing, undo and redo. |
| `Metadata` | Enable all columns and edit the actor, effect and comment controls. `-Steps` counts stable actor replacements. Eleven more edits exercise tied maxima, growth and other fields. `-VerifyGridSurface` adds undo, redo and a two-row edit. |

For `Metadata`, the probe releases modifiers on the private input queue while wx translates each posted key. It reads the combo edit with `WM_GETTEXT` before dispatch and after the paint checks. `steps.json` records the field, virtual key, previous value, expected value and actual value. On the first mismatch the probe stops, records `first_divergence` in `result.json`, saves the disposable fixture and closes the host to flush the trace.

Keep that directory for diagnosis and use a fresh directory for the next run. The summarizer rejects failed metadata runs and requires one input and one `subs_edit_box.metadata.commit` per metadata action, including the comment toggle. Undo and redo are separate actions.

Use `-VerifyGridSurface` separately from timing runs. The probe copies the existing window surface before requesting a full repaint. The summary checks the actual backend of both paints. Run `Resize` without a grid scenario to exercise the original resize probe, including `-PlainTextEditor`.

The summary pairs events in non-overlapping input windows on the Windows monotonic clock. For navigation and typing it requires a synchronous handler in that window. The first grid and editor paints must start after the handler finishes. With native timing enabled, the editor request must also fall inside a handler for that action. `input_to_both_ms` takes the later of their completion times for each window. Percentiles use nearest rank over those individual values. A missing endpoint leaves the latency absent. A burst contributes a single observation. Inspect missing, extra, coalesced and fallback counts even when the probe succeeds. Add `--samples` to keep the matched frames and their work counters.

`subtitle/editbox/stc_paint_timing` identifies the latest STC update by `update_id`. `updates` counts the requests merged into that paint. `source` (`change` or `set_text`) and `requested_ns` describe the last request and determine which input owns the paint. An unrelated caret repaint has `updates=0` and no request timestamps.

All three waits end at STC paint entry. `sync_to_paint_ms` starts at the last completed handler. `paint_queue_wait_ms` starts at `requested_ns`, which can be earlier during navigation. `first_paint_queue_wait_ms` starts at `first_requested_ns`, the oldest pending request, even if it predates the input window. A single request has identical timestamps. A merged paint still contributes one observation to each wait. The next request after painting starts a new batch. Older logs without `first_requested_ns` omit the first-request wait.

`subtitle/grid/host_frame` records steady-clock `start_ns` at paint entry and `end_ns` after submission and DC release, before formatting the log. `total_ms` is the same interval in milliseconds. The summary uses the nanosecond pair for `host_ms`, completion, handler cutoffs, Skia matching and wait accounting. An input or full repaint window includes paints starting at or after its start and completing strictly before its end, even if the log arrives later. Legacy records with neither field use `t_monotonic_ns` as completion and subtract `total_ms` to estimate the start. Missing one boundary, reversing them or logging before completion is an error. Durations must be finite and nonnegative.

`wait_grid_ms` sums the durations of all grid paint attempts contained in the interval from that last handler to STC paint entry, including failures and deferrals. `wait_other_ms` is the remainder, including Windows dispatch, logging and other UI work. When there is exactly one such attempt, `wait_before_grid_ms` and `wait_after_grid_ms` split the remainder at its boundaries. When exactly one Skia renderer record falls within the host interval, `skia_to_host_ms` measures the time from its trace timestamp to host completion. This includes delivery of the renderer log and release of the paint DC. It is already part of `host_ms`.

`paint_outside_style_ms` subtracts only the enclosing `STYLENEEDED` duration from native paint time. Adding all the nested durations would double count work. The native return timestamp precedes log delivery. Legacy traces use the enclosing paint scope when native boundaries are unavailable, so they cannot establish request provenance or queue time.

## Historical results

The following measurements predate [dictionary retirement](spelling-retirement.md).
Dictionary fixtures, readiness, lookup times and spelling indicators describe
those builds only. The summarizer reads old traces. Current probes take no
dictionary argument and emit none of these fields. Use the original revision
when reproducing a historical comparison.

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

**Keep the diagnostics and the existing drawing behavior.** In the original problem case, Skia Ass typing with the small dictionary, reducing median spelling writes from 130 to one per key raised P95 from 12.72 to 15.04 ms in the pooled sample. All four pairs were slower. Trials targeting the scrollbar, bitmap size and repeated redraw requests also failed the acceptance criteria. The traces distinguish [first use of GDI+ fonts](#first-paint-in-a-new-process), waits before painting and the remaining native paint time. The [existing DirectWrite option](#the-existing-directwrite-editor-on-windows) avoids the editor’s GDI+ font calls in the tested workflows but has a separate Direct2D setup cost.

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

One 47.77 ms input spent 27.37 ms between the Skia and host records. The UI thread was in `NtWaitForAlertByThreadId` in 30 samples spanning 24.83 ms with no change to its switch counter. In that build the [Skia record](../src/subtitle_grid_renderer_slot.cpp) went through [synchronous info log delivery](../libaegisub/common/log.cpp) before the paint DC is released. To check interference, use the same instrumented wxSTC and UI-thread message hooks for four pairs with `AEGISUB_PERF_TRACE=video,log` and `video`. Measure from the last change handler to STC paint entry, including the grid. `WrAlertByThreadId` appeared on 38/240 inputs with log tracing and 0/240 without it. Resource waits persisted on 39/240 without log tracing, including nine of the slowest ten inputs ranked by time to STC window procedure return. These controls implicate logging in some outliers. They cannot assign that entire 27.37 ms gap to logging.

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

The grid probe now waits within the scenario deadline for the requested physical size, two responsive checks with no pending grid or editor paint, and a fresh matching window snapshot. This wait precedes all input windows. In a private wxSTC build, adding 3,500 ms to the first paint tripped the old two-second ping. The updated probe completed six Skia Ass Type inputs at 1500 × 1000 after a 3,899.50 ms first paint. The video fixture also needed the splitter to become visible before control discovery. All three VideoPixels steps matched full repaints. Requesting 1483 × 1000 from Windows while checking for 1500 × 1000 failed at 15,011 ms with both sizes in `result.json`, no ready snapshot and zero steps.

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

The [Windows wxWidgets overlay](../cmake/vcpkg-ports/README.md) now carries the [wxSTC rectangle patch](../cmake/vcpkg-ports/wxwidgets/msw-stc-skip-rectangle-font.patch) tested here. In the isolated builds below it consistently shortened the first paint containing color swatches. The next operation that needs a GDI+ font can still incur the cost. Subsequent typing and navigation failed the E5 acceptance criteria.

#### Reproducing the candidate

To reproduce the original wxSTC-only comparison, use two private copies of wxWidgets 3.3.1. Apply just the linked rectangle patch to the second copy with `git -c core.autocrlf=false apply` after checking it with `--check`.

In `src/common/dcgraph.cpp`, the constructor taking a graphics context adopts it and calls `DoInitContext` directly. Both paths use the same memory DC factory and transform setup. The adopted context skips the default font, pen and brush. `AlphaRectangle` immediately sets its own pen and brush and still uses `wxGCDC::DrawRoundedRectangle`, including its size adjustments. `wxGCDCImpl` deletes the adopted context on destruction. A null context leaves the DC invalid in either constructor. DirectWrite, gradient drawing and other platforms retain their original code paths.

For each side, recompile `PlatWX.cpp` with the same MSVC release settings (`/MD /O2 /Oi /Gy /DNDEBUG`) and relink wxSTC with the same remaining objects. Use separate application directories. With LF endings, the original and patched source hashes began with `E789CCD0` and `3DBD794C`. This comparison used rebuilt, uninstrumented wxSTC DLLs A (`A6E97C23`) and B (`1E2F6390`), the restored Aegisub executable (`BCB45295`) and stock wxCore (`D092CA40`). Verify the loaded DLL paths and hashes in each process. Both passed all ten native STC smoke checks.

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

After copying the dense initial frame, explicitly construct an ordinary `wxGCDC` on a separate 32 × 32, 24-bit memory DC twice. The first construction took 0.19 and 0.04 ms in A, **729.95 and 811.89 ms** in B. The second took under 0.07 ms in all four processes. This deliberately exercises another font user. A [separate test of the Colors page](#a-separate-gdi-font-user-in-the-colors-page) identifies one reachable caller. All capture and forced-construction runs are excluded from the performance tables.

### The existing DirectWrite editor on Windows

**DirectWrite bypassed GDI+ font creation in the tested editor workflows.** For the default editor, the smaller [wxSTC rectangle change](#a-wxstc-only-first-paint-experiment) also avoided those calls and preserved the GDI layout. Keep DirectWrite opt-in. Switching text engines changes wrapping, introduces a separate Direct2D startup cost and did not consistently improve warmed input latency.

Open [View → Options](../src/libresrc/default_menu.json#L220) (default [Alt+O](../src/libresrc/default_hotkey.json#L113)). In [Interface → Edit Box](../src/preferences.cpp#L802), check **Use DirectWrite for styled edit box (experimental)**. It affects only the [styled editor](../src/subs_edit_box.cpp#L210), which is [enabled by default](../src/libresrc/default_config.json#L529). The grid renderer is independent. The earlier default-on change was reverted over Windows 10 compatibility concerns (`fac78e6a9`). `ac609fe81` added the [default-off option](../src/libresrc/default_config.json#L501) to address slow first use of large CFF/OTF faces. The measurements here use the default editor font and target a different cost.

The [option listener](../src/subs_edit_ctrl_stc.cpp#L485) reapplies the technology and styles on the existing control. In wxWidgets 3.3.1, `SCI_SETTECHNOLOGY` in `src/stc/ScintillaWX.cpp` leaves the previous technology in place if the Direct2D or DirectWrite factory is unavailable. This check precedes render target creation. Verify `requested=directwrite actual=directwrite` in [`subtitle/editbox/stc_technology`](../src/subs_edit_ctrl_stc.cpp#L627) with log tracing enabled, then check `first_paint_technology`. [Resolving a configured font family](../src/subs_edit_ctrl_stc.cpp#L1028) is a separate operation. The configured family alone cannot identify the active renderer.

In a [native smoke fixture](../tests/smoke/subs_edit_stc_smoke.cpp#L103), select `orbit` in `orbit {\c&H44CCFF&}word` and set `Subtitle/Edit Box/Use DirectWrite` on, off, on, off. After each change the same window repainted once with the requested technology, unchanged text, selection, byte styles, indicators and swatch values, and no new text modification. The stock, rectangle and software-target builds all passed. With the styled editor already active, applying the DirectWrite option requires no restart. This check covers a short selection outside IME composition.

#### Which operations use GDI+ fonts

With the default engine, [matched braces, character errors and color swatches](../src/subs_edit_ctrl_stc.cpp#L1170) use round or straight boxes. Scintilla's `Indicator::Draw` routes both styles to `AlphaRectangle`. The DirectWrite implementation in `src/stc/PlatWX.cpp` draws these with Direct2D. The spelling underline uses a squiggle. **Turning off swatches alone still allows brace highlighting and any enabled error boxes to trigger this path.**

Run each diagnostic in a new process under CDB. Set breakpoints before continuing from the initial stop and check that each resolves to an address both there and at `RtlExitUserProcess`. Count `GdiplusStartup`, `GdipCreateFontFamilyFromName`, `GdipCreateFont`, the DC and both LOGFONT constructors, `GdipGetFamily`, installed collection creation and family count, the three generic family getters and `GdipDrawString`. Verify actual paint technology, grid, dictionary, saved edits and normal exit. Debugger timings are excluded throughout.

| Editor and wxSTC | Completed runs | Runs calling `GdiplusStartup` | Runs creating a GDI+ font |
|---|---:|---:|---:|
| Default, stock | 10 | 7 | 7 |
| DirectWrite, stock | 12 | 0 | 0 |
| Default, rectangle change | 9 | 7 | 0 |

These are diagnostic runs with different controls and repeats. In the stock GDI count-only batch, four keys on Ass text made 202 family queries with swatches enabled and 24 with them disabled. With swatches off, `{orbit}` made 20 queries and `orb it` with normal spaces marked as errors made 10. `orbit` alone made none. Each positive run had one matching font construction per query. Counts include redraws until exit. In the dense stock GDI trace the first query was for Microsoft YaHei UI. The stack reached `wxGraphicsContext::SetFont` through `wxGCDCImpl::SetGraphicsContext`.

The DirectWrite and patched GDI checks included dense typing, Short → Ass navigation, the brace and error cases, opening and closing the color picker, spelling suggestions, a fixture thesaurus and two-row edit/save/undo/redo. DirectWrite also resolved an explicitly requested Microsoft YaHei UI to weight 400, upright. For MultiEdit, verify technology on the typed burst and selection and saved rows across all four steps. Click, undo and redo have no required STC input endpoint. An initial debugger driver lost the process handle at exit and an early checker incorrectly required that endpoint on every step. One swatches-off run exceeded the two-second UI ping while debugging. A separate count-only run completed. Retain the failed attempts separately.

This bounds the result to the observed workflows and APIs. `SurfaceImpl::GradientRectangle` still constructs an ordinary `wxGCDC`, but the subtitle editor does not configure gradient indicators. A later caller that actually needs a GDI+ font can still pay the cost. Loading the DLL or starting GDI+ alone does not establish that it has happened.

#### Changing the GDI+ constructor

In a standalone x64 probe, start GDI+, select Microsoft YaHei UI into a memory DC and fill a bitmap before the font operation. Rotate the order of four modes across four fresh processes per mode. Check the selected face, returned family and draw status. With GDI+ 1.1.26100.9974, median first construction took **367.77 ms by name, 361.63 ms via LOGFONT and 364.36 ms from the selected DC**. The requested height was 16 pixels by name and `lfHeight=-16` through GDI. The returned units differ. This compares initialization costs only.

Calling `InstalledFontCollection::GetFamilyCount` first returned 636 families. Collection construction and enumeration took 372.74 ms, followed by 0.048 ms for the named font. GDI+ startup took at most 3.43 ms and the bitmap and shape work took under 0.34 ms. Pre-enumeration moved the delay to an earlier call. These results do not identify the internal algorithm.

#### Stock GDI versus stock DirectWrite

Use the same launch endpoints, warm-ups and AB, BA, BA, AB order as the [rectangle experiment](#first-paint-and-readiness). In the private [probe configuration](../tools/gui-resize-probe.ps1#L615), set `$config.Subtitle['Edit Box']['Use DirectWrite']` to `$false` for A and `$true` for B. Both used the same executable (`BCB45295`), stock wxSTC (`1EC446B6`), stock wxCore (`D092CA40`) and `en_US`. The tables give milliseconds. Mixed opens on Short and navigates to Ass. The two Skia repeats were independent batches with identical settings.

| Grid and fixture | First editor paint | Launch to both | First Down to both | First Down through repaint |
|---|---:|---:|---:|---:|
| Skia Ass | 545.81 → 124.71 | 852.86 → 423.24 | — | — |
| Skia Ass repeat | 452.76 → 118.33 | 822.12 → 498.71 | — | — |
| wx Ass | 529.57 → 122.15 | 886.45 → 490.19 | — | — |
| Skia Short | 2.24 → 140.09 | 269.65 → 396.83 | — | — |
| Skia Mixed | 2.45 → 115.37 | 291.71 → 408.34 | 777.95 → 11.49 | 782.55 → 15.38 |
| Skia Mixed repeat | 3.47 → 140.14 | 509.10 → 540.04 | 758.84 → 16.99 | 766.75 → 22.61 |
| wx Mixed | 1.56 → 131.30 | 408.58 → 639.07 | 589.96 → 25.08 | 599.39 → 32.12 |

DirectWrite finished the first dense paint and reached both controls earlier in 12/12 pairs. It also shortened the first switch in 12/12 pairs, after paying its own setup cost on the short row. Short first paint was slower in 16/16 pairs. The probe saw `ready` before both controls finished in 54 of 56 launches.

All 3,360 inputs ended on the editor. There were 24 extra paints on the first switches and 12 more on the tenth DirectWrite Down, where the wrap count changed from 18 to 19. The latter stayed in the warmed set, using the first matching paint as usual. Dense GDI typing had 19 wraps throughout. DirectWrite had 18 for the first 34 keys and 19 thereafter. The same input need not give the same line breaks.

The 3,336 warmed samples use the [same P50/P95, wins and baseline range convention](#subsequent-input-latency).

| Grid and fixture | Type | Stationary Down | Scrolling Down |
|---|---|---|---|
| Skia Ass | 8.81/11.17 → 8.64/14.27 (0, 1.53) | — | — |
| Skia Ass repeat | 10.53/15.99 → 10.24/15.32 (1, 8.01) | — | — |
| wx Ass | 15.37/22.17 → 11.86/16.76 (4, 7.85) | — | — |
| Skia Short | 3.62/7.75 → 5.61/11.57 (1, 8.51) | — | — |
| Skia Mixed | — | 7.95/9.84 → 6.90/9.63 (3, 2.30) | 9.62/11.77 → 10.29/17.09 (0, 2.79) |
| Skia Mixed repeat | — | 10.55/17.42 → 10.90/24.84 (2, 15.19) | 12.77/18.25 → 13.56/24.76 (0, 15.76) |
| wx Mixed | — | 20.28/33.15 → 18.78/25.51 (4, 12.38) | 29.85/41.93 → 27.28/46.15 (1, 7.95) |

No group met the E5 improvement criterion. The first Skia Ass typing and Mixed scrolling batches crossed the regression threshold. Native paint P95 rose from 6.62 to 10.31 ms and from 5.63 to 11.56 ms respectively. Neither repeat crossed the threshold, but scrolling P95 was worse in all eight pairs. The cause of the variation remains open.

#### Where DirectWrite spends its first frame

In wxSTC, `SurfaceDataD2D::CreateGraphicsResources` lazily creates a Direct2D DC render target. The editor exposes no choice of target type. To isolate it, time `ID2D1Factory::CreateDCRenderTarget` in a private `PlatWX.cpp` and enclose surface creation, painting and release in a timer in `ScintillaWX::DoPaint`. Stop before copying the client image or writing diagnostic events. Match each capture timestamp to the enclosing STC paint. Check return values, abandonment and the number of target creations.

In 12 new processes with the default target, that one call took 97.39–246.41 ms, **90.18–97.25% of the first `DoPaint`**. Both text format creations and both initial font metric queries had already completed. In the same diagnostic binary, requesting `D2D1_RENDER_TARGET_TYPE_SOFTWARE` instead of `D2D1_RENDER_TARGET_TYPE_DEFAULT` at that one site reduced median target creation from 107.93 to 2.00 ms. Each arm covered Short, Ass and Mixed twice on each grid with `en_US`. There was one target creation per process. This locates the cost at the API boundary. It does not identify which device or driver work the default target performed.

The 12 initial, 48 input and four additional first-switch buffer pairs matched in geometry, wrap count, text length and swatch fill and outline counts. **All 64 pairs differed in RGB**, by up to 23 levels per channel. Short initial buffers differed in 302 pixels along the spelling squiggle. Dense initial buffers differed in 926 pixels. In a separate no-dictionary control on both grids, all ten Short pairs matched exactly. All ten dense pairs still differed in 26–30 pixels at the corners of the two matched brace highlights. A renderer change does not preserve pixel identity.

#### DirectWrite with a software render target

Keep DirectWrite on for both arms. Rebuild uninstrumented wxSTC as in the [rectangle experiment](#reproducing-the-candidate), starting from the original source in each case. A uses the default target (`C641F7E7`). For B (`CFAB4A7B`), change only `D2D1_RENDER_TARGET_TYPE_DEFAULT` to `D2D1_RENDER_TARGET_TYPE_SOFTWARE` in `SurfaceDataD2D::CreateGraphicsResources` in `src/stc/PlatWX.cpp`. Leave the pixel format and alpha mode alone. This affects all DirectWrite surfaces in that DLL. The stock comparison and this one ran in separate batches. Compare A with B within each batch.

| Grid and fixture | First editor paint | Launch to both | First Down to both | First Down through repaint |
|---|---:|---:|---:|---:|
| Skia Ass | 142.56 → 9.34 | 659.25 → 339.92 | — | — |
| Skia Ass repeat | 107.69 → 8.41 | 416.76 → 301.70 | — | — |
| wx Ass | 132.63 → 13.36 | 618.93 → 624.77 | — | — |
| Skia Short | 169.87 → 23.48 | 512.60 → 446.59 | — | — |
| Skia Mixed | 172.37 → 6.80 | 631.81 → 530.59 | 14.09 → 14.56 | 18.20 → 18.47 |
| wx Mixed | 136.83 → 9.82 | 760.36 → 669.73 | 23.64 → 23.03 | 30.11 → 31.44 |
| wx Mixed repeat | 113.83 → 7.03 | 507.77 → 441.44 | 17.62 → 14.83 | 22.54 → 18.94 |

B shortened the first editor paint in 28/28 pairs and the time to both controls in 24/28. The probe observed `ready` before both controls finished in all 56 launches. It came earlier in B in only 17/28 pairs. Both arms had the same per-input wrap counts and dirty areas. All 3,360 inputs ended on the editor. The first and tenth Down each produced 24 additional paints across the two arms. Excluding just the first switches again leaves 3,336 warmed samples.

| Grid and fixture | Type | Stationary Down | Scrolling Down |
|---|---|---|---|
| Skia Ass | 11.38/13.49 → 8.05/11.76 (4, 1.33) | — | — |
| Skia Ass repeat | 7.57/9.68 → 6.65/8.56 (4, 1.03) | — | — |
| wx Ass | 12.20/18.11 → 12.89/19.96 (1, 6.79) | — | — |
| Skia Short | 6.49/9.00 → 5.69/8.08 (3, 1.76) | — | — |
| Skia Mixed | — | 8.43/12.25 → 7.83/11.72 (2, 5.01) | 11.29/14.41 → 10.19/13.24 (4, 3.04) |
| wx Mixed | — | 21.33/24.87 → 21.64/25.94 (1, 3.82) | 31.68/35.68 → 29.38/39.54 (1, 3.49) |
| wx Mixed repeat | — | 15.44/23.00 → 13.79/20.81 (3, 9.32) | 25.75/36.74 → 20.90/29.71 (3, 12.93) |

Only Skia Ass typing passed the improvement criterion, in both batches. Native paint P95 fell from 7.95 to 6.52 ms and from 5.75 to 4.49 ms. The first wx Mixed scrolling batch crossed the regression threshold. Its independent repeat crossed neither threshold. The cause of the variation is unknown.

All ten native checks passed with stock GDI, stock DirectWrite and both rebuilt DirectWrite targets. For the DirectWrite runs, enable the option in a private copy of the fixture and assert `GetTechnology()` after control creation. Early private smoke launches timed out in a modal `wxApp::Initialize` warning before creating the editor. Relinking the harness with `/MANIFEST:EMBED` and checking its Common Controls v6 dependency resolved that setup problem.

With both grids and targets, compare each client capture to a full repaint after typing, dragging a selection, shrinking, growing, scrolling and invalidating narrow bands. The first run failed both Skia grow checks by a 1 × 22 strip at the caret. A separate run reproduced both exact images on each target while idle as the caret blinked. All 24 repaint checks in that run matched. Across targets, the 12 comparisons still differed by 556–1,182 RGB pixels each. Together with the in-paint captures, these results rule out pixel equivalence even when line breaks agree.

### A separate GDI+ font user in the Colors page

A fresh process with stock DirectWrite and Short text reached `GdipCreateFontFamilyFromName` and `GdipCreateFont` once each on opening [Options → Interface → Colors](../src/preferences.cpp#L923) with a translucent **Play cursor**. The same happened after a dense first paint with the GDI rectangle change. Neither the default white nor the opaque control triggered a font lookup. Aegisub registers a [wxColourProperty](../src/preferences.cpp#L344). Its `wxSystemColourProperty::OnCustomPaint` called the ordinary `wxGCDC` constructor. This path is independent of the editor.

Use a fresh isolated profile for **every** run. In the tested build, set `Tool/Preferences/Page` to 7 and `Colour/Audio Display/Play Cursor` to `&H80D03010`. Use `&H00D03010` for opaque and omit the key for the [default](../src/libresrc/default_config.json#L152). The measured executable (`BCB45295`) wrote both explicit values as `rgb(16, 48, 208)`, so reusing its output lost the translucent test condition. The [current writer](../libaegisub/common/option.cpp#L317) preserves nonzero ASS alpha as `&HAABBGGRR` for individual color options and keeps opaque colors in RGB format.

Rebuild only `src/propgrid/advprops.cpp` and relink wxPropertyGrid in two private copies of wxWidgets 3.3.1. Both use the rectangle build of wxSTC (`1E2F6390`) and stock wxCore. A (`AD7403C4`) keeps the original preview. B (`FCAAD615`) adopts the graphics context and sets the black outline explicitly. The original `wxGCDCImpl::Init` supplied that pen. The stack in A returned to `OnCustomPaint+0x1d5`, just after the memory DC constructor call. The paint DC and metafile branches compiled but were not exercised. The window DC overload also normally sets the owning window. This experiment does not establish equivalent behavior for those branches.

The [property grid patch](../cmake/vcpkg-ports/wxwidgets/msw-propgrid-skip-preview-font.patch) is maintained separately so it can be retired independently of the editor change.

Under CDB, both translucent cases went from one family lookup and one font creation to zero. `GdiplusStartup` still ran once in each. The opaque and default controls remained free of font calls. All 13 debugger captures matched for a given configuration. Comparing translucent and opaque settings changed only the 20 × 30 preview area. It retained a black border and 504 interior pixels, RGB (136, 152, 232) with alpha and (16, 48, 208) when opaque.

Without a debugger, open Options after the initial paints on Skia with `en_US`. Time from posting the menu command to the second consecutive client capture with more than 32 colors and an empty dialog update region. Checks include a UI ping, a bitmap copy and file write, with 30 ms between checks. This measures dialog opening and probe overhead. It cannot isolate native paint or display latency. Warm up each arm once, then run four fresh-process pairs in AB, BA, BA, AB order.

| Editor and starting row | Median ms, A → B | A range, ms | B range, ms | Earlier in B |
|---|---:|---:|---:|---:|
| GDI with rectangle change, Ass | 514.65 → 165.56 | 492.41–555.65 | 160.24–170.83 | 4/4 |
| DirectWrite, Short | 516.26 → 154.33 | 493.48–1,080.63 | 140.94–159.42 | 4/4 |

All 20 final dialog captures including warm-ups matched the translucent reference across the entire 856 × 853 client area. After closing Options, all runs saved the expected four inserted characters. These results cover a deliberately configured translucent preview. There is no evidence of this delay with the default cursor color.

Together the two changes avoided the monitored GDI+ font calls on both tested paths. DirectWrite alone covered the editor paths and left the preview unchanged. Any later GDI+ text consumer can still incur first use. The Windows overlay preserves the existing renderer defaults. These measurements do not cover visible IME composition or flicker.

#### Windows overlay verification

The [overlay](../cmake/vcpkg-ports/README.md) was tested against the baseline port with separate x64 vcpkg installations. Both built wxWidgets 3.3.1#1 with MSVC and the same dependencies and features. Only the patch files and portfile differed in the package inputs. Both sides ran the same RelWithDebInfo executable. The probe verified the loaded wxCore, wxSTC and wxPropertyGrid paths and hashes for each process.

On Windows at 120 DPI with the Skia grid, GDI editor and `en_US` dictionary, each row below used one warm-up per side followed by four fresh-process pairs in AB, BA, BA, AB order. Both measurements improved in all four pairs. The Colors measurement includes the capture overhead described above. Opening on short text keeps the editor from paying the first font lookup before the dialog opens.

| Median time in ms | Stock port | Both patches |
|---|---:|---:|
| First editor paint after loading dense Ass text | 362.72 | 7.83 |
| Opening Colors with a translucent Play cursor after Short text | 534.86 | 169.90 |

In separate debugger runs, the stock DLLs made 202 GDI+ font family lookups and matching font creations during dense editing with four keys. With Short text, they made one lookup and one font creation for the translucent preview and neither for the opaque control. The patched DLLs made none in these runs. GDI+ still started on the two translucent paths.

Across both grids, 32 post-key editor captures, 32 grid captures and four complete Options dialogs matched their stock counterparts pixel for pixel. A separate native probe also matched full RGB output for memory, paint and enhanced metafile DCs. The metafile replay used alternating blue and white pixels for the translucent sample, so compare the entire swatch.

An earlier debugger launch timed out on the private probe's two-second startup ping. Two stock Short runs, one under the debugger, showed no text updates after closing Options and failed the saved-text check. Their cause is unknown. The Short timings above use a separate complete batch that checked dialog destruction and editor focus. All four typed characters reached the saved file in every run used for the table.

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

### Frame trace delivery

[FrameLog](../src/perf_trace_log.h) captures the steady-clock timestamp before formatting and sends grid host, Skia, skipped paint and STC paint records straight to the existing trace buffer. Their section, severity and payload remain available in `trace.ndjson` when `log` is enabled. They no longer appear in the ordinary log file or its recent-message list. Ordinary Info and more severe messages still wait for the log sink. The [trace writer](visual-tools-performance.md) flushes ordinary batches in the background. The UI can still wait for queue space or an immediate flush. Normal shutdown drains the queue. Abrupt termination can lose buffered performance events.

On Windows at 120 DPI use `-Scenario Type -Steps 60 -Backend skia -TextCase Ass -Dictionary en_US` with `video,log` and default wxSTC. Compare the same full-scan build with only the frame call sites switched between ordinary Info and direct tracing. After a separate eight-key warm-up, run AB, BA, BA, AB. The diagnostic builds (`99F039AB` and `02F061D1`) timed the call to `queue->Sync(deliver)`, recorded UI thread waits and used the same external WM_PAINT hooks. The stock-runtime pair (`7588C09C` and `1366DC86`) used the regular probe without these diagnostics. Local evidence is under `build-dir/perf/nhs5/matched`. Earlier runs at its parent used different width instrumentation on the two sides and are excluded from this comparison.

| Endpoint, pooled P50 / P95 in ms | Info | Direct |
|---|---:|---:|
| Skia record, synchronous queue call | 0.074 / 0.101 | no call |
| Host record, synchronous queue call | 0.033 / 0.060 | no call |
| Both grid calls per key | 0.110 / 0.149 | no call |
| STC record, synchronous queue call | 0.066 / 0.142 | no call |
| Last change to STC paint entry | 2.618 / 4.529 | 2.484 / 4.158 |
| Input to external STC window procedure return | 9.318 / 14.110 | 9.284 / 14.616 |
| Input to both trace timestamps, stock runtimes | 8.291 / 12.134 | 8.009 / 10.806 |

All 960 measured inputs had one handler, one grid frame and one editor paint, with one Skia record per grid frame and no fallbacks. External hooks agreed on all 480 diagnostic inputs. Session entry counts matched parsed NDJSON through shutdown. Including startup and teardown, the diagnostic runs had 752 frame records with 752 matching queue calls vs 753 records with none. Between the last change and STC paint entry the number of inputs sampled in `WrAlertByThreadId` fell from 44/240 to 0/240. `WrResource` remained on 47/240 and 43/240. The external P95 favored direct tracing in one pair, with a 3.25 ms baseline range. The stock P95 also favored it in one pair, with a 3.94 ms range. Keep the change to eliminate synchronous frame delivery from the measurement. Neither endpoint establishes a repeatable typing latency change.

### Verification and limits

Run `python -B -m unittest discover -s tests/smoke -p test_grid_probe.py` for the synthetic pairing checks. They cover stale requests, paints crossing handler boundaries, missing events, bursts, legacy traces, grid paints crossing the last handler and missing, stale or ambiguous renderer events.

We replayed 682 distinct traces through the summarizer from `fb4687e7a` and the updated version with `--samples`. All previous sample and group fields matched across 38,041 windows. In 37,747 windows the two outer gaps were nonnegative and summed to `wait_other_ms`. In 21,038 windows a nested Skia record gave a delay within the host duration. Only 28 of these delays exceeded 1 ms, with a maximum of 73.81 ms in a discarded line-buffering run. The replay includes separate diagnostic and control runs, so these counts verify the parser and cannot estimate the frequency of stalls in ordinary use.

The first E5 build (`0D756107`) and the restored RelWithDebInfo build (`BCB45295`) used the original wxWidgets DLLs. Both passed `subs_edit_stc_smoke` and the isolated desktop checks for Type, Down, MultiEdit, menus, color and the plain editor. For each build, `test-aegisub` ran 3,145 tests with 3,108 passes and 37 skips. Two skips depended on Windows and the Skia build. The others needed xy-VSFilter (17), LsmasNative (13), AviSynth (4) or libplacebo (1). The original E5 C++ changes had no changed-line clang-format replacements or clang-tidy diagnostics.

After reverting the trials, 186 pairs of editor captures and 186 pairs of grid captures matched between the two builds. They covered both grids, narrow windows, wrapping and scrolling. Another 18 editor surface pairs matched across ordinary painting, dragging, shrinking, growing, scrolling and band invalidation with wx/GDI, Skia/GDI and wx/DirectWrite.

The native smoke suite captures text, byte styles, indicator masks and swatch values on the first paint following a splice. It checks both ends of a line, replacement, clearing, combining marks, emoji, dictionary changes, deferred styling, Lua, double-click selection, nested freeze and wrapping. The logic suite also checks template mode and lookup counts.

The first MultiEdit run timed out saving after undo. The trace recorded Windows sharing violation 32. An isolated file test reproduced the open handle when PowerShell stopped enumerating `File.ReadLines` after three rows. The probe now closes the reader before the next save. Three runs on A, a Skia Ass check on the first E5 build and two restored-build runs verified the two selected rows and unchanged neighbor after the burst, one undo and redo. Three changes shared one editor paint in each burst.

Both restored MultiEdit runs drew 29 text rows for a two-row edit. In that build, [SetSelectedRows](../src/subs_edit_box.cpp) provided no changed rows for multiple selections, so [OnSubtitlesCommit](../src/base_grid.cpp) invalidated the text-dependent columns. In the wx Ass run with `en_US`, the burst took 126.00 ms, including 108.20 ms in the grid host and 10.38 ms in the editor. The Skia run used `probe`. These are correctness observations with different dictionaries and do not support a backend comparison.

**MultiEdit follow-up.** Text edits now publish the actual changed lines through the existing synchronous commit details. The grid checks their source mapping and repaints each visible row including CPS and the shared borders. Unknown sets and mismatches keep the column fallback. Structural changes and undo history restores still take the reset path.

Compare `build-dir/perf/m46b/{before,after,verify}-*` on Windows at 120 DPI, 1500 × 1000, 2,000 rows and `-Dictionary absent`. The baseline (`13D90C08`) and candidate (`A4304FDD`) each ran all four selections on Short and Ass in wx and Skia. Each burst generated three changes and one paint per control. All 16 baseline grid paints projected and drew 29 rows. Both counts fell to two for adjacent rows, disjoint rows and rows separated by a collapsed group, and one with the first selection scrolled away. The adjacent Ass grid host took 132.60 → 7.45 ms on wx and 12.52 → 1.64 ms on Skia. These are individual bursts. Separate `-VerifyGridSurface` runs matched all 68 forced repaints, including undo and redo. Only the 14 expected visible Short CPS cells changed during typing. Dense text exceeds the CPS display limit.

The inactive desktop probe checked the spelling correction from `orbyt` to `orbit` with en_US and the synonym `trajectory` for `orbit` using a small test thesaurus. A combined popup script could not reliably move to the next word after closing a menu, so each menu was checked in a separate host. A swatch click opened Select Color, which was cancelled. The plain editor passed the resize paint policy and its grid matched a full repaint.

The Windows host reported a GE278URX and a PHL 245E1. The probes did not exercise either physical display with a real input method. Composition, confirmation, cancellation, candidate-window placement and visible flicker during rapid line changes still need observation on the visible desktop, with the active dictionary and display recorded. No other platform was tested.

## G5 column widths and metadata edits

[BaseGrid](../src/base_grid.cpp) now projects the visible metadata fields of a known single source row once. Each [metadata column](../src/grid_column.cpp) stores the maximum and up to two line IDs. The [maximum tracker](../src/grid_core/grid_layout.cpp) survives reordering and includes folded and off-screen rows. Losing the last known source triggers one scan of that column, even when a third, untracked tie exists. During a rescan, the temporary helper reads measurements from the last full scan. New strings stay local to the edit, so intermediate keystrokes cannot grow the retained cache. The grid repaints the edited row and any changed visible states if the final widths, folding gutter and viewport are unchanged. A layout change repaints the window.

Multi-row and mixed edits, map resets and invalid measurements keep the full path. A time edit in frame mode marks the start and end widths dirty. The next metadata edit checks both columns once, preserving idle coalescing during a drag. A global timecode change immediately refreshes every visible frame label even when the columns keep their widths. A switch to wx rebuilds the row height and widths before the first wx paint. The projection count includes a single-row check even if measurement later falls back to a complete scan. The full scan visits each enabled metadata column, including one that currently occupies zero pixels.

### Reproduction and checks

Use Windows x64 RelWithDebInfo, 120 DPI, Tahoma 8 pt, default wxSTC, no ready dictionary, Short text and override mode 1. The 1500 × 1000 window had a 1457 × 708 drawable grid and 20 px rows. A was the full scan at `8c572723b` with the same frame delivery, commit timing, width counters and column logging as the candidate. Its executable hash starts with `1366DC86`. The final incremental build E starts with `679577B0`. The baseline instrumentation patch, matched executables, raw traces and replay checks are local to `build-dir/perf/g5`. Apply `instrumentation.patch` to the baseline sources and use the current probe for both builds.

```powershell
$root = 'build-dir/perf/g5-example'
$exe = 'build-dir/RelWithDebInfo/Aegisub.exe'
$common = @('-Executable', $exe, '-BuildConfig', 'RelWithDebInfo', '-Backend', 'wx', '-RowCount', 10000, '-TextCase', 'Short')
pwsh -File tools/gui-resize-probe.ps1 @common -Scenario Metadata -Steps 30 -Artifacts "$root/edits"
pwsh -File tools/gui-resize-probe.ps1 @common -Scenario Down -Steps 60 -Artifacts "$root/keys"
pwsh -File tools/gui-resize-probe.ps1 @common -Scenario Metadata -Steps 6 -VerifyGridSurface -Artifacts "$root/check"
python tools/summarize-grid-probe.py "$root/edits" "$root/keys" "$root/check" --samples -o "$root/summary.json"
```

Run each backend and row count separately. For each pair, compare the same edit indices in A and E, grouping both sides by E's branch. A always rebuilt the layout. `width_ms` measures the column calculation within the synchronous `SetSelectedRows` scope (`commit_ms`). It includes measurement and any full projection or rescan. The initial single-row diff is part of the commit outside this timer. `input_to_grid_ms` runs from native dispatch to completion of the first presented grid paint that started at or after the commit finished. The intervals overlap. The editor can also spend time updating controls and recording history.

In the separate surface runs, the probe switched from ASS time to exact time and back to force a full width calculation, then invalidated the grid. All 80 operations across the four groups matched their full repaints, including undo, redo and multi-selection. Every metadata width vector, visibility mask and folding gutter matched the reference. Saved actor, effect, event type and unchanged text were checked against the inputs. The multi-row edits took the full path.

A private build (`edge/trial4`) also injected 26 operations per backend into a 100-row document and forced a full scan after each capture. All 52 operation receipts, final geometries and pixel comparisons passed. Cases included a folded maximum, hidden and off-screen comments without repaint, signed margins, style and layer changes, hidden columns, a mixed commit, sorting and then shrinking a maximum, deleting it, undo and redo, timecodes, font size, borrow invalidation, reload and backend changes. A simulated 96-to-120 DPI event exercised invalidation at fixed physical DPI. A renderer replacement and a forced Skia measurement failure tested both directions. These hooks are absent from the shipped application. Earlier trials with missing key receipts or incorrect sort and reload assumptions remain in the same directory. Pixel matches alone could not verify those operations.

### Edit measurements

After two warm-up launches per group, `final1` through `final3` ran E/A, A/E and E/A. Each of 24 processes made 41 edits. All 984 inputs had one commit, one width pass and one matching grid frame, with no fallback or extra paint. Replay checked every saved row, selection size, column mask and width vector. Timing runs took no screenshots. Values are pooled nearest-rank P50/P95 in ms, A → E. Each group has 105 local edits, 15 width changes without a rescan and three last-maximum rescans per build. For a rescan the P95 is the maximum of just three observations.

| Backend and rows | E path | Width | Commit | Input to grid |
|---|---|---|---|---|
| wx 2,000 | Local | 0.55/0.77 → 0.17/0.30 | 0.74/1.04 → 0.37/0.59 | 11.46/14.60 → 3.67/4.66 |
| wx 2,000 | Resize | 0.54/0.66 → 0.18/0.31 | 0.71/0.84 → 0.37/0.56 | 11.24/13.51 → 11.08/13.48 |
| wx 2,000 | Rescan | 0.48/0.50 → 0.36/0.41 | 0.71/0.72 → 0.62/0.86 | 11.55/24.86 → 10.82/11.19 |
| wx 10,000 | Local | 2.34/2.97 → 0.19/0.33 | 3.06/3.90 → 0.90/1.26 | 14.53/19.48 → 4.61/6.20 |
| wx 10,000 | Resize | 2.43/3.37 → 0.22/0.32 | 3.05/4.17 → 0.90/1.46 | 14.49/19.24 → 12.15/14.06 |
| wx 10,000 | Rescan | 2.24/2.42 → 1.06/1.18 | 3.56/3.68 → 2.00/2.08 | 14.69/18.34 → 12.51/12.80 |
| Skia 2,000 | Local | 0.42/0.61 → 0.06/0.16 | 0.63/0.90 → 0.29/0.59 | 6.54/8.49 → 3.25/4.35 |
| Skia 2,000 | Resize | 0.43/0.72 → 0.09/0.21 | 0.62/1.06 → 0.28/0.43 | 6.57/7.90 → 6.37/7.75 |
| Skia 2,000 | Rescan | 0.42/0.45 → 0.27/0.31 | 0.62/0.75 → 0.56/0.58 | 6.74/7.16 → 6.24/6.24 |
| Skia 10,000 | Local | 2.14/2.69 → 0.07/0.15 | 2.82/3.42 → 0.76/1.23 | 8.68/10.67 → 4.01/5.06 |
| Skia 10,000 | Resize | 2.14/2.69 → 0.10/0.16 | 2.89/3.36 → 0.80/0.98 | 8.87/10.36 → 7.15/8.29 |
| Skia 10,000 | Rescan | 2.04/2.11 → 1.01/1.02 | 2.89/3.00 → 1.80/1.85 | 8.92/9.26 → 7.67/7.89 |

A projected the entire document for width, made 13 measurements and painted 35 rows (1,031,556 pixels). All 420 local E edits projected one row for width, made 3/4 measurements at P50/P95 and painted one row including its bottom edge (30,597 pixels). The first tied actor shrink stayed local. The last source required a single extra actor scan and six measurements. Growth that changed the geometry required four measurements and no scan. Both geometry-changing branches still painted 35 rows. Local width, commit and input-to-grid P95 improved in all three pairs in each group by more than the baseline range when pooled. The remaining commit cost grew with document size. See `final-Metadata.txt` for individual rounds and `replay.py` for the raw-event and ASS checks.

### Rescanning the last maximum on 2026-12-13

Use the Metadata command above with `-Steps 6` and `-MetadataActors Repeated` or `-MetadataActors Distinct`. Both fixtures begin with two equal maxima. The remaining 9,998 actors share a name or have distinct names. Run `-VerifyGridSurface` separately.

The wx-only comparison used the same width timer in all builds. A private switch forced full scans by bypassing the incremental path. The cold runs cleared the string measurements before each metadata edit while preserving the maximum trackers. Each comparison ran three pairs in alternating order. The table below uses nearest-rank P50/P95 in milliseconds. Each last-maximum group has three samples per build, so P95 is the slowest sample.

With warm, distinct names, the initial full scan comparison showed the problem. The full path needed 13 measurements and 10.02/11.82 ms. G5 measured 10,003 strings and took 48.80/52.07 ms. The next comparison paired G5 with read-only reuse of the full-scan measurements.

| Actors and cache | Measurements, G5 → reuse | Width, G5 → reuse | Commit, G5 → reuse | Input to grid, G5 → reuse |
|---|---|---|---|---|
| Distinct, warm | 10,003 → 5 | 39.13/39.32 → 3.18/3.62 | 40.30/40.61 → 4.08/4.54 | 190.73/195.83 → 141.16/171.68 |
| Distinct, cold | 10,003 → 10,003 | 43.76/57.27 → 48.48/49.29 | 45.89/59.49 → 50.82/51.40 | 346.15/358.38 → 342.81/353.41 |
| Repeated, warm | 6 → 5 | 1.80/2.46 → 1.28/3.94 | 3.15/4.51 → 2.72/6.29 | 21.65/38.39 → 22.72/101.52 |
| Repeated, cold | 6 → 6 | 1.16/1.37 → 1.20/1.56 | 2.22/2.47 → 2.17/2.80 | 19.43/24.34 → 17.79/21.34 |

Both incremental builds visited one edited row plus 10,000 actor rows when the sole maximum shrank. Shortening a tie and ordinary edits projected one row each. The 18 ordinary warm, distinct edits per build took 0.25/0.31 → 0.25/0.38 ms for widths. Only warm, distinct rescans showed a consistent large benefit. The repeated-name tail includes a 101.52 ms input. The timing runs used the legacy host timestamps. Local evidence in `build-dir/artifacts/grid-81eaf4` includes the order, raw traces, `all-measurements.csv` and `percentiles.csv`.

The paired timings exclude one run that failed saved-field validation. Both actor names stayed unchanged and the effect became empty. A controlled replay on the same executable showed that holding Ctrl on the private queue translated the first A into `WM_CHAR 0x01` (Select All) and left the actor unchanged. Releasing Ctrl produced `0x61` and one commit. The failed trace ended before the comment toggle and did not record modifier state, so the original trigger remains unconfirmed.

### Navigation controls

The first candidate B (`B186342F`) used A/B, B/A and A/B. At 2,000 rows its stationary time to both paints rose at P95 on wx (4.08 → 6.08 ms) and Skia (2.90 → 4.48 ms). Neither path calculated column widths during navigation. We retained those samples separately in `run-Down.txt`. E added document and measurement guards. Its first three pairs used the reverse order. A separate four-pair check used A/E, E/A, E/A and A/E. Each process sent 60 Down keys after separate warm-ups. The first 32 keys kept the viewport stationary and the next 28 scrolled. All 3,360 windows in the two E comparisons had one grid and one matching editor paint, with no fallback, extra frames or width work. The rectangles, rows, text bytes and query counts matched per input. The editor always finished last.

| Backend and rows | Movement | First three pairs, both paints P50/P95 in ms | Four balanced pairs, both paints P50/P95 in ms |
|---|---|---|---|
| wx 2,000 | Stationary | 3.20/5.73 → 3.05/6.92 | 2.67/3.39 → 2.64/3.51 |
| wx 2,000 | Scrolling | 3.74/5.79 → 4.90/7.17 | 3.52/4.38 → 3.52/5.26 |
| wx 10,000 | Stationary | 2.77/3.67 → 2.72/3.59 | 2.75/4.04 → 2.72/3.64 |
| wx 10,000 | Scrolling | 3.56/4.22 → 3.50/4.48 | 3.61/5.08 → 3.56/4.42 |
| Skia 2,000 | Stationary | 2.11/2.58 → 2.18/3.22 | 2.23/3.13 → 2.24/2.99 |
| Skia 2,000 | Scrolling | 2.65/4.11 → 2.76/3.62 | 2.78/3.93 → 2.84/3.78 |
| Skia 10,000 | Stationary | 2.15/2.91 → 2.28/4.11 | 2.22/3.12 → 2.19/3.01 |
| Skia 10,000 | Scrolling | 2.69/4.15 → 2.69/3.58 | 2.83/4.59 → 2.80/3.91 |

The balanced check did not reproduce the stationary Skia increase. At 2,000 rows wx scrolling P95 increased in three of four pairs. The pooled increase of 0.88 ms exceeded the baseline range of 0.34 ms. The grid paint P95 moved from 2.12 to 2.24 ms and the gap between grid completion and editor paint from 0.70 to 1.13 ms. These are separate distributions. The slowest E scroll spent 6.16 of 11.39 ms in that gap. See `final-Down.txt`, `nav-Down.txt` and their respective `-tails.txt` files.

The last three wx pairs at 2,000 rows used A/E, E/A and A/E with 360 keys per launch. All 2,160 inputs matched both paints. The first 28 scrolling keys improved at P95 in each pair (pooled 5.50 → 4.77 ms). Over all 328 scrolling keys per launch, the grid paint was 1.62/2.21 → 1.65/2.22 ms and both paints took 3.58/4.84 → 3.60/4.87 ms. The latter P95 change was within the 0.30 ms baseline range. Across all ten A/E pairs the first 28 scrolls regressed at P95 in five pairs, with a pooled change of +0.80 ms against a 3.12 ms baseline range. The rolling and stationary tails varied by batch. No repeatable navigation regression was established. The cause of the isolated increases remains unknown. `long-wx.txt` includes all ten pairs and separates the later 300 scrolls.

The RelWithDebInfo suite passed 3,113 tests with 37 configuration skips. The focused checks included the STC smoke test and a fixed-seed 1,600-step comparison against independent full scans. The Python suite passed 19 tests. The seven changed translation units had nine changed-line readability findings and no new modernize or performance diagnostics. These results cover Windows only.

## Windows native Grid trial on 2026-12-21

The trial compared wx, a Skia geometry path and a Windows native geometry path. The two raster paths shared system DirectWrite layouts, default rendering parameters and a single persistent bitmap per grid.

Use the [probe procedure](#reproduction-and-evidence) with `-Backend native`. Add `-TextCase Mixed -Scenario Down -Steps 6 -VerifyGridSurface` for combining marks, right-to-left text, fallback and truncation. Verification saves the initial frame and each local/full pair, plus a difference bitmap on mismatch. Run the summarizer with `--samples` to inspect actual backends, dirty rectangles, width passes and cache counters. A comparison requires the requested backend in both windows. `renderer_pixels`, `renderer_rectangles` and `renderer_to_host_ms` cover both raster paths. Historical Skia keys remain available.

### Protocol and baseline

The unmodified x64 RelWithDebInfo build at `8c7610e65` (executable SHA-256 prefix `A16FB4E9`) used the same Windows host, 120 DPI, Tahoma 8 pt, a 1500 × 1000 window, a 1478 × 708 grid, 1457 drawable pixels and 20 px rows. Inputs used 2000 rows, override mode 1 and detailed paint timing. Three pairs of original Skia Ass Type runs gave median absolute paired P50/P95 differences of 0.074/0.042 ms for host time, 0.305/0.288 ms to grid completion and 0.873/1.513 ms to both controls. These are edit-case noise estimates. Noise in other workloads is unknown.

Compare three rounds in original Skia, system-parameter Skia, native, wx order, reversed in round two. Report nearest ranks over original samples. Flag a slowdown if the median of the three paired percentile differences exceeds both 5% of the median control percentile and the same-version estimate for that metric. This screening rule cannot establish equivalence. Input times end at paint completion and exclude desktop composition.

Original Skia Short Down changed 102 pixels on the first of 42 full references. Of those, 96 were outside the 41 px dirty band and matched the previous image until the full repaint. All changes were at x 392 or 399 along glyph edges in “with”, across 34 rows, with a maximum channel change of 20. Neither pass missed or evicted a layout. The other 41 comparisons and all 19 wx Pixels comparisons matched. The earlier G6 failure involved different text and 81 pixels. A common cause remains unproven. Local evidence is under `build-dir/perf/baseline-original-Short-Down/`, including `drift.json`, `diff.png`, the BMPs, the input and the trace.

The separate Mixed fixture also exposed a 206-pixel change in original Skia on the first Down step, 198 outside the band. Three fresh original processes without input then gave 18 identical full-to-full pairs. Their initial images differed from the failing launch’s initial image by the same 206 pixels and agreed with its full reference outside the selection. See `fixture-original-Mixed-Down/` and `full-controls/`. The initial images already varied between processes, so the observations alone do not attribute the change to dirty-region painting.

### Build and recovery checks

The x64 RelWithDebInfo builds used the release-x64 preset and the same existing x64-windows-release packages with manifest installation disabled. The coexistence build (`F86AEA95`) and the Grid-off build (`FF441236`) linked, imported and loaded Skia. Audio Display and Lua Drawing were still enabled in both. With all three consumers off (`BA288EB3`), the link dependencies, dumpbin imports and loaded modules contained DirectWrite and no Skia. This checks binary dependencies with a shared package tree. It does not test provisioning a fresh package tree. See `build-dir/perf/dependencies.json` and `imports-*.txt`. The two Grid-off builds and the packaged Grid-off executable each presented 19 native Pixels pairs with zero differences. The ZIP includes a process-local native launcher. Direct launch retains the wx default.

The native and Skia smoke targets passed, including first and second blit failures, invalid dimensions, translucent text failure, clipping, mirrored coordinates, layout eviction and eight create/resize/destroy cycles. Before and after those cycles the native process had 17 GDI objects, 164 handles and 7,991,296 private bytes. The Skia process had 17, 168 and 8,151,040 respectively. These samples cover the tested interval only. The final `test-aegisub` ran `gtest-run` with 3379 passes and 20 skips for platform, feature and optional xy-VSFilter cases. The initial run skipped 14 additional cases before the existing FFMS2 and LsmasNative DLLs were staged. See `latest.log` and `media-dependencies.json`. Four old configurations containing the retired ClearType key and both values of the legacy preference, with and without opposing environment overrides, produced the expected wx or Skia backend and 12 exact Click pairs.

### Surface and interaction evidence

All 156 native comparisons on the coexistence build confirmed the requested backend on both sides. 155 were pixel-exact. This covers Short Pixels and Down, Ass VideoPixels, Click, Type, MultiEdit, Metadata, TimeDrag with undo/redo, folded MultiEdit, modes 0 and 2 in Ass Pixels and the Mixed Down fixture. The private-desktop fallback driver passed 22 checks, including measurement failure injected at the slot boundary and a real translucent-foreground paint failure. Both paths recovered the wx geometry and images. The partial-paint timing driver passed six checks. Evidence is in `build-dir/artifacts/driver-{fallback,raster}/`.

**One native Mixed Down comparison failed.** On step `001-down` the full reference changed 69 pixels across 34 rows, 64 outside the update at (0,40) sized 1457 × 41. Those 64 pixels still matched the preceding full frame before the new reference. The maximum channel change was 78. Neither pass missed or evicted a layout. The native initial capture, first pair and second partial capture differed from system-parameter Skia at 69 pixels each. From the second reference onward the two renderers matched. See `px-native-Mixed-Down/drift.json`, the difference BMP and `summary.json`. No tolerance was applied.

Of the 150 matched files per renderer (including initial frames) across Short Down, Short Pixels, Mixed Down and Ass Type, 146 were identical between system-parameter Skia and native. Switching from the original parameters to system defaults changed every image. All three renderers put the Short and Mixed vertical rules at 0, 39, 112, 185, 218 and 270 px. Row height, column widths and vertical ink extents in the sampled rows agreed. Horizontal ink edges could move one pixel with the parameter change. In each initial Mixed image the precomposed and decomposed accent controls matched, as did the 512-unit truncation and literal ellipsis rows. Mixed text included Chinese, kana, Korean, Arabic, Hebrew and emoji. This checks visible fallback, not the identity of each font. Mirrored DC tests cover RTL coordinates and glyph orientation, without exercising a fully localized RTL desktop. See `geometry.json` and `px-*-Mixed-Down/scripts.png`.

Two further fresh processes per system-parameter renderer gave 24 exact Mixed Down pairs. The four new initial images matched the Skia reference. The discrepancy remains unexplained and fails the strict pixel gate. The first native folding-column run timed out opening Edit before Redo, after 190 successful checks. The failure inventory had no menu popup. Serial native and wx controls then passed all 202 checks each, including Redo and normal exit, with 40 host frames each on the requested renderer. These runs do not establish the cause of the timeout. See `repeat*-*-Mixed-Down/` and `build-dir/artifacts/{driver-fold,fold-serial-*}/`.

### Single-DPI timing results

**Keep native opt-in.** The trial did not establish pixel or latency equivalence. Cross-monitor DPI transitions and native Linux/macOS execution remain unverified. The build guards keep the Windows renderer out of other platforms.

The 72 isolated processes covered 4320 input windows. No missing, extra, coalesced, failed, deferred or fallback frames, missing renderer events, merged updates or row mismatches were recorded. The four controls shared each fixture, DPI and geometry. Original means the saved grayscale build. System Skia and native use the same executable and DirectWrite settings. Host covers Grid planning through paint DC release. Grid and Both start at dispatch and end at Grid completion or completion of both Grid and the editor. Forced paints have no editor input. Entries are pooled P50/P95 in ms. Each backend and fixture has nine initial paints, 60 per forced pattern, 96 stationary and 84 scrolling navigation inputs, and 180 edits.

| Case | Interval | Original | System Skia | Native | wx |
|---|---|---:|---:|---:|---:|
| Short first | Host | 6.71/7.08 | 5.10/5.62 | 4.87/5.43 | 13.94/16.36 |
| Short full | Host | 3.18/4.02 | 2.06/3.07 | 2.30/3.23 | 8.80/13.15 |
| Short full | Grid | 3.28/4.10 | 2.14/3.21 | 2.43/3.31 | 8.87/13.30 |
| Short contiguous | Host | 0.67/0.89 | 0.56/0.79 | 0.55/0.80 | 1.59/2.06 |
| Short contiguous | Grid | 0.74/0.99 | 0.64/0.90 | 0.64/0.91 | 1.70/2.16 |
| Short sparse | Host | 0.79/1.05 | 0.65/0.84 | 0.66/0.92 | 2.16/3.11 |
| Short sparse | Grid | 0.88/1.13 | 0.73/0.94 | 0.74/1.12 | 2.24/3.20 |
| Short stationary | Host | 0.46/0.63 | 0.40/0.68 | 0.36/0.49 | 1.24/1.63 |
| Short stationary | Grid | 1.22/1.73 | 1.23/1.81 | 1.12/1.64 | 2.02/2.93 |
| Short stationary | Both | 2.30/3.22 | 2.35/3.38 | 2.18/3.38 | 3.15/4.76 |
| Short scrolling | Host | 0.67/0.97 | 0.69/0.96 | 0.57/0.83 | 1.62/2.27 |
| Short scrolling | Grid | 1.72/2.62 | 1.84/2.56 | 1.68/2.36 | 2.58/3.56 |
| Short scrolling | Both | 2.62/3.90 | 2.92/4.31 | 2.68/3.71 | 3.44/4.84 |
| Short edit | Host | 0.53/0.67 | 0.48/0.68 | 0.45/0.70 | 0.79/1.15 |
| Short edit | Grid | 1.72/2.76 | 1.69/2.51 | 1.66/2.64 | 2.02/2.97 |
| Short edit | Both | 2.72/4.11 | 2.67/3.96 | 2.68/3.95 | 2.99/4.35 |
| Ass first | Host | 32.11/38.47 | 32.83/40.79 | 28.18/33.67 | 104.81/129.64 |
| Ass full | Host | 9.12/12.74 | 6.17/8.70 | 5.85/7.70 | 105.53/131.05 |
| Ass full | Grid | 9.18/12.84 | 6.22/8.77 | 5.93/7.79 | 105.61/131.11 |
| Ass contiguous | Host | 1.14/1.61 | 0.85/1.22 | 0.84/1.20 | 10.10/13.89 |
| Ass contiguous | Grid | 1.25/2.01 | 0.95/1.39 | 0.93/1.32 | 10.18/14.00 |
| Ass sparse | Host | 1.68/1.90 | 1.03/1.44 | 1.12/1.48 | 12.35/16.38 |
| Ass sparse | Grid | 1.78/1.99 | 1.10/1.53 | 1.20/1.60 | 12.43/16.45 |
| Ass stationary | Host | 0.78/1.12 | 0.65/0.89 | 0.66/0.86 | 6.87/9.05 |
| Ass stationary | Grid | 2.30/3.39 | 2.03/3.03 | 2.12/2.74 | 8.53/10.90 |
| Ass stationary | Both | 6.85/10.14 | 6.58/8.77 | 6.88/8.81 | 18.42/24.13 |
| Ass scrolling | Host | 1.91/2.73 | 1.68/2.33 | 1.66/2.31 | 12.40/16.19 |
| Ass scrolling | Grid | 3.59/5.35 | 3.32/4.60 | 3.32/5.61 | 14.17/18.75 |
| Ass scrolling | Both | 7.71/11.13 | 7.28/10.25 | 7.49/11.22 | 25.94/31.98 |
| Ass edit | Host | 1.40/1.88 | 1.31/1.80 | 1.28/1.77 | 3.79/5.02 |
| Ass edit | Grid | 3.07/4.52 | 3.03/4.13 | 2.96/4.48 | 5.56/7.41 |
| Ass edit | Both | 7.72/11.12 | 7.41/10.25 | 7.42/10.86 | 13.83/21.71 |

Four comparisons crossed the paired screening threshold against system Skia. None crossed it against original Skia. Individual phase percentiles describe different samples and cannot be added to explain the tail.

- Short full host P50 was slower by 0.274, 0.350 and 0.068 ms. Native median text raster time was 0.911 ms versus 0.803 ms, while background and rules individually took less time. Short contiguous host P95 changed by +0.056, +0.175 and −0.207 ms, reversing direction in the last round.
- Ass sparse host P50 changed by −0.056, +0.268 and +0.180 ms. Median text raster was 0.720 versus 0.615 ms. There is no consistent evidence that the native fills caused either redraw slowdown.
- Ass scrolling input-to-Grid P95 rose by 0.411, 0.656 and 1.095 ms. Pooled dispatch-to-paint-start P95 was 3.207 versus 2.725 ms. The slowest native input spent 6.772 of 8.464 ms before Grid painting started. Host P95 was 2.313 versus 2.334 ms, and presentation P95 was 0.075 versus 0.074 ms. The input tail deserves further investigation before a default change.
- Ass editing host P95 was 1.647, 1.916 and 1.540 ms on native versus 1.695, 1.817 and 1.625 ms on system Skia. The earlier G6 host regression did not recur consistently. Native input-to-Grid and both-control pooled P95 still exceeded system Skia by 0.35 and 0.61 ms. The slowest native edit spent 1.855 of 2.516 ms in layout creation.

Local evidence under `build-dir/perf/` includes `protocol.txt`, `sequence.log`, `versions.json`, each `t{round}-{variant}-{case}-{scenario}/summary.json` with the sample windows, `metrics.csv`, `deltas.csv`, `breakdown.csv` and `issues.json`. The summaries use the repository probe and parser. First-paint timings include the initial viewport before the fixed-size resize.

## G6 subtitle grid text rendering on 2026-12-13

**Defer the text and CPS caches. Keep wx as the default and the existing hybrid renderer as an option.** During navigation the potential saving from either calculation was too small to separate from the cost of measurement and normal variation. On dense text the native Windows prototype retained much of the hybrid renderer’s advantage over wx. A mixed-script pixel discrepancy, variable interaction latency and limited gains over the hybrid path leave the case for a third renderer unproven.

### Reproduction and evidence

The timing experiment used `d11dccf2f` and the instrumented RelWithDebInfo x64 executable `6F2C85C6` (SHA-256 prefix). It predates incremental column widths, direct delivery of frame records and the drag fix. Both controls used the same column-width code. The [integration checks](#g6-integration-checks) below cover the combined changes separately. All GUI hosts used inactive desktops and fresh profiles. The startup check from `919923df64` waited for the physical window size and settled paints. Builds and timed runs shared one Windows mutex. The 1,500 × 1,000 window at 120 DPI gave a 1,478 × 708 grid with 20 px rows, 1,457 drawable pixels across and Tahoma 8 pt. Columns were line number, start, end, CPS, style and text. We requested the absent dictionary and confirmed no ready dictionary. STC and its paint technology stayed unchanged. DirectWrite used system Tahoma at 13 px with grayscale antialiasing. wx used its normal DC settings.

From the repository root, use a different directory per launch. Run the same command for `wx` and `skia` with `Short` and `Ass`, for `Bands`, `Down` and `Type`. Add `-RepeatGridText` to hold the dialogue constant while keeping distinct row numbers and timestamps. Alternate the order within each of three pairs. Run `Pixels` and `VideoPixels` separately. For image comparisons also run `Down -Steps 42` and `Type -Steps 6` with `-VerifyGridSurface`. Add `-HideOverrides 0` or `-HideOverrides 2` in place of mode 1 for the supplemental timings. Unset `AEGISUB_TRACE_GRID_PAINT` for the light control.

```powershell
cmake --build build-dir --config RelWithDebInfo --target Aegisub subs-edit-stc-smoke test-aegisub --parallel 6
$env:AEGISUB_TRACE_GRID_PAINT = '1'
$path = 'build-dir/perf/g6-new/on-skia-Ass-Bands-1-1'
pwsh -NoProfile -File tools/gui-resize-probe.ps1 -Scenario Bands -Backend skia -TextCase Ass -HideOverrides 1 -Artifacts $path
python -B tools/summarize-grid-probe.py $path --samples -o "$path/summary.json"
Remove-Item Env:AEGISUB_TRACE_GRID_PAINT
```

The local evidence directory is `build-dir/perf/g6/`. The integrated checkout keeps the original run directories in `runs.zip`, including each fixture, `result.json`, `steps.json`, `profile/user/perf-sessions/*/trace.ndjson` and `summary.json`. `sequence.log` gives the order and `locks.log` records lock ownership. `dependencies.json` records CMake inputs, linker checks and hashes. The wx core, wx STC and libass DLL prefixes were `D092CA40`, `1EC446B6` and `ABC3A89E` across builds. `rollup.py` writes `frames.csv`, `startup.csv`, `metrics.csv`, `slow.csv` and `issues.json`. `decisions.py` writes `cache-budget.csv` and `pair-deltas.csv`. `rounds.md` lists each round and the pooled P50/P95. `metrics.csv` includes all stages, call counts and cache gauges, with separate sample counts per field. Percentiles use nearest ranks over original samples. Times below are milliseconds. The raw traces, BMPs, analysis scripts and experiment are local build artifacts. See `evidence.md` there for the build and replay commands.

The `detail-*` pilot used `2E8B6C14`. Its 2,160 inputs supported the decision to test native drawing. The first full suite caught a source-boundary regression when a helper hid the presentation column ID. The final build passes the ID directly and shares the start/end formatting implementation. The pilot is retained separately and excluded from the final estimates. In particular its first wx Ass full-window median was 176.10 ms.

### Where the time goes

Set `AEGISUB_TRACE_GRID_PAINT=1` before launching the process. The grid reads this setting once and checks the `log` category on each pass. The [collector](../src/grid_paint_trace.h) records totals and calls separately for each paint and width pass. With `--samples`, `pre_input_frames` keeps first paints and labels the `Bands` warm-up, while `width_passes` keeps the independent column measurements. The [summarizer](../tools/summarize-grid-probe.py) uses snapshots taken immediately before and after painting. This includes the first frame and excludes layout work between frames. For legacy counters it leaves the first delta and reset intervals unknown. A Skia or native host without a unique matching renderer event has no renderer metrics and increments `missing_renderer`. Older logs cannot distinguish a deferral from a presentation on that evidence alone.

Only `subtitle/grid/host_frame` records with `backend=wx`, `backend=skia` or `backend=native` count as presented frames in input windows and full repaint references. `backend=failed` and `backend=deferred` appear separately in `failed_attempts` and `deferred_attempts`. The sample lists keep each attempt’s `host_ms`. Group totals count attempts, and `failed_attempt_ms` and `deferred_attempt_ms` report their duration distributions. A window with only attempts that failed or deferred has a missing grid frame and no grid latency.

`host_ms` includes planning, painting, presentation and release of the paint DC. The wx submission interval includes destruction of the painter and buffered DC. The DirectWrite service interval includes key creation, lookup and LRU promotion, miss handling including insertions and evictions, and drawing the layouts. wx service includes centered extents and DrawText. We sum those disjoint stages **within each frame** before ranking. The remaining host time after all measured leaves is `unattributed_ms`. It includes projection, setup, tracing and unmeasured work. The enclosing `paint_ms`, old `geometry_raster_ms` residual and log-to-host gap are diagnostic only.

The main `on-*` runs used override mode 1 and alternated the timing switch within each backend. The [direct comparison](#direct-comparison-with-production) separately alternated the renderer order. The 2,160 detailed windows and 2,160 matching `light-*` controls each had one expected grid frame, with no missing renderer, fallback, row mismatch or column-width pass. Both counts and update rectangles matched across the three rounds. Full, contiguous and sparse covered 1,031,556, 69,936 and 69,936 pixels with 35, 3 and 4 projected text rows. The bands used the same coordinates as [the earlier run](#forced-redraws). Still Down repainted two rows, scrolling Down four and Type one. On Short each text row took four wx extents or ten DirectWrite lookups. Ass took three or eight. A full header added four or ten respectively.

| Case | Frames per backend | wx host | Hybrid host | wx service | Hybrid service | wx format / CPS P50 | Hybrid format / CPS P50 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Short Full | 60 | 8.14/10.30 | 3.20/4.00 | 6.91/8.96 | 1.95/2.46 | 0.0061 / 0.1087 | 0.0036 / 0.0879 |
| Short Contiguous | 60 | 1.31/2.38 | 0.67/0.92 | 0.74/1.35 | 0.21/0.34 | 0.0022 / 0.0301 | 0.0014 / 0.0250 |
| Short Sparse | 60 | 1.79/2.63 | 0.80/1.00 | 0.99/1.61 | 0.28/0.39 | 0.0026 / 0.0331 | 0.0017 / 0.0285 |
| Short Down still | 96 | 1.08/1.66 | 0.52/0.70 | 0.59/0.95 | 0.15/0.20 | 0.0019 / 0.0170 | 0.0012 / 0.0118 |
| Short Down scroll | 84 | 1.75/2.54 | 0.81/1.23 | 1.01/1.52 | 0.39/0.55 | 0.0025 / 0.0274 | 0.0016 / 0.0206 |
| Short Type | 180 | 0.81/1.26 | 0.61/0.86 | 0.39/0.58 | 0.26/0.37 | 0.0014 / 0.0149 | 0.0012 / 0.0136 |
| Ass Full | 60 | 105.58/117.70 | 8.81/11.61 | 103.53/115.67 | 7.31/9.68 | 0.1104 / 0.0065 | 0.0646 / 0.0022 |
| Ass Contiguous | 60 | 10.10/12.93 | 1.25/1.69 | 9.20/11.99 | 0.72/1.11 | 0.0101 / 0.0013 | 0.0070 / 0.0006 |
| Ass Sparse | 60 | 12.86/16.06 | 1.50/2.03 | 11.69/15.01 | 0.94/1.31 | 0.0127 / 0.0016 | 0.0087 / 0.0007 |
| Ass Down still | 96 | 6.83/8.60 | 0.86/1.15 | 6.13/7.81 | 0.47/0.66 | 0.0061 / 0.0009 | 0.0046 / 0.0005 |
| Ass Down scroll | 84 | 12.80/16.00 | 2.00/2.67 | 11.72/14.83 | 1.57/2.08 | 0.0119 / 0.0016 | 0.0080 / 0.0006 |
| Ass Type | 180 | 3.58/4.74 | 1.41/2.03 | 3.03/3.98 | 1.04/1.40 | 0.0032 / 0.0005 | 0.0031 / 0.0005 |

The full Ass wx frame spent a median 103.12 ms in drawing, 0.38 in measurement, 0.11 in buffer setup and 0.43 in submission. Hybrid medians were 7.23 for raster, 0.089 for lookup, 0.031 for clip setup, 0.191 for backgrounds, 0.065 for rules and 0.346 for presentation. No pixel copy preceded the dirty-region blits. The respective unassigned medians were 0.285 and 0.393. These are independent distributions. The slowest wx Ass edit in round 3, step 42, spent 10.50 of 11.31 ms on text service. The slowest hybrid Short edit in round 2, step 24, left 0.98 of 1.40 ms unattributed. Text work cannot explain that entire tail.

### First paint, reuse and the cache decision

Each detailed Bands process initially painted 29 rows at its original size. Each had three separate width passes with 7, 11 and 10 lookups or extents. Across the three fresh Bands processes per case, first-frame host P50/P95 was 16.36/19.10 on wx and 6.32/9.72 on hybrid Short, 97.17/106.81 and 28.38/28.96 on Ass. The sample is small and the initial viewport differs from the resized one. These are first grid paints after column sizing. Process startup and a completely empty layout cache would have different costs.

The six detailed hybrid Bands launches each had 114 misses on that first paint, 24 on resize and zero at the first full warm-up. The warm full frame had 360 hits on Short and 290 on Ass. Stationary Down had no misses, scrolling introduced four, and editing introduced one per character. On Ass, scrolling and typing spent median 0.766 and 0.777 ms on new layouts. Peak recorded occupancy was 262 entries and 279,532 estimated bytes in the main runs. The 512-entry and 8 MiB limits caused no eviction. The byte estimate excludes precise native layout internals.

**Defer both display caches.** An ideal cache retaining all previously painted rows could reuse 64 of 64 row values during stationary Down and 84 of 112 while scrolling in each distinct-text run. Each of the 60 typed prefixes changed the complete key. A row number alone would give incorrect hits. The dense input exceeded the 1,700 ms duration in UTF-8 bytes, so CPS rejected it before character counting even though the display stopped at 512 wxString units plus an ellipsis. Short exercises full counting. A CPS cache would also have to follow times, duration and counting settings. Warning colors still depend on the current row.

The switch comparison used off/on, on/off, off/on on the same executable. Count the median absolute change in paired host medians as observed switch sensitivity, including run noise. The range of the three off medians measures baseline variation. The table gives an optimistic body budget including **all** UTF-8 and wide conversions and truncation with formatting, even those for other columns. Actual savings would also pay for lookup, validation, copies, memory and invalidation.

| Down case | Body budget P50 | CPS P50 | Switch sensitivity | Off range |
|---|---:|---:|---:|---:|
| wx Short still | 0.0086 | 0.0170 | 0.0102 | 0.0393 |
| Hybrid Short still | 0.0068 | 0.0118 | 0.0270 | 0.0601 |
| wx Short scroll | 0.0151 | 0.0274 | 0.1046 | 0.2716 |
| Hybrid Short scroll | 0.0112 | 0.0206 | 0.0226 | 0.0147 |
| wx Ass still | 0.0281 | 0.0009 | 0.2627 | 0.1216 |
| Hybrid Ass still | 0.0202 | 0.0005 | 0.0190 | 0.0224 |
| wx Ass scroll | 0.0523 | 0.0016 | 0.1511 | 1.3947 |
| Hybrid Ass scroll | 0.0368 | 0.0006 | 0.0488 | 0.1746 |

Neither calculation cleared both thresholds during repeatable navigation. Even the entire Short scrolling CPS interval on the hybrid path falls below the paired change before accounting for the new row. The full Ass host shifted from 103.85/122.80 to 105.58/117.70 on wx and from 8.60/10.81 to 8.81/11.61 on hybrid. The controls quantify the additional timing and logging on the instrumented binary. The common instrumentation cost relative to the original executable remains unknown. We did not subtract a fixed overhead or implement a cache. Cache correctness, eviction and invalidation experiments therefore did not run.

### Override display and repeated dialogue

The supplemental `extra-*` runs used one process per case. Mode 0 shows overrides. Mode 2 hides them. Each cell is host P50/P95. The two modes used the same 2,000-row fixtures as mode 1, but a different part of each dense string survived truncation. These samples describe the workloads and do not establish a preference change.

| Backend | Input | Mode | Full | Contiguous | Sparse | Down still | Down scroll | Type |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| wx | Short | 0 | 8.02/10.41 | 1.29/1.67 | 1.67/2.03 | 1.03/1.46 | 1.65/2.91 | 0.78/1.11 |
| wx | Short | 2 | 7.92/8.97 | 1.30/1.65 | 1.71/2.21 | 1.02/1.41 | 1.70/1.96 | 0.83/1.00 |
| wx | Ass | 0 | 25.67/37.75 | 3.00/3.77 | 3.87/5.19 | 2.13/2.36 | 3.76/5.09 | 1.28/1.58 |
| wx | Ass | 2 | 70.73/75.93 | 6.78/7.54 | 8.64/11.17 | 4.43/4.90 | 8.21/9.91 | 2.53/3.08 |
| Hybrid | Short | 0 | 3.12/3.59 | 0.66/0.76 | 0.73/1.15 | 0.49/0.68 | 0.76/0.94 | 0.59/0.76 |
| Hybrid | Short | 2 | 3.15/4.12 | 0.63/0.80 | 0.73/0.98 | 0.51/0.64 | 0.75/0.96 | 0.59/0.73 |
| Hybrid | Ass | 0 | 7.99/8.63 | 1.08/1.24 | 1.34/1.70 | 0.79/1.04 | 1.37/1.78 | 0.81/1.11 |
| Hybrid | Ass | 2 | 8.90/11.40 | 1.12/1.48 | 1.39/1.83 | 0.79/1.14 | 1.55/1.95 | 1.01/1.30 |

The `repeat-*` group repeated row zero's text with the original times, one run per Bands or Down case. First-paint hybrid misses fell from 114 to 86, full warm-up misses stayed at zero and scrolling misses fell from four to three. The dense scrolling layout median was 0.031 ms. The remaining labels still change. These are separate process samples. Repeated Short and Ass scrolling host P50/P95 was 1.58/2.00 and 12.34/13.15 on wx, 0.67/0.92 and 1.19/1.60 on hybrid. All 240 repeated Down inputs had a handler and a grid frame but no matching editor paint. [SetTextTo](../src/subs_edit_ctrl_stc.cpp#L1380) can return on identical styled text. There is no measured time to both controls in that group.

### Windows bitmap experiment

The dense stationary gap in the first two pilot rounds was 6.47 and 5.56 ms. The corresponding gaps in per-frame text service were 5.97 and 5.26 ms. Scrolling and typing also put most of the gap in text work. This justified testing whether DirectWrite could keep the local repaint advantage without Skia. It did not identify Skia itself as the source of the advantage.

The build-only experiment in the evidence directory removed SkSurface and SkRegion parameters from the Windows text interface. Only the Skia adapter installed a surface mutation callback. Both variants used the same bitmap allocation, font selection, system DirectWrite, layout LRU, raster policy, native DC clip, single paint callback and dirty BitBlt path. The native adapter filled opaque, axis-aligned rectangles in the shared 32-bit DIB after intersection with the dirty rectangles. At this viewport the 1,457 × 708 pixels alone need 4,126,224 bytes. The experiment added no second frame buffer. A supported implementation would also need to handle translucent geometry, mirrored coordinates and more device configurations.

| Executable | CMake settings and runtime |
|---|---|
| `6F2C85C6` | Production wx and optional hybrid controls. Drawing, audio and grid Skia enabled at build time. |
| `1EC57F44` | Experimental Skia adapter with the same features. The installed GL-enabled package prevented a grid-only build at CMake configuration. Skia audio was disabled at runtime throughout. |
| `B5FAD06A` | wx and native prototype in `build-g6`. Drawing, audio, subtitle-grid and software-video Skia options all off. A private CMake overlay reused the existing grid slot guard and supplied its Windows implementation. |

The first two executables linked `skia.dll.lib` and imported `skia.dll`. The third had neither dependency in its linker command or PE imports. Process module snapshots also showed no Skia load in the third executable. The DirectWrite DLL was the system provider. No production selection switch, cache, experimental renderer or build requirement was added. The Skia comparison spans different compile-time features, so the same-executable wx versus native comparison gives the cleaner estimate of switching renderers.

#### Shared text adapter and native rectangles

Each of three rounds used six fresh processes per backend with detailed timing. Run wx from the no-Skia build, the adapted hybrid and the native prototype in that order, reverse it for the second round and restore it for the third. The 3,240 input windows each had one expected grid frame. The two DirectWrite variants also matched on every lookup, hit, miss, eviction, cache occupancy, dirty rectangle count, area and copied byte count. The following table gives pooled P50/P95 for the grid host and for time from the input to the later of the two first paints. Bands has no editor input.

| Case | wx host | Adapted host | Native host | wx both | Adapted both | Native both |
|---|---:|---:|---:|---:|---:|---:|
| Short Full | 8.26/19.62 | 3.16/4.51 | 3.17/4.06 | — | — | — |
| Short Contiguous | 1.38/2.25 | 0.69/1.00 | 0.63/0.89 | — | — | — |
| Short Sparse | 1.68/3.17 | 0.79/1.19 | 0.73/1.02 | — | — | — |
| Short Down still | 1.06/1.41 | 0.54/0.91 | 0.47/0.63 | 2.96/4.00 | 2.54/5.87 | 2.35/6.27 |
| Short Down scroll | 2.00/3.90 | 0.81/1.18 | 0.72/0.96 | 4.55/9.43 | 3.16/6.13 | 2.96/4.19 |
| Short Type | 0.82/2.00 | 0.62/0.88 | 0.56/0.76 | 3.41/7.08 | 3.32/7.59 | 3.00/4.35 |
| Ass Full | 107.47/137.66 | 8.77/11.79 | 8.67/12.42 | — | — | — |
| Ass Contiguous | 9.82/15.28 | 1.20/1.54 | 1.15/1.52 | — | — | — |
| Ass Sparse | 13.85/24.70 | 1.40/2.16 | 1.39/1.92 | — | — | — |
| Ass Down still | 6.56/8.85 | 0.86/1.47 | 0.81/1.20 | 16.71/25.68 | 6.68/9.96 | 6.48/12.70 |
| Ass Down scroll | 12.18/16.51 | 2.04/2.89 | 2.00/2.91 | 23.17/30.79 | 8.17/14.10 | 7.99/13.62 |
| Ass Type | 3.51/4.86 | 1.38/1.80 | 1.38/1.81 | 13.18/20.84 | 7.46/10.19 | 7.41/9.94 |

For each endpoint and percentile, use the range of the baseline’s three round values as the noise estimate. Count an improvement or regression only if the pooled change and at least two paired changes exceed that range in the same direction. This is a screening rule for these runs. It supplies no statistical equivalence bound.

Compared with wx in the same binary, native improved host P50 in 12 of 12 cases and P95 in seven. Compared with the adapted hybrid, only Short scrolling and Short typing cleared the P50 threshold, by 0.086 and 0.057 ms against ranges of 0.051 and 0.051 ms. Only Short sparse cleared it at P95. None cleared both. No time to both controls cleared either threshold against the adapted hybrid.

Short stationary Down had a **regression signal** against wx from the same binary. P95 to both paints rose from 3.64, 4.21 and 4.70 to 6.27, 5.08 and 6.73 ms. The pooled increase was 2.27 ms against a 1.06 ms baseline range. In all 96 native samples the editor finished last. The slowest input took 11.32 ms, including a 0.58 ms grid frame and a 5.52 ms wait between the grid and editor paints. See `stationary-tail.csv` for the individual steps and durations.

An independent three-round repeat of the same Short Down triples gave pooled P95 of 14.13 ms for wx, 5.74 for adapted hybrid and 3.50 for native. Five wx inputs in that repeat had grid frames of 6.01–10.87 ms. The earlier signal did not repeat. Its cause remains unknown. Keep the repeat separate from the first batch.

#### Direct comparison with production

A separate series replaced the two controls with the production executable running wx or the existing hybrid. The native executable stayed the same. The mutex admitted the first two batches in the same order. A fourth batch completed three consecutive alternating rounds. The table follows execution order. The alternating column pools the last three rounds (3, 2, 4) and the final column pools all four. Each row reports grid host P50/P95. Per round there were 20 frames per band shape, 32 stationary steps, 28 scrolling steps and 60 edits per case and backend.

<details>
<summary>Grid frame times by run and across the original samples</summary>

| Case | Renderer | Run 1 | Run 3 | Run 2, reverse | Run 4 | Alternating | All four |
|---|---|---:|---:|---:|---:|---:|---:|
| Short Full | wx | 8.64/12.73 | 9.49/13.48 | 8.65/10.72 | 8.21/10.90 | 8.70/12.91 | 8.70/12.91 |
| Short Full | Hybrid | 3.26/4.40 | 3.44/4.33 | 3.35/4.85 | 3.23/4.07 | 3.35/4.55 | 3.32/4.41 |
| Short Full | Native | 3.47/4.06 | 3.38/4.35 | 3.14/3.86 | 3.16/4.00 | 3.22/4.18 | 3.23/4.18 |
| Short Contiguous | wx | 1.37/1.67 | 1.38/2.61 | 1.31/1.78 | 1.28/1.69 | 1.35/1.98 | 1.36/1.98 |
| Short Contiguous | Hybrid | 0.73/0.91 | 0.63/0.82 | 0.69/1.00 | 0.66/0.81 | 0.66/0.91 | 0.69/0.91 |
| Short Contiguous | Native | 0.66/0.86 | 0.63/0.80 | 0.66/0.90 | 0.71/0.98 | 0.67/0.95 | 0.67/0.90 |
| Short Sparse | wx | 1.66/2.17 | 1.71/2.09 | 1.80/2.43 | 1.69/2.05 | 1.73/2.35 | 1.73/2.35 |
| Short Sparse | Hybrid | 0.75/0.91 | 0.80/0.89 | 0.74/1.02 | 0.73/0.93 | 0.77/0.98 | 0.76/0.98 |
| Short Sparse | Native | 0.74/0.94 | 0.74/1.16 | 0.75/0.99 | 0.77/1.26 | 0.76/1.16 | 0.75/1.03 |
| Short Down still | wx | 1.08/1.39 | 1.14/1.83 | 1.09/1.66 | 1.77/2.21 | 1.25/2.15 | 1.18/2.13 |
| Short Down still | Hybrid | 0.51/0.66 | 0.52/0.65 | 0.51/0.67 | 0.50/0.60 | 0.51/0.67 | 0.51/0.66 |
| Short Down still | Native | 0.50/0.65 | 0.48/0.65 | 0.49/0.66 | 0.47/0.71 | 0.48/0.67 | 0.49/0.66 |
| Short Down scroll | wx | 1.72/2.79 | 1.79/2.54 | 1.72/2.06 | 2.02/4.37 | 1.75/3.82 | 1.75/3.82 |
| Short Down scroll | Hybrid | 0.79/0.98 | 0.82/1.00 | 0.76/0.98 | 0.74/1.07 | 0.76/1.00 | 0.77/1.00 |
| Short Down scroll | Native | 0.74/1.30 | 0.77/1.04 | 0.75/0.97 | 0.78/1.01 | 0.76/1.01 | 0.75/1.04 |
| Short Type | wx | 0.86/1.25 | 0.78/0.97 | 0.82/1.22 | 0.77/1.01 | 0.79/1.10 | 0.81/1.13 |
| Short Type | Hybrid | 0.63/0.79 | 0.61/0.79 | 0.61/0.80 | 0.59/0.80 | 0.61/0.80 | 0.61/0.80 |
| Short Type | Native | 0.57/0.80 | 0.56/0.83 | 0.57/0.75 | 0.55/0.72 | 0.56/0.75 | 0.56/0.77 |
| Ass Full | wx | 106.84/118.11 | 115.84/134.43 | 111.50/118.53 | 106.89/123.60 | 111.38/133.01 | 110.37/126.70 |
| Ass Full | Hybrid | 8.72/9.74 | 9.86/13.52 | 9.25/10.32 | 9.32/10.93 | 9.40/12.03 | 9.19/11.78 |
| Ass Full | Native | 9.01/11.60 | 9.51/11.53 | 9.20/9.96 | 8.83/10.87 | 9.28/11.53 | 9.20/11.60 |
| Ass Contiguous | wx | 10.85/13.10 | 12.18/13.16 | 10.61/12.68 | 10.15/12.73 | 10.64/12.99 | 10.66/13.10 |
| Ass Contiguous | Hybrid | 1.14/1.44 | 1.34/1.68 | 1.34/1.56 | 1.24/1.52 | 1.32/1.64 | 1.25/1.64 |
| Ass Contiguous | Native | 1.13/1.63 | 1.19/1.83 | 1.21/1.49 | 1.27/1.63 | 1.25/1.69 | 1.24/1.67 |
| Ass Sparse | wx | 16.35/17.37 | 12.58/16.36 | 13.49/15.41 | 14.32/17.08 | 13.65/16.99 | 14.41/17.36 |
| Ass Sparse | Hybrid | 1.53/1.88 | 1.63/1.93 | 1.46/1.87 | 1.42/2.04 | 1.50/2.04 | 1.53/2.03 |
| Ass Sparse | Native | 1.43/1.88 | 1.40/1.80 | 1.40/1.74 | 1.45/1.88 | 1.45/1.88 | 1.44/1.88 |
| Ass Down still | wx | 6.72/9.47 | 6.38/7.17 | 6.45/8.25 | 6.48/9.53 | 6.44/7.99 | 6.51/8.86 |
| Ass Down still | Hybrid | 0.87/1.20 | 0.86/1.06 | 0.83/1.09 | 0.83/1.44 | 0.85/1.11 | 0.85/1.14 |
| Ass Down still | Native | 0.81/1.14 | 0.79/1.06 | 0.79/1.12 | 0.79/1.13 | 0.79/1.12 | 0.80/1.13 |
| Ass Down scroll | wx | 12.14/16.00 | 13.16/15.61 | 12.70/15.08 | 13.75/20.62 | 13.16/17.76 | 12.85/17.20 |
| Ass Down scroll | Hybrid | 2.08/2.80 | 2.12/2.60 | 2.13/2.71 | 2.07/2.77 | 2.13/2.74 | 2.10/2.74 |
| Ass Down scroll | Native | 2.16/2.81 | 2.11/3.01 | 2.04/2.44 | 2.01/2.85 | 2.06/2.82 | 2.09/2.82 |
| Ass Type | wx | 4.04/5.20 | 3.59/4.06 | 3.56/4.54 | 5.06/14.40 | 3.69/10.75 | 3.77/9.39 |
| Ass Type | Hybrid | 1.47/2.04 | 1.45/1.84 | 1.41/1.89 | 1.44/1.86 | 1.44/1.88 | 1.44/1.93 |
| Ass Type | Native | 1.43/2.19 | 1.40/1.85 | 1.78/2.43 | 1.34/2.21 | 1.44/2.30 | 1.44/2.30 |

</details>

Against the production hybrid, only Short typing cleared both host percentiles in the alternating series. No interaction cleared the improvement threshold at either percentile for time to both first paints. P95 regressions crossed the screening threshold for Short sparse grid frames (0.98 to 1.16 ms), Ass typing grid frames (1.88 to 2.30 ms) and time to both paints on stationary Short Down (3.08 to 3.84 ms). The corresponding baseline ranges were 0.13, 0.04 and 0.48 ms. The stationary Down result here compares with the production hybrid. The earlier repeat compared with wx from the native build.

Including all four rounds and requiring a majority of three, no P95 change against the production hybrid cleared the threshold in either direction. The Ass typing grid P95 still rose from 1.93 to 2.30 ms. In dense scrolling the four-round host P50/P95 was 12.85/17.20 on wx, 2.10/2.74 on hybrid and 2.09/2.82 on native. Time to both paints was 23.34/31.93, 8.46/11.67 and 8.38/10.44 respectively. See `breakdown.md` and `pair-deltas.csv` for both series. This sensitivity to the run set and the visual failure below rule out recommending a new renderer.

Across all batches, 275 timed launches supplied 16,500 inputs with exactly one matching grid frame each. The replay of 314 traces covered those inputs plus 407 separate image windows. It reproduced all saved summaries, including the failures. The public parser read 256 traces and the experimental parser read 58 native traces. The `direct-*`, `trial-*` and `confirm-*` batches used a copy of the probe with LF in the first 11 ASS header lines. This changed the raw hashes (Short `1271D51E52` to `2484721CAF`, Ass `16537BF1F6` to `DCC06C2A0C`). All arms within each comparison used byte-identical inputs. The audit checked the original hashes and reproduced precisely those header differences against independently generated fixtures. Every dialogue byte matched.

### Pixel checks, failure paths and limits

- The two production paths, wx without Skia, adapted hybrid and native each produced 19 Pixels, three VideoPixels, 42 Down and six Ass Type checks. Every stored RGB pair matched its forced full repaint. **Only 68 of 70 pairs per configuration had a matching backend on both paints.** Video seeks delivered frames 18 and 4. All image runs were separate from the timings.
- In all five Pixels runs the drag preview had two paints. The trace shows a preview and commit for row 6 within the same action. Reverse and release had no new grid paint. The batches failed validation. The first capture diagnostic called `GetGUIThreadInfo` from the wrong desktop and failed. On the private desktop, wx, hybrid and native all had capture after press and lost it by the end of the first move. A new reverse gesture reached row 3. These runs could not verify a continuous reverse drag and release. See `pixels-audit.json` and `drag-*` for the original failures and the [integration checks](#g6-integration-checks) for the fix.
- In `script-rows.png` the repeated column rules were at x = 0, 27, 111, 184, 217 and 267 for wx and 0, 27, 112, 185, 218 and 270 for DirectWrite. All five rendered mixed Latin, Chinese, Arabic, Hebrew, kana and Korean text. The truncated row with 512 units before its tail matched a literal ellipsis control. Precomposed and combining accents matched within each backend. These images check visible fallback and RTL text. They do not identify every fallback face or test a mirrored UI. The three DirectWrite paths recorded grayscale in the main runs and ClearType in the separate requested cases. Each ClearType run had three matching full references.
- Cross-build initial and post-action images in `cross.csv` matched 78/78 for wx and 82/82 for hybrid versus its adapter. Adapter versus native matched 79/82. All three differences were in the first mixed-script native run. wx and hybrid differed in 78/78 images, including the column positions above. A common cross-engine RGB tolerance would hide geometry changes.
- **One native comparison failed.** In `scripts-native-Short-Down-1-1/001-down` the forced full repaint changed 81 grayscale pixels across 17 rows, all outside the 41 px damage band. The largest channel change was 22. Every changed coordinate in the local image still matched the preceding full repaint. The next full repaint changed glyph edges, including Å and RTL text, with no layout miss or eviction in either frame. The initial image and first forced full repaint already differed by 90 pixels from the hybrid reference. Two further independent mixed-script runs per DirectWrite variant and six full-versus-full checks per variant had no self-differences. The cause is unresolved. The original failure, `drift.json`, `mixed-script-repeats.csv` and `unicode-delta.png` remain in the evidence directory. No tolerance was applied.
- Three native processes each resized 12 times and exited normally. GDI object counts settled at 195. Handle counts within each process stayed at 489, 495 and 489 respectively. At the larger size private bytes changed by at most 65,536 between the first and last visits. This bounded check does not establish leak freedom. Only one 120 DPI monitor was visible on the private desktop. A real transition between different DPI values remains untested.
- Separate fault injections interrupted a centered text measurement during painting and presentation before the first blit. In each process the first host frame reported failure, no native frame was presented, exactly one wx full repaint was queued and the next frame covered all 29 initial rows. All later host frames used wx. Three subsequent surface checks per fault matched. These tests cover pre-blit failure. A failure partway through multiple blits and failure while creating a column-width painter were not injected. See `lifecycle.json`.

### Experiment build and verification scope

With the production Skia options, `test-aegisub` passed 3,109 tests with 37 skips. With all four switches off it passed 2,994 with 47 skips. Both included the presentation, layout, renderer and Windows raster policy contracts. The overlay affected only the two experimental GUI builds. It defined the grid slot guard even with the four CMake switches off. The tests used the ordinary targets in each configuration. Both wx and native ran in that no-Skia executable. No other platform was run. The 19 Python smoke tests passed, including first-paint deltas, resets, missing renderer or host events, and wx fallback. The three added tests failed on their respective earlier parsers. Changed-line formatting and the new header passed clang-format. The separate clang-tidy database needed a forced include of `agi_pre.h` after two setup failures. All six changed translation units then passed analysis with five readability findings on changed lines and no new modernize or performance findings.

### G6 integration checks

The Windows x64 RelWithDebInfo builds below combine the measurements with G5, direct frame logging and the drag fix at `3e391a6a2`. Both used the production renderer choices. The final integration runs are under `build-dir/perf/g56/` with the `verified-` prefix. Keep these checks separate from the timed experiments above.

| Build directory | Executable SHA-256 prefix | Skia options | Runtime grid | Full suite passed / skipped |
|---|---|---|---|---:|
| `build-dir` | `3259EA76FAA7` | Drawing, audio and grid enabled, software video off | wx and hybrid | 3,113 / 37 |
| `build-noskia-g56` | `934DD4E575CF` | All four off | wx | 2,998 / 47 |

The second build had no Skia library in its link command, PE dependencies or loaded modules. Build the separate `subs-edit-stc-smoke` target before CTest on a fresh tree. Both builds passed all 35 focused checks including that smoke test. The 24 Python checks passed. The six C++ translation units had no clang-tidy findings on changed lines. The new header and changed lines passed clang-format.

- Each of the three build and renderer combinations ran Metadata, Pixels, VideoPixels, Down, Type, distinct and repeated Ass Bands, and a light Down control. Across 648 windows the traces contained 651 grid paints. Each first drag preview painted twice. The 162 navigation and typing windows each had one matching editor paint. All 270 surface pairs had confirmed backends and zero different pixels. The 243 detailed width records kept measurement calls separate from text paint. Hybrid first, resize and warm full misses were 114, 24 and 0 for distinct Ass and 86, 18 and 0 for repeated Ass. See `verified-audit.log`.
- The [drag fix](../src/base_grid.cpp#L944) keeps mouse capture through a synthetic leave event. On the earlier build the first move logged both `preview:6` and `commit:6`. The integrated traces showed `preview:6`, `preview:3` and `commit:3` in separate steps. Both production backends also passed an independent capture-loss check. The historical prototype traces still lack the reverse and release paints.
- All 15 additional mixed-script pairs matched full repaints. The 35 initial, local and full captures also matched their respective earlier production images exactly, including the requested ClearType and grayscale cases. See `verified-mixed-comparison.log`. The prototype's 81-pixel discrepancy remains unexplained. Windows reported one active 2,560 × 1,440 display at 120 DPI in `verified-displays.log`. The G5 synthetic DPI event cannot establish rendering across a physical monitor change, so the image and DPI check remains open.
- A translucent standard foreground (`&H80D03010`) triggered a single DirectWrite failure on startup in both Down and Metadata. The next wx paint covered the initial target. All 26 actions matched full repaints, widths matched on metadata edits and the saved alpha survived. Using the same color only for overlapping lines triggered failure during the second Down key. The failed attempt ended at 1.80 ms. The first completed grid paint was the full wx repaint at 12.01 ms, followed by the editor at 13.54 ms. All six comparisons matched. See `verified-alpha-*` and `verified-interaction-Down`.
- The final parser reproduced the saved fields for 90 G5 traces and 256 G6 traces. The experiment's parser reproduced the remaining 58 native traces. The five historical drag validation failures remain visible in the replay. See `verified-parser-replay.json`.
