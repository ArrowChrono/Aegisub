# Style measurement timings

## Historical measurements of the selected-line dialog

These timings predate the shared-style panel and integer size search. They describe the earlier modal workflow.

Windows x64 RelWithDebInfo, libass 0.17.5, 2026-12-26. Each of 20 fresh application processes ran the same sequence twice on a private desktop. Open a 640 × 360 dummy video and an ASS script at the same resolution. Use Arial 40, a reference with outline 5 and two positioned targets at sizes 24 and 26. Select all three lines and use the default Match Styles options and `H|M|E` samples. Save, undo once and save again. All 40 runs saved both targets at size 39.9 with outline 5, and restored the original sizes after undo.

| Observed interval | First P50/P95 (ms) | Repeat P50/P95 (ms) |
| --- | ---: | ---: |
| Preview click to visible Apply button | 3450.4/3688.7 | 3342.3/3648.5 |
| Apply dispatch return to modified window title | 9.2/14.2 | 14.3/16.3 |

These are nearest-rank wall times with 5 ms polling and automation overhead. The driver observed controls and the modified title, without timing the last paint. A preliminary driver timed out reading child-window text in process three. The complete run used window captions and button-only queries. Build and analysis work overlapped the run. Treat these numbers as a local baseline.
