# Style measurement timings

## Selected lines with integer sizing under build load (2026-12-29)

Windows x64 RelWithDebInfo, wxWidgets 3.3.1, Boost 1.90, ICU 78.2 and libass 0.17.5. The starting revision was `5358fd901`. Each cell below is a single pair of observations in milliseconds, first preview then repeat. Each mode used a fresh private-desktop process. Concurrent builds were active throughout. Mean sampled system CPU usage was about 93% during diagnosis and 95% in the final run. These observations establish where time went. No idle series, percentiles or controlled speedup estimate are available.

| Preview to visible Apply | Attributes only | With visual size |
| --- | ---: | ---: |
| Original build | 69.2 / 80.9 | 7569.8 / 3576.2 |
| Original with temporary stage timers | 63.5 / 67.1 | 5563.9 / 2738.4 |
| DirectWrite name filtering | 90.7 / 89.6 | 99.9 / 54.9 |

Use a 640 × 360 dummy video and matching PlayRes. Set the Default style to Arial 40 with outline 2 and shadow 0. Enable ScaledBorderAndShadow. All three lines run from 0 to 2 seconds.

```ass
{\bord5}Reference
{\pos(100,100)\fs24}One
{\pos(100,200)\fs26}Two
```

Activate the reference, select all and open **Match Styles → Selected lines...**. Replace both automatic samples with `H|M|E` and keep the default options, disabling only **Visual size** for the attribute run. Time Preview dispatch to visible Apply in the confirmation dialog with 5 ms polling. Apply, close the panel, save, undo once, save again and repeat. Both targets kept their positions and acquired outline 5. Attribute matching preserved sizes 24 and 26. Visual matching produced integer size 40 on both lines, with reference and fitted heights of 27 px. Undo restored both original lines.

Temporary steady-clock timers in the original visual run recorded the following wall times. Font enumeration, face creation and file paths are included in the catalog total. Other rows sum work across both targets.

| Stage | First (ms) | Repeat (ms) |
| --- | ---: | ---: |
| DirectWrite catalog | 5425.35 | 2609.02 |
| Font retrieval and simulation checks | 1894.63 | 656.80 |
| Physical face creation | 2747.60 | 1400.36 |
| File path resolution | 596.89 | 413.62 |
| Sample font checks | 1.34 | 0.60 |
| Initial reference and target measurements | 6.33 | 5.96 |
| Integer candidate search including renders | 3.22 | 3.16 |
| Winner remeasurement | 0.17 | 0.17 |
| Serialized edit verification | 0.68 | 0.56 |

Filtering individual fonts alone still took 2036.2 / 1155.4 ms for visual previews under load. The final version checks localized family, full and PostScript names in the DirectWrite family index before retrieving individual fonts. The matcher still ranks all eligible variants. Missing or substituted glyphs trigger a full catalog check for fallback diagnostics, so those cases can still be slow.

## Historical measurements of the selected-line dialog

These timings predate the shared-style panel and integer size search. They describe the earlier modal workflow.

Windows x64 RelWithDebInfo, libass 0.17.5, 2026-12-26. Each of 20 fresh application processes ran the same sequence twice on a private desktop. Open a 640 × 360 dummy video and an ASS script at the same resolution. Use Arial 40, a reference with outline 5 and two positioned targets at sizes 24 and 26. Select all three lines and use the default Match Styles options and `H|M|E` samples. Save, undo once and save again. All 40 runs saved both targets at size 39.9 with outline 5, and restored the original sizes after undo.

| Observed interval | First P50/P95 (ms) | Repeat P50/P95 (ms) |
| --- | ---: | ---: |
| Preview click to visible Apply button | 3450.4/3688.7 | 3342.3/3648.5 |
| Apply dispatch return to modified window title | 9.2/14.2 | 14.3/16.3 |

These are nearest-rank wall times with 5 ms polling and automation overhead. The driver observed controls and the modified title, without timing the last paint. A preliminary driver timed out reading child-window text in process three. The complete run used window captions and button-only queries. Build and analysis work overlapped the run. Treat these numbers as a local baseline.
