# VFR integer width evaluation

**Keep Boost.Multiprecision for the 256-bit fallback.** The 128-bit calculation preserved the tested results but more than doubled Timing latency and added an SDK link dependency. The Checked guard improved all measured editing batches. The [production conversion rules](vfr-performance.md#arithmetic-and-search-bounds) now use that guard with the existing fallback.

The survey started on `exp` at `a6c5d970f` in a clean checkout with local ignored `AGENTS.md`. Concurrent build-script work moved the branch through `c25fada86` to `ec3f441d5` during the experiment. The conversion source, header, VFR tests and benchmark were unchanged from `323014eb1`. Scope is the four conversion methods in `libaegisub/common/vfr.cpp`, their editing callers and the Foundation dependency exported to SDK consumers. The measurements below compare isolated prototypes against the original always-wide Checked implementation. The public interface and dependencies are unchanged.

## Valid mappings

Let $B = 2^{63}$, $M = B - 1$ and $I = 2^{31} - 1$. Use $n$ for numerator, $d$ for denominator, $L$ for `last`, $k$ for table length and $U = 1000d$. All tables begin at zero. Division below truncates toward zero.

| Entry | Bounds and exceptions to common assumptions |
| --- | --- |
| Rational | 1 ≤ n,d ≤ M and trunc(n/d) ≤ 1000. Even 2001/2 passes. No reduction or bound on U. k = 1, L = 0. |
| Double | Finite fps in [0,1000], d = 10^9, n = trunc(fps × d), k = 1, L = 0. A positive rate below one tick can become unloaded. The initializer converts before validation, so this proof assumes a representable conversion. |
| v1 | Assumed fps in [10^-9,1000], same scale, n ≥ 1. Nonoverlapping inclusive overrides end at most at I − 2. Nonempty spans use positive rates ≤ 1000 and must pass duration and cumulative checks. Rounded starts fit int, k ≤ I. L is the truncated floating product of accumulated unrounded milliseconds, assumed fps and scale, checked below B. It need not equal the rounded end times n. |
| v2 or vector | Sorted, at least two entries, positive span ≤ I, normalized after a widened span check. Duplicates allowed. k − 1 ≤ 9,223,372. L = (k − 1) × 10^12, d = 10^9, n = floor(L / normalized end). `[0,0,1]` gives 2000 fps. |
| `FromState` | 0 ≤ n ≤ M, 1 ≤ d ≤ floor(M/1000), 0 ≤ L ≤ M − floor(n/2). Nonempty sorted table, positive end if k > 1, zero phase if k = 1. No consistency condition between L and the table, no v2 interval cap. On tested 64-bit targets k ≤ M by vector difference type. Zero n requires a single zero with zero phase. |

Both time methods return zero when unloaded. Frame lookup requires a loaded mapping. The replay validator is stricter than direct construction for d, so reconstructing every test through `FromState` would miss (1,M).

## Width proof and counterexamples

Bounds are inclusive conservative envelopes. They apply before the final checked range test or ordinary low-32-bit conversion. A signed 128-bit value spans $[-2^{127}, 2^{127} - 1]$.

- `Frame` and `Lookup` adjust milliseconds to m in [−B−1,M]. Widen before decrementing `INT64_MIN`. The singleton shortcut only uses 1 ≤ m < 2^25, n,d < 2^37, so its biased product is below 2^62 + 2^36. On [0, table end], upper bound minus one gives [0,k−1], then START adds one at most. `[0,40,40,91]` at 40 EXACT selects index 2. No multiplication or narrowing of the input is needed for the search.
- Negative `Extrapolate` has mn in [−(B+1)M,0]. Divide by d, subtract 999 and divide by 1000 before adding the START bit. The lower numerator bound is −2^126 + 1 − 999. At −1 ms and 25 fps the answer is −1, whereas a single truncating division gives zero. For positive tails the numerator `(m+1)n − floor(n/2) + U − 1 − L` lies between −M and BM + 1000M. Divide by U ≥ 1000, then add k − 2 and the START bit. Both branches finish within ±(2^117 + B + 2). A large replay phase can make the positive-tail dividend negative. For n = d = 1, L = 1004, table `[0,1]`, m = 2, the dividend is −2 and its quotient is zero, not −1.
- `Timestamp` needs adjacent frame indices in [−B−1,B]. `ExactTime` reads [0,I] in the table. Outside it, negative indices use x = index and zero bias. `TailTime` uses x = index − k + 1 in [1,B] and bias A = L + floor(n/2) in [0,1.5B). Direct products are bounded by ±1000(B+1)M before bias. With d = M, n = 1, END at M uses x = B and a **136-bit magnitude**. The negative START at −B also exceeds signed 128 bits. Merely widening the original expression to 128 bits fails.
- In the isolated Abseil variant, P = xd lies in [−(B+1)M,BM]. Set q = trunc(P/n), r = P − qn. Then |r| < n and the result is `1000q + trunc((1000r + A)/n)`. For negative x, A = 0 and both terms are nonpositive. For positive x both are nonnegative. The residual dividend has magnitude below 1002B. Delaying the scale alone still fails for n = 1 because q can approach 2^126.
- The prototype clamps q to ±2^110 before scaling. Ordinary adjacent indices have magnitude ≤ 2^31 + 1, hence |P| < 2^95 and clamping cannot affect their low bits. A clamped checked endpoint has magnitude at least 1000 × 2^110 both before and after clamping. Its neighbor has the same sign or is zero, including the zero crossing and table seam. Even halving that endpoint cannot yield an int. Thus only inevitable final overflow is affected. Computed endpoints have magnitude below 2^120, and the midpoint difference plus one stays below 2^121 in magnitude.
- Preserve `left + trunc((right − left + 1)/2)` even for decreasing replay seams. For `[0,100]`, n = 1000, d = 1, L = 0, the next start is 1 and END at 1 returns 51. At 1000 fps START at `INT_MIN` has an out-of-int left endpoint and a valid `INT_MIN` midpoint. Checking either endpoint first breaks this case.

### Checked guard

The other prototype enters the existing signed 64-bit templates only for |ms| < 2^25 and n,d < 2^37, or |frame| < 2^22, d < 2^30 and L,n < 2^60. Positive extrapolation subtracts L last, with the preceding sum positive and below 2^62 + 2^47. Negative products stay above −2^62 − 999 after adjustment. Timestamp magnitudes are below 1000 × 2^52 + 1.5 × 2^60. Adjacent starts cannot have opposite nonzero signs. These guards exclude `WideFrame`'s ordinary narrowing fallback. Both checked methods test the full result before casting and retain the original 256-bit calculation outside the guards.

## Correctness evidence

The local evidence directory is `build-vfr-eval/`. The protected snapshot is `base.cpp`. The other two translation units are `fast.cpp` (guarded Checked) and `qr.cpp` (Abseil with the ordinary native guards unchanged and Checked always wide). Each object was linked before the same static libraries. None of the three benchmark drivers calls a pre-guard historical implementation.

- `verify.py` extends the earlier VFR reference with seed `0x51de`. Python integers evaluate the unsplit products, explicit sign-aware truncation, binary upper bound, adjacent timestamps, final signed wrapping and exception expectations. Each input includes a mode. Both checked methods run on every input and both ordinary methods run when the input fits int. Rational and serialized states exercise the native limits, 64-bit endpoints, duplicate tables of up to 1,023 entries and mismatched phases. **105,576 cases per build, zero differences** for all three MSVC variants, clang-cl Abseil and all three Linux Clang variants. No failing numeric input to minimize. The file constructors and unloaded rates are covered separately by the C++ tests.
- Relinking the same Windows test objects with each conversion object passed 275 tests per variant including all 67 VFR tests, export conversion, Shift Times input/history/planning, keyframe snapping, subtitle timing, video fade alignment and audio display. The isolated run initially lacked timecode files and failed 15 baseline tests. Running `tests/setup.ps1` in each new working directory supplied the fixtures. The original log and all subsequent runs are retained. Assertions include late overflow leaving input unchanged, karaoke state preserved on rejection and valid midpoints with an unrepresentable neighbor.
- A separate probe compiled the current `AudioMarkerProviderKeyframes::Update` and `GetMarkers` bodies against a test project, pen and notification sink. All three variants skipped underflow at zero while preserving 20 and 60 ms, stopped on positive overflow, respected inclusive range queries and ended the 100,000-key refresh at 15,999,820 ms. This does not measure painting.
- clang-tidy ran on the isolated variants and drivers with explicit include paths for the unregistered translation units. The copied VFR implementation retains existing diagnostics. The batch driver now reserves its rows and uses designated initializers. The probe's newline literal was corrected after an initial compile failure and the final driver checks had no new modernize or performance findings.

The native Shift Times driver passed 126 checks against the freshly built protected wx executable, including rejection without partial ASS or history changes, correction, save and normal exit code zero. Its first invocation rejected the output path before launch. The accepted evidence is in `build-dir/artifacts/vfr-eval-shift-e4595b/result.json` with the saved ASS and history comparisons. Candidate coverage stops at the relinked C++ suites.

### Full suite

The protected RelWithDebInfo build used the release-x64 preset in a separate directory with the installed vcpkg tree and manifest installation disabled. The first full `test-aegisub` run executed `gtest-run` during the static build and failed only `directory_watch_native.partial_registration_and_retry` at `tests/tests/directory_watch.cpp:231`. The third event was still unavailable. With that parallel build finished, the complete rerun passed 3,327 tests and skipped 54 out of 3,381. Both logs are retained as `build.log` and `full2.log`. The watch failure remains unexplained. The full suite ran on production, the focused suites on all three objects.

## Dependency and build costs

`vcpkg.json` requests Boost.Multiprecision 1.90.0 explicitly. The only direct production include is in `libaegisub/common/vfr.cpp`. Its fixed precision backend needs no extra binary. Boost.Container and Regex remain in both the build and Static SDK discovery. Flyweight remains in `src/ass_dialogue.h` and `src/ass_attachment.h`. Interprocess still supplies v1 parsing, stream adapters and file mapping. Removing one Boost port cannot remove Boost.

The installed Windows dependency metadata lists Skia as the consumer bringing in Abseil 20260107.1. A clean manifest without that feature cannot rely on its availability. The no-Skia experiment disabled all three Skia switches and reused an existing package tree, so it checks the generated link graph, not a clean package restore. The protected no-Skia Static export contains neither Skia nor Abseil.

| Experiment | Protected | Checked guard | Abseil |
| --- | ---: | ---: | ---: |
| MSVC /MD VFR object, bytes | 1,780,132 | 1,778,566 | 1,199,768 |
| MSVC benchmark executable, bytes | 2,612,736 | 2,612,224 | 2,577,920 |
| Linux Clang 18.1.3 VFR compile, s | 2.854 | 2.924 | 1.736 |
| Linux VFR object, bytes | 159,328 | 159,856 | 99,912 |
| Linux conversion driver, bytes | 64,536 | 64,536 | 28,616 |

These are single translation-unit builds, sensitive to cache state and concurrent load. Linux used the local Ubuntu 24.04 Clang image, C++20, -O2 and section garbage collection. Neither local Clang image provided libabsl-dev. Mounting the cached Abseil sources read-only allowed the signed division/remainder probe and all three conversion drivers to link without an Abseil binary on this target. A Linux installed SDK and other architectures were not tested.

On Windows the same probe divided −2^100 by three and checked reconstruction and remainder −1. Both MSVC and clang-cl with /MD and /MT failed to link without the library (LNK2019 on both operators) and passed with it. The corresponding static archives measured 676,178 and 1,104,888 bytes. A replacement needs a direct manifest dependency, a Foundation link to `absl::int128` and package discovery for Static consumers in `cmake/AegisubCoreCAPIConfig.cmake.in`. Shared consumers need only the DLL and import library. Boost Software License 1.0 permits binary-only distribution without the source notice. Abseil brings Apache 2.0 license and applicable notice obligations even in distributions that omit Skia. No managed runtime is needed. The fixed-width proof makes intx, LibTomMath and GMP unnecessary for this decision.

### Installed SDK experiment

For each Windows configuration, install the CoreAPI component into an isolated prefix. In two copies replace only the VFR archive member with equally compiled protected or Abseil objects and relink both exported DLLs. In the Abseil copy add discovery and the library to the imported Foundation target only when the Static component is present. The numbers below include both components and their installed files, excluding external vcpkg packages and the separate build PDBs. They measure the two repacked prefixes. Timings are single observations in seconds, not clean-build estimates.

| Producer | VFR compile, protected → Abseil | Core DLL link, protected → Abseil | Installed bytes, protected → Abseil |
| --- | ---: | ---: | ---: |
| /MD with Skia | 6.641 → 1.930 | 0.634 → 0.667 | 456,048,402 → 455,322,314 |
| /MT without Skia | 9.381 → 7.096 | 4.846 → 1.291 | 451,321,094 → 450,592,570 |

The stock installations and the Abseil copies each passed both Shared-only smoke tests and all four tests requested with Static in `tests/smoke/installed_core_api`. The external core consumer link commands included `absl_int128` only on the candidate Static path in both configurations. These tests exercise ABI version and font collection. The separate conversion drivers force arithmetic use. A reduction of about 0.16% in the combined prefix does not establish lower distribution cost when a Static consumer must also resolve Abseil.

## Workload and acceptance criteria

The Windows MSVC RelWithDebInfo comparison uses /O2 /Ob1 /DNDEBUG and the same driver object. The three processes inherit logical CPU 12. For seven fresh rounds, each case runs first on the protected binary, then the Checked guard, then Abseil before progressing to the next case. The driver warms once and measures nine samples per case. Compare medians of seven medians and reference median absolute deviation (MAD) per case as in [the VFR performance protocol](vfr-performance.md). Each regular CFR case and the 10,000-line Timing batch have a 5% ceiling. For table queries, flag a persistent slowdown when both the overall and paired median changes exceed reference MAD and at least five of seven rounds are slower. Mixed edges and guarded wide cases are separate.

- [Export](../src/export_framerate_transform.cpp#L43) uses one checked lookup in each direction per boundary. The driver transforms both endpoints on 10,000 rows from 25 to 24000/1001 fps. Each extra relative tag would add another pair.
- [Shift Times](../src/shift_times_plan.cpp#L12) performs the same 40,000 calls when shifting both endpoints by one frame, including allocation and edits. Time shifts bypass VFR. [Timing Processor](../src/timing_processor_plan.cpp#L74) makes two frame and two time lookups per row in the keyframe workload, including nearest-key searches and plan generation.
- [Audio keyframes](../src/audio_marker.cpp#L78) use one checked START per key. The timed conversion loop uses 100,000 keys spaced 40 frames apart, excluding notification and painting. The video cursor at lines 132 and 141 uses ordinary lookup. The wide driver stresses ordinary fallbacks separately.

## Results and decision

All 115 case names and checksums agreed across three binaries and seven rounds, with 21,735 timed samples retained. Wide and Checked batch checksums also matched. The last four rows are separate single-run measurements with nine samples each per case. They indicate scale and do not have seven-round noise estimates.

| Workload | Protected | Checked guard | Abseil |
| --- | ---: | ---: | ---: |
| Regular CFR cases slower by more than 5% | reference | 39/84 | 38/84 |
| In-table cases flagged for persistent slowdown | reference | 0/24 | 1/24 |
| Six mixed cases, range of median changes | reference | −13.00% to +11.37% | −2.17% to +9.80% |
| Timing, 40,000 checked calls, ms | 4.661 | 1.017 | 9.641 |
| Twelve wide cases, range of medians, ns/op | 71.4–231.5 | 99.3–256.6 | 81.5–437.9 |
| Export boundaries, 40,000 checked calls, ms | 4.643 | 0.153 | 9.290 |
| Frame shift, 40,000 checked calls, ms | 4.864 | 0.390 | 8.507 |
| Marker starts, 100,000 checked calls, ms | 15.362 | 0.357 | 36.016 |

Timing improved 78.18% with the guard and regressed 106.85% with Abseil. Both directions held in every round. Relative MAD was 3.29%, 3.60% and 2.26% respectively. Abseil improved some wide frame lookups while its extra time divisions were costly. At 25 fps wide END time rose from 157.8 to 437.9 ns.

Reference MAD reached 28.20% for CFR, 32.36% for table queries and 20.91% for mixed inputs. Close results there are inconclusive. The flagged 24-entry sequential START time query for Abseil had a paired increase of 18.09% against reference MAD of 15.76%. The overall median increase was 62.04%. The guard's worst table change was +72.42% but did not persist under the paired criterion. These data cannot establish table parity.

The CFR gate also failed on lower-noise measurements. Random 24 fps EXACT frame lookup took 1.873, 2.043 and 2.092 ns respectively, with MAD below 3% for each. Paired changes were +7.65% and +11.69%. Four guard cases and three Abseil cases exceeded 5% by both measures with both MADs below 5% and at least five slower rounds. The guard left ordinary formulas unchanged, so the measurements do not isolate the cause of the difference.

A follow-up MSVC experiment rotated execution order over eight rounds and included a second copy of the protected executable. The guard exceeded 5% in 7 of 84 CFR cases and the identical baseline exceeded it in 8. None of the four lower-noise cases above repeated. Sharing the native helpers changed inlining. Separate template instantiations restored both ordinary entry points’ instruction sequences but exceeded 5% in 12 cases. The cause of the original regressions remains uncertain. The shared guard reduced paired Timing latency by 75.51% and beat both baseline processes in every round.

The normal CMake RelWithDebInfo build exposed a further difference from the isolated links. With shared native instantiations, MSVC generated jumps through the incremental link table to both helpers. Timing fell from 5.219 to 1.021 ms, but 70 of 84 CFR cases exceeded 5%. Deducing the original input type separately from the arithmetic type restored inlining without duplicating formulas. A first version still widened the ordinary frame argument for the range check and wide fallback. That version had 14 CFR cases over budget and an extra register save in `TimeAtFrame`. The final guard keeps the input type through the bounds check and widens before any adjacent offset.

### Production verification

The final Windows RelWithDebInfo run alternated the two CMake binaries by case and round on logical CPU 12. All 115 checksums matched across seven rounds, as did all 12 wide cases. The 10,000-line Timing median fell from 3.086 to 0.722 ms (−76.61%). All seven rounds improved. The ordinary frame entry matched the original object disassembly. The time entry returned to 165 instructions with some differences in ordering and register use.

The strict ordinary performance gates remain unmet. Across 84 CFR cases the median change was +0.12%. Random 60 fps frame END was the only case over 5% (+6.74%, paired +1.72%, over budget in three rounds). All 12 cases at 120 fps ranged from −4.41% to +1.56%. Five of 24 table cases exceeded 5%, all START or END timestamps, with a maximum of +8.20% (2.033 to 2.200 ns). Mixed frame lookups rose 7.13% to 8.39%. Results from the three production comparisons are under `build-vfr-eval/production/`, `production-source/` and `production-width/` respectively.

The final implementation matched 105,576 reference inputs on Windows and Linux, with integer traps enabled on Linux. A further 2,115 Windows cases covered 120 fps and 120000/1001, including durations through 24 hours. The full Windows suite passed 3,347 tests and skipped 35. An intermediate run failed the scenario timeout and perspective preview timing tests. Both passed in the final run. The native Shift Times scenario passed all 126 checks.

The local evidence archive is `evidence.zip` in `build-vfr-eval/`. It contains the isolated sources, verification and benchmark scripts, raw CSVs, per-case comparisons and diagnostic logs. The follow-up logs and per-case data are in `build-vfr-eval/control/` and `build-vfr-eval/checked-investigation.md`.
