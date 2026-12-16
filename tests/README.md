# Tests

- `tests/` contains the GoogleTest suite built as `gtest-run` and executed by
  `test-aegisub`. With `WITH_TEST=ON`, missing GTest makes `test-aegisub`
  and `test-aegisub-all` fail when built. You can still build `test-automation`
  separately. For CTest, use `-L gtest --no-tests=error` to reject an empty
  selection.
- `smoke/` contains native process and integration checks. The available
  targets are conditional on platform and optional backends; graphical checks
  require a usable Windows desktop and are intentionally separate from the
  fast unit-test gate.
- `smoke/gui-automation/` contains the GUI command and Lua scenarios,
  fixtures and CMake runner.
- `gui-automation/` contains the Windows UIA correctness and specialized Skia
  drivers, plus their shared black-box driver support.
- `fixtures/` contains source fixtures. `setup.ps1`, `setup.bat`, and
  `setup.sh` copy them into the build-tree test runtime before unit tests run.
- `support/` contains shared GoogleTest fixtures and test-only stubs.

Generated runtime data belongs under `build-dir/tests-runtime`; the source
tree should contain only test sources and reusable fixtures.

## Subtitle editor and profile compatibility

Run the full GoogleTest suite for syntax, UTF-8 byte ranges, word selection,
legacy hotkey conflicts and [profile rollback](../docs/spelling-retirement.md).
On Windows with STC enabled, run the `subs_edit_stc_smoke` CTest for first-paint
styles after text splices, independent indicators, selection and undo.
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

## Perspective preview budget

Run `test-aegisub` as a standalone target on an idle runner after other builds
finish. It runs GoogleTest cases sequentially in one process. With parallel
CTest, `RUN_SERIAL` keeps this case from overlapping other tests in the same
invocation. Separate builds, test jobs and other processes can still contend
for CPU time.

To collect timings for just this case on Windows with `BUILD_TESTING=ON`,
run these commands from the repository root on the idle runner. Keep the
GoogleTest XML from each run before repeating the experiment.

```powershell
cmake --build build-dir --config RelWithDebInfo --target gtest-run --parallel
cmake -E env GTEST_OUTPUT=xml:preview-budget.xml ctest --test-dir build-dir `
  -C RelWithDebInfo --no-tests=error --output-on-failure `
  -R '^perspective_apply_plan[.]costed_preview_stays_inside_mouse_move_budget$'
```

In `build-dir/tests-runtime/preview-budget.xml`, `costed_preview_ms` is the
mean wall time per solve over 100 iterations after warmup. It must stay
strictly below 8 ms. `costed_preview_thread_cpu_ms` measures CPU time on the
calling thread over the same loop, averaged per solve. It is diagnostic only
and can be coarse or `unavailable`. Preserve any overrun along with its load
conditions. A large wall-time increase with little CPU-time change suggests
time off CPU. If both rise, investigate the work per solve and the host's
CPU speed as well.

A Windows x64 RelWithDebInfo experiment pinned the same `gtest-run.exe` to
logical CPU 2 for four runs. Each loaded run started six CPU-bound worker
processes on the indicated logical CPU before launching the filtered test.

| Load in run order | Wall ms/solve | Thread CPU ms/solve | Result |
| --- | ---: | ---: | --- |
| Idle | 4.18 | 3.28 | Pass |
| Six workers on CPU 2 | 24.34 | 3.44 | Fail |
| Six workers on CPU 13 | 3.47 | 3.13 | Pass |
| Idle again | 3.70 | 2.66 | Pass |

The earlier 22.33 ms observation under concurrent builds lacked thread timing,
so its exact cause is unknown.

### Concurrent build comparison (2026-12-14)

Ten filtered runs used one unchanged Windows x64 RelWithDebInfo `gtest-run.exe`
from `2c991ae3d` on a Ryzen 7 9700X. Runs 1–8 used the default affinity.
A separate Ninja build compiled 72 `aegisub_core` objects with MSVC and
`-j 24`. All four overlapping tests saw 24 `cl.exe` processes at both start
and finish. Runs 9–10 pinned the test to logical CPU 2 and compiled the same
four perspective sources (`apply_plan`, `ass_bounds`, `ass_state`, `tag_solver`)
with four MSVC processes, changing only the compiler affinity.

| Runs | Compiler load | Wall ms/solve | Thread CPU ms/solve | Result |
| --- | --- | ---: | ---: | --- |
| 1–2 | Idle before build | 2.68–2.85 | 2.50–2.66 | Both pass |
| 3–6 | Ninja, default affinity | 4.58–4.98 | 4.53–4.69 | All pass |
| 7–8 | Idle after build | 2.76–3.01 | 2.81–3.125 | Both pass |
| 9 | Four compilers on CPU 13 | 3.42 | 2.81 | Pass |
| 10 | Four compilers on CPU 2 | 10.45 | 2.34 | Fail |

Sharing a logical CPU reproduced a wall-time failure without increased thread
CPU time. The original 15.51 ms wall / 4.53 ms CPU failure is consistent with
scheduling contention, but the timing pair alone cannot distinguish preemption
from blocking. The unrestricted build also increased CPU time on identical code.

### Concurrent clang-tidy comparison (2026-12-15)

The 2026-12-14 full runs recorded 8.85 and 8.42 ms per solve, compared with
4.43 ms in isolation. All three recorded 4.53 ms of thread CPU time.
Ten follow-up runs used one Windows x64 RelWithDebInfo binary with the same
preview sources as `479ff4dee`. Runs 1–2 used default affinity during an
external build. Runs 3–10 pinned the test to logical CPU 2.

| Runs | Load | Wall ms/solve | Thread CPU ms/solve | Result |
| --- | --- | ---: | ---: | --- |
| 1–2 | External build | 4.29–4.55 | 4.06–4.22 | Both pass |
| 3–4 | No compiler or clang-tidy observed | 2.49–2.52 | 2.34–2.50 | Both pass |
| 5, 8 | clang-tidy on CPU 12 | 3.32–3.81 | 3.28 | Both pass |
| 6–7 | clang-tidy on CPU 2 | 10.01–10.05 | 2.50–2.66 | Both fail |
| 9–10 | One external compiler or analyzer | 2.85–3.17 | 2.81–2.97 | Both pass |

Each controlled load started three clang-tidy 22.1.3 processes analyzing
`perspective_apply_plan.cpp`, `perspective_tag_solver.cpp` and
`perspective_forward.cpp`. Run 6 reused the workers from run 5. One worker
finished around the end of run 6, interrupting process sampling after the
XML was saved. Runs 7 and 8 each started fresh workers with one additional
external build process present. One worker finished during run 7.

Sharing CPU 2 added about 7.4–7.5 ms of wall time beyond thread CPU time.
Scheduling contention can therefore exceed the budget without a comparable
increase in solver CPU cost. The historical timings alone cannot identify
what kept the thread off CPU. The test measures input preparation and solving
with fixed text extents, excluding event dispatch and drawing.

### R62 full-suite comparison (2026-12-16)

R62 `full3.log` lines 5018–5022 recorded 49.87 ms wall and 4.22 ms thread
CPU per solve, a gap of 4.56 seconds over 100 solves. The next affine test
took 216 ms. In `recheck.log` it took 1 ms and the entire preview case took
333 ms. The two suites took 214 s and 50 s respectively. Neither log records
thread states, so the original delay cannot be attributed to a specific wait
or competing process.

The follow-up used one Windows x64 RelWithDebInfo `gtest-run.exe` from the
R62 build directory (SHA-256 prefix `9c2ed278c530fd81`). It had been rebuilt
since the failure (3,362 cases versus 3,345). Each run used a fresh process
and fixture directory. The filtered runs used logical CPU 2. Full runs used
default affinity until `perspective_apply_plan` began, then CPU 2 through the
preview case. Loaded runs started ten CPU-bound processes on the indicated
CPU before the preview and stopped them when the case finished.

An external sampler queried the main thread via `NtQuerySystemInformation`
(`SystemProcessInformation`) between GoogleTest's case start and end messages.
Median sample intervals ranged from 15 to 21 ms. Ready means runnable but
awaiting CPU time. A control thread blocked on an event returned Waiting in
all 25 samples. Counts cover the sampled case, including setup and reporting,
and cannot measure exact wait durations or exclude brief waits.

| Run order | Added workers | Wall ms/solve | Thread CPU ms/solve | Ready / Running / Waiting | Result |
| --- | --- | ---: | ---: | ---: | --- |
| Filtered | None | 2.76 | 2.66 | 0 / 14 / 0 | Pass |
| Filtered | None | 3.97 | 3.75 | 3 / 18 / 0 | Pass |
| Full | None | 5.13 | 3.91 | 4 / 20 / 0 | Pass |
| Filtered | CPU 2 | 56.40 | 3.28 | 290 / 19 / 21 | Fail |
| Full | CPU 2 | 86.13 | 4.06 | 388 / 16 / 0 | Fail |
| Filtered | CPU 12 | 7.27 | 4.06 | 13 / 19 / 0 | Pass |
| Full | CPU 12 | 10.37 | 4.69 | 28 / 22 / 0 | Fail |
| Filtered | None | 9.69 | 4.22 | 30 / 15 / 1 | Fail |

Sharing CPU 2 reproduced a large wall-time gap in both modes. In the full
run, 388 of 404 samples found the thread ready and none found it waiting.
In the filtered run, all 21 waits fell in the last 0.36 s of sampling, too
late to explain the 5.31 s gap. Scheduling delay best explains these overruns.
The samples cannot place those late waits precisely inside or outside the loop.

External load varied. Process start times confirmed that four Ninja processes
and a clang-tidy process were alive during the final filtered run. Their CPU
usage was not recorded. Even without added workers, that run exceeded 8 ms
with the thread ready in 30 of 46 samples. These results cannot isolate a
suite-order effect or establish a solver regression. Each full run skipped
54 cases and had no failures outside the preview budget.

Keep the 8 ms wall-time gate on an idle runner. For an overrun, retain the
failed XML and compare the same binary before, during and after a separate
build. If the slowdown persists at idle, compare the candidate and baseline
on the same idle machine and profile the solver if CPU time also regresses.
For a persistent wall-only gap, inspect scheduling and waits. A diagnostic
rerun never replaces the original result.

## Perspective renderers

Perspective's Windows renderer checks use xy-VSFilter through its CSRI DLL.
Place the matching architecture's DLL at `artifacts/xy-vsfilter/VSFilter.dll`
and run the following from the repository root after configuring `build-dir`:

```powershell
$env:AEGISUB_XY_VSF_DLL = (Resolve-Path artifacts/xy-vsfilter/VSFilter.dll).Path
$env:AEGISUB_XY_VSF_REQUIRED = '1'
$env:AEGISUB_XY_VSF_VERSION = '3.2.0.810'
cmake --build build-dir --config RelWithDebInfo --target test-aegisub --parallel
```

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
