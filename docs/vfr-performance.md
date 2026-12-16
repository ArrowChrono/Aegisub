# Frame and time conversion performance

## Reproduce the measurement

Build from the repository root with tests enabled. The benchmark links the production core and is excluded from the default build. Use the same benchmark source, toolchain, optimization flags and machine for both binaries.

```powershell
cmake --build --preset relwithdebinfo-x64 --target vfr-benchmark
build-dir/RelWithDebInfo/vfr-benchmark.exe > build-dir/conversions.csv
```

The reference uses the conversion implementation in `cbe57645d`. Save a reference executable before changing the formulas. To compare after a driver change, compile the original `libaegisub/common/vfr.cpp` with the library's compile options and link that object ahead of the static libraries with the same benchmark object. Run the reference only with no arguments or `--step`. Only run `--wide` on a guarded implementation. Those inputs include `INT_MIN`, `INT_MAX` and rates with 64-bit factors. They would overflow the reference arithmetic.

Each case warms up once, checks every sample against the warm-up checksum, and reports the median and all nine samples in nanoseconds per operation. With `--step` the process prints the CSV header and reads one newline before each case. Start both executables and read both headers. For each of the 115 cases, send a newline to the reference, read one CSV row, then do the same for the candidate. Repeat with fresh processes for seven rounds. Require identical case names and checksums across all runs. Keep the raw CSV files, including slow samples. No process startup or pipe I/O is timed.

The fixed seed is `0x51de`. Each direction and each of EXACT, START and END uses 16,384 sequential or pseudorandom inputs per batch. CFR covers 23.976, 24, 25, 60, 120, 24000/1001 and 30000/1001 fps. VFR covers 24 and 100,000 timestamps with duplicates, plus a separate mixed case for negatives, duplicates and extrapolation. The Timing case calls `PrepareTimingProcessor` on 10,000 rows with only keyframe snapping enabled. Its unit is one complete batch, including output allocation and a checksum of all edited times.

## Arithmetic and search bounds

Both interfaces use the same signed integer formulas. Checked calls select 64-bit arithmetic within the general bounds below and otherwise start with the original 64-bit input widened to 256 bits. Only the final frame or timestamp is checked against the signed 32-bit range, so a midpoint can succeed even when one adjacent timestamp is out of range. Ordinary calls also use direct table and zero-phase shortcuts and retain the low 32 bits of the final result on overflow. At 25 fps the correct frame for `INT_MAX` ms is 53,687,091. The optimized reference returned 1,653,141 after an overflowing intermediate. That observation is diagnostic evidence only.

- Frame lookup uses the last timestamp at or before the adjusted time. Each comparison retains a window containing that index, with overlapping halves for odd lengths. Two blocks of 16 cover the final window of 16 to 32 entries. Four fixed offsets then select the last matching entry. Shorter tables use the standard upper bound. No rate product is needed in the table.
- For native extrapolation the absolute input is below $2^{25}$ ms and both rate factors are below $2^{37}$. Either adjacent millisecond fits, the product is at most $2^{62}$ and the unit is below $2^{47}$. Subtracting the nonnegative phase last keeps the intermediate in range. With only timestamp zero and positive adjusted time, the phase is zero. The ceiling division minus one simplifies to a floor with bias `(numerator - 1) / 2`.
- For native timestamp arithmetic the adjacent frame magnitude is at most $2^{22}$ and the denominator is below $2^{30}$. The product is below $1000 \times 2^{52}$. With zero phase even half of the maximum signed 64-bit numerator fits in the remaining space. The general native path limits both phase and numerator to less than $2^{60}$. Adjacent starts have the same sign or include zero, so the midpoint difference plus one fits too.

For example, a 120 fps rate built from a double stores 120,000,000,000 over 1,000,000,000. Both factors fit the native guards. Checked frame lookup uses 64 bits through 33,554,431 ms (about 9 h 19 min), and checked timestamp lookup through frame 4,194,303 (about 9 h 43 min). These thresholds select arithmetic width. Longer videos and higher rates remain supported through the wide path when needed. Keeping integer arithmetic also preserves frame identity. At 120 fps, frame 1,296,002 rounds to 10,800,017 ms. Multiplying by a precomputed single-precision frame duration gives 10,800,016 ms, which maps back to frame 1,296,001 in `EXACT` mode.

## Windows x64 acceptance, 2026-12-14

The machine used a Ryzen 7 9700X and MSVC 19.52.37032, RelWithDebInfo (`/O2 /Ob1 /DNDEBUG`). Each comparison pins both executables to one logical CPU. For each case take the median of the seven per-run medians. Divide the candidate median by the reference median to compute the change. Estimate noise as the median absolute deviation (MAD) of the seven reference values divided by their median. Compare builds within a run set because machine load varied between sets.

The budget is at most 5% slower for **each** of the 84 regular CFR cases and for the 10,000-line batch. Noise above the budget leaves a close result inconclusive. The 24 in-table cases must show no persistent slowdown beyond reference noise. The six mixed edge cases are separate. Every paired run agreed on all 115 checksums.

### Accepted implementation

All 109 cases covered by the original gates had lower medians. Both processes ran on logical CPU 12 with unrelated background load on the machine. No build, diagnostics or other benchmark from this work ran concurrently. The comparison used the same driver object and a fresh build of the reference conversion source. All 14,490 timed samples are included.

| Group | Cases | Change in individual medians | Maximum reference MAD |
| --- | ---: | ---: | ---: |
| Regular CFR | 84 | −40.57% to −4.21% | 4.72% |
| In-table VFR | 24 | −74.83% to −4.31% | 3.09% |
| Timing, 10,000 lines | 1 | −5.73% (6.035 to 5.689 ms) | 1.20% |

The smallest CFR improvement was sequential 60 fps frame EXACT (2.456 to 2.352 ns). In the sequential 24-entry table, frame EXACT fell from 5.406 to 5.024 ns and END from 5.423 to 5.189 ns. Every in-table case also had a lower median of paired ratios. The wide-only cases took 114 to 255 ns per operation.

The separate five-entry mixed workload alternates negative times, duplicate starts and tail extrapolation. Frame lookup slowed down in all three modes. EXACT rose from 3.005 to 5.264 ns (+75.17%), START from 4.334 to 5.140 ns (+18.59%) and END from 3.063 to 5.122 ns (+67.22%). In the other direction, time EXACT rose 1.62%, START fell 36.38% and END fell 38.92%. These measurements do not isolate a single input or branch.

MSVC emitted extra copies and stack checks when the wide arithmetic was inlined. Keeping that arithmetic out of the regular path, borrowing wide arguments and passing native arguments by value left the common CFR conversion without a stack frame. The search uses fixed final steps to avoid unpredictable branches on random input. Neither change adds state to the rate object.

The final library passed the 63 VFR tests with clang-cl traps for signed overflow, integer division by zero and shifts. Two independent-reference runs with seed `0x51de` checked 13,362 and 98,064 input combinations against arbitrary-precision arithmetic. The expanded run varied table length, duplicates and phase, including adjacent frame and millisecond offsets around the native limits. Performance on other platforms and compilers remains unmeasured.

Raw results are in `build-dir/artifacts/vfr-borrow/`. The local archive `build-dir/artifacts/vfr-shared-review/measurements.zip` includes those CSVs, the patch, verification scripts and exploratory runs. Single-run experiments guided implementation and are excluded from the seven-round comparison.

### Earlier experiments

The table shows the worst CFR case, the worst table case and its reference MAD, and the complete Timing batch. Positive changes are slower.

| Candidate and result folder suffix | Worst CFR | Worst in-table lookup | Reference MAD for that lookup | Timing, reference → candidate (ms) |
| --- | ---: | ---: | ---: | ---: |
| Forward search (`delivery`) | −6.51% | +17.79% | 0.53% | 3.540 → 3.037 |
| Forward search excluding frame zero (`upper`) | +4.15% | +28.30% | 0.84% | 4.090 → 3.562 |
| Reverse search (`directreverse`) | +4.85% | +23.12% | 3.47% | 4.664 → 4.082 |
| Fixed final search steps (`shorttail`) | +59.48% | +14.96% | 1.01% | 6.077 → 5.538 |

All four worst in-table results were sequential lookups in the 24-entry table. EXACT rose from 2.324 to 2.737 ns in the first comparison and from 2.325 to 2.983 ns in the second. END rose from 2.376 to 2.925 ns in the reverse search. The fixed final steps improved many random lookups, but sequential 24 fps CFR EXACT rose from 2.428 to 3.871 ns with reference MAD 3.70%. Its mixed edge frame END case also rose 65.93%. The earlier fixed-window trial (`idle`) had a 10.20% reference MAD on Timing and up to 21.23% on CFR. Its worst table change of +91.51% is too noisy to use as an estimate of the typical cost.

The initial fixed 128-bit trial took about 25 to 38 times the original CFR latency. The other candidates used a guarded signed 64-bit calculation and recomputed from the original input in 256 bits on unsafe products or offsets. Their checked calls used 256 bits throughout. In `upper`, the twelve candidate-only wide cases took 67 to 174 ns per operation. The earlier table-first version (`idle`) passed 63 VFR tests under clang-cl integer overflow, division and shift traps, and 13,362 comparisons with an arbitrary-precision reference using seed `0x51de`. These results apply to that experimental build. Other compilers and platforms have no performance verdict.

The local run stores each set under `build-dir/artifacts/vfr-<suffix>/`. `comparison.csv` contains individual medians, both MADs, paired deltas and checksums. The `vfr-review/measurements.zip` artifact also contains the raw samples, comparison scripts and four alternative patches against `2d8bb09f2`. Each patch includes its ordinary overflow regression tests and wide-input driver. Use one patch at a time in a separate review checkout.

## Editing boundaries

ASS and SSA writers and the visibility checks use `LegacyRounding`. They never reach `candidate_preserves_frame`. The shared projection used in audio editing has no error channel. It keeps ordinary lookup and the existing centisecond fallback. Video and scene snap commands check both frame times before projecting or changing any selected line. Shift Times and Timing Processor already preflight checked conversions. The native scene regression verifies the warning, clean document and identical saved ASS after rejection.

## Related timing checks

A synthetic probe selected 10 of 100,000 rows. Walking the linked list and checking membership took 8.95 to 9.67 ms in the initial five trials. In the final five trials it took 0.57 to 8.57 ms. Sorting the selected pointers by row and then stably by start took 0.13 to 0.23 microseconds in those same final trials. These measurements isolate ordering work. The GUI uses the existing document-ordered selection and a stable sort on centisecond start. Full selection uses the same event traversal as processing the whole document.

The audio probe exercises the production update and range methods with a test project, pen and notification sink. With the accepted library and 100,000 keys at 25 fps, four checked refreshes took 11.82 to 20.38 ms each. The unchecked loop took 0.32 to 0.76 ms. Both ended at 15,999,820 ms. The checked measurement includes replacement allocation and a sortedness assertion in the notification sink. It measures refresh work on keyframe, timecode or option changes. It excludes painting. At frame zero an extremely slow assumed rate can underflow even if the first override timestamps are representable. Skip that marker and continue. At a positive overflow, later ordered starts are also out of range.
