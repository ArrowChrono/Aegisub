# Frame and time conversion performance

## Reproduce the measurement

Build from the repository root with tests enabled. The benchmark links the production core and is excluded from the default build. Use the same benchmark source, toolchain, optimization flags and machine for both binaries.

```powershell
cmake --build --preset relwithdebinfo-x64 --target vfr-benchmark
build-dir/RelWithDebInfo/vfr-benchmark.exe > build-dir/conversions.csv
```

The reference uses the conversion implementation in `cbe57645d`. Save a reference executable before changing the formulas. To compare after a driver change, compile the original `libaegisub/common/vfr.cpp` with the library's compile options and link that object ahead of the static libraries with the same benchmark object. The retained driver exercises the reference implementation only in its defined range. The review patches add `--wide` for the guarded candidates. Those inputs include `INT_MIN`, `INT_MAX` and rates with 64-bit factors. They would overflow the reference arithmetic.

Each case warms up once, checks every sample against the warm-up checksum, and reports the median and all nine samples in nanoseconds per operation. With `--step` the process prints the CSV header and reads one newline before each case. Start both executables and read both headers. For each of the 115 cases, send a newline to the reference, read one CSV row, then do the same for the candidate. Repeat with fresh processes for seven rounds. Require identical case names and checksums across all runs. Keep the raw CSV files, including slow samples. No process startup or pipe I/O is timed.

The fixed seed is `0x51de`. Each direction and each of EXACT, START and END uses 16,384 sequential or pseudorandom inputs per batch. CFR covers 23.976, 24, 25, 60, 120, 24000/1001 and 30000/1001 fps. VFR covers 24 and 100,000 timestamps with duplicates, plus a separate mixed case for negatives, duplicates and extrapolation. The Timing case calls `PrepareTimingProcessor` on 10,000 rows with only keyframe snapping enabled. Its unit is one complete batch, including output allocation and a checksum of all edited times.

## Windows x64 acceptance, 2026-12-14

**The shared arithmetic is deferred.** No candidate passed both the CFR and in-table gates. The production conversions are unchanged from `cbe57645d`. Ordinary calls can still overflow an intermediate even when the answer fits. For example, the optimized reference returned 1,653,141 for `Framerate(25.).FrameAtTime(INT_MAX)`. The expected value is 53,687,091. The observed result of undefined behavior is diagnostic evidence only.

The machine used a Ryzen 7 9700X and MSVC 19.52.37032, RelWithDebInfo (`/O2 /Ob1 /DNDEBUG`). Each comparison pins both executables to one logical CPU. For each case take the median of the seven per-run medians. Divide the candidate median by the reference median to compute the change. Estimate noise as the median absolute deviation (MAD) of the seven reference values divided by their median. Compare builds within a run set because machine load varied between sets.

The budget is at most 5% slower for **each** of the 84 regular CFR cases and for the 10,000-line batch. Noise above the budget leaves a close result inconclusive. The 24 in-table cases must show no persistent slowdown beyond reference noise. The six mixed edge cases are separate. Every paired run agreed on all 115 checksums. The table shows the worst CFR case, the worst table case and its reference MAD, and the complete Timing batch. Positive changes are slower.

| Candidate and result folder suffix | Worst CFR | Worst in-table lookup | Reference MAD for that lookup | Timing, reference → candidate (ms) |
| --- | ---: | ---: | ---: | ---: |
| Forward search (`delivery`) | −6.51% | +17.79% | 0.53% | 3.540 → 3.037 |
| Forward search excluding frame zero (`upper`) | +4.15% | +28.30% | 0.84% | 4.090 → 3.562 |
| Reverse search (`directreverse`) | +4.85% | +23.12% | 3.47% | 4.664 → 4.082 |
| Fixed final search steps (`shorttail`) | +59.48% | +14.96% | 1.01% | 6.077 → 5.538 |

All four worst in-table results were sequential lookups in the 24-entry table. EXACT rose from 2.324 to 2.737 ns in the first comparison and from 2.325 to 2.983 ns in the second. END rose from 2.376 to 2.925 ns in the reverse search. The fixed final steps improved many random lookups, but sequential 24 fps CFR EXACT rose from 2.428 to 3.871 ns with reference MAD 3.70%. Its mixed edge frame END case also rose 65.93%. The earlier fixed-window trial (`idle`) had a 10.20% reference MAD on Timing and up to 21.23% on CFR. Its worst table change of +91.51% is too noisy to use as an estimate of the typical cost.

The initial fixed 128-bit trial took about 25 to 38 times the original CFR latency. The other candidates used a guarded signed 64-bit calculation and recomputed from the original input in 256 bits on unsafe products or offsets. Their checked calls used 256 bits throughout. In `upper`, the twelve candidate-only wide cases took 67 to 174 ns per operation. The earlier table-first version (`idle`) passed 63 VFR tests under clang-cl integer overflow, division and shift traps, and 13,362 comparisons with an arbitrary-precision reference using seed `0x51de`. These results apply to that experimental build. Other compilers and platforms have no performance verdict.

The local run stores each set under `build-dir/artifacts/vfr-<suffix>/`. `comparison.csv` contains individual medians, both MADs, paired deltas and checksums. The `vfr-review/measurements.zip` artifact also contains the raw samples, comparison scripts and four alternative patches against the retained version. Each patch includes its ordinary overflow regression tests and wide-input driver. Use one patch at a time in a separate review checkout.

## Editing boundaries

ASS and SSA writers and the visibility checks use `LegacyRounding`. They never reach `candidate_preserves_frame`. The shared projection used in audio editing has no error channel. It keeps ordinary lookup and the existing centisecond fallback. Video and scene snap commands check both frame times before projecting or changing any selected line. Shift Times and Timing Processor already preflight checked conversions. The native scene regression verifies the warning, clean document and identical saved ASS after rejection.

## Related timing checks

A synthetic probe selected 10 of 100,000 rows. Walking the linked list and checking membership took 8.95 to 9.67 ms in the initial five trials. In the final five trials it took 0.57 to 8.57 ms. Sorting the selected pointers by row and then stably by start took 0.13 to 0.23 microseconds in those same final trials. These measurements isolate ordering work. The GUI uses the existing document-ordered selection and a stable sort on centisecond start. Full selection uses the same event traversal as processing the whole document.

The audio probe exercises the production update and range methods with a test project, pen and notification sink. With the retained library and 100,000 keys at 25 fps, four checked refreshes took 15.33 to 19.79 ms each. The unchecked loop took 0.84 to 1.07 ms. The checked measurement includes replacement allocation and a sortedness assertion in the notification sink. It measures refresh work on keyframe, timecode or option changes. It excludes painting. At frame zero an extremely slow assumed rate can underflow even if the first override timestamps are representable. Skip that marker and continue. At a positive overflow, later ordered starts are also out of range.
