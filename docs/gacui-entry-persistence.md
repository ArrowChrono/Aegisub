# AegisubGac entry configuration and persistence

## Entry behavior

The GacUI process has two configuration modes. With no arguments it uses the
existing C++ `agi::Path` services and the platform's normal configuration
locations. On Windows, `?user` is `%APPDATA%/Aegisub`, `?local` is
`%LOCALAPPDATA%/Aegisub`, and `?data` is resolved beside the executable. If a
portable `config.json` exists in that data directory, the shared runtime's
portable-config behavior selects `?data` for user and local configuration.
Options and MRU are then loaded from the selected `?user` directory.

The root cause addressed here was that the Gac entry always created a temporary
`AutomationRuntimeProfile` and injected its path overrides, so its normal
startup never exercised the long-lived platform path services. Commit
`b1777b5a3` introduced that startup behavior. The entry now creates a profile
only when `--profile-dir <directory>` is supplied. This preserves the C++ path
services on ordinary launches while giving real-entry E2E runs a caller-owned,
isolated location.

For Automation trial builds, `--automation-port <port>` enables the local
control route and requires `--profile-dir`. The route is scoped to the
current process as `/Automation/AegisubGac-<PID>`. Invalid arguments fail
startup, and the process cannot silently fall back to the default user profile.
Profile directories are caller-owned and are retained after normal and failed
launches.

## Reproducing the real-entry E2E

Run from the repository root and use repository-relative build and artifact
directories. The runner creates its profile, a complete isolated Windows user environment, and
temporary directories under the selected artifacts directory; it does not
launch against the actual user's profile.

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-gacui-entry-trial/RelWithDebInfo/AegisubGac.exe `
  -ArtifactsRoot build-gacui/artifacts/entry-persistence
```

The scenario covers two normal launches that reuse the explicit profile,
configuration and hotkey persistence, MRU state, malformed/duplicate/out-of-
range argument rejection, and a no-argument portable-mode launch staged beside
a copied executable. The portable case verifies that an existing staged
`config.json` is loaded and persisted. This is coverage of normal path-service
selection and portable configuration; it is not a launch against a real user's
profile.

The base E2E drives the actual AegisubGac main window and its process-specific HTTP
route. It does not claim true Discord integration or Visual Tools support; the
separate `-VisualWorkflow` extension below covers a specific native Drag chain.
Validation results are retained in the bounded runner report and supervisor record.

## Real-entry visual workflow extension

The `-VisualWorkflow` mode runs
`tests/smoke/gacui_entry_visual_workflow_http_scenario.ps1` against the actual
`AegisubGac` executable, not a preferences/workspace fixture. It addresses the
real-entry restart acceptance gap left by the same-workspace batch in
`c0e1ea1cc`; it does not establish a new product defect or change the earlier
enabled-state defect history in `1f481f5e44`.

Process A opens a multi-event ASS and real generated video, starts an old-directory
spell checker, applies dictionary/editor-height/renderer preferences, cancels a
later draft and proves continued old-engine traversal. A native Drag commits one
transaction; Undo/Redo, Save As and the saved checkpoint preserve the expected
ASS and video. Process A exits normally. Process B reuses the same isolated
profile, opens the saved ASS, consumes libplacebo at construction time and the
new dictionary in a fresh spell-check session, then reopens the ASS, continues
Unicode editing and performs Undo/Redo and ordinary Save before normal exit.
The exact eleven ordered assertions and their limits are recorded in
[workflow acceptance](gacui-workflow-acceptance.md).

Run from the repository root against an existing trial-enabled build with
Hunspell and the required renderers available:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-gacui-entry-trial/RelWithDebInfo/AegisubGac.exe `
  -ArtifactsRoot build-gacui-entry-trial/artifacts/entry-visual-workflow `
  -Port 8995 -VisualWorkflow
```

CTest registers `gacui_entry_visual_workflow_http_smoke` only when
`AegisubGac`, `BUILD_TESTING` and `AEGISUB_GACUI_AUTOMATION_TRIAL` are enabled,
with both `WITH_HUNSPELL` and the optional `AEGISUB_GACUI_LIBPLACEBO_SMOKE`
gate enabled. The existing validation build keeps
`AEGISUB_GACUI_LIBPLACEBO_SMOKE=OFF`; the new scene is therefore invoked directly
with the runner without changing that build's options, not reported as a
registered CTest pass. The mode retains the 300-second worker budget,
310-second supervisor budget and 325-second registered CTest timeout. Five-second
fresh-observation and twenty-second asynchronous wait limits remain subordinate
to the worker's non-resetting total deadline.

### Observation and image evidence

A separate trial-only read-only workflow observer uses existing document and
video getters. Its requests are restricted to the process's actual main window
and report document revisions/history/bookmarks, current source generation,
renderer, actual-drawn frame/revision and display-host geometry. The scenario
matches each response sequence with its request and validates the process,
window ID and owned HWND; it also obtains a fresh HTTP Controls tree, rather than
accepting a stale file as evidence that the UI still responds. The observer does
not provide a document mutation route or substitute fixture state for native UI
actions. The original final-composition capture path remains separate.

The natural 320 × 180 RGBA export is an offscreen frame capture associated with
the actual-drawn source/frame/revision, whose identity is checked again after
export. Comparing those bytes verifies expected subtitle-image changes and
restoration within each renderer; it is not direct pixel proof of the presented
native video host, nor a cross-renderer byte-equality assertion. Existing native
final-composition BMP captures separately retain process/window identity, DPI
and physical client dimensions for inspection. Neither observer changes vendor
code or establishes coverage of physical multi-monitor DPI or other drivers.

Each isolated run below the selected artifacts root retains `result.json`,
the supervisor record and logs, ordered case evidence, `observation-*.json`,
`native-drag-oracle.json`, `applied-config.json`, input/saved ASS snapshots and
the isolated profile. Its `profile/artifacts/workflow-frame-*.rgba` files retain
the natural frame exports; the native capture requests/results and BMP files
remain separate artifacts. Generated local paths are runtime evidence, not
versioned scenario configuration.

### Extension validation record

The final strengthened Windows x64 `RelWithDebInfo` direct run passed all eleven
exact ordered cases in 42.150 seconds, with an empty failures array and two
distinct `AegisubGac` processes exiting with code 0. Evidence is retained in
`build-gacui-preferences-validation/artifacts/entry-visual-workflow-final/gacui-entry-persistence-01569c0898064f4986f91943319ccb4b-profile Ω space`.
Configuration bytes remain exact after Apply through both exits, source
generation is pinned within each process and saved ASS bytes are checked through
the saved checkpoint and final exit. This is not a CTest registration pass and
does not reuse the earlier base-entry/workspace results as its evidence.

Two final confirmations were planned. The first failed the newly added harness
assumption that a blank popup caption uniquely identifies its native window.
After using the capture request's exact Controls window ID to HWND mapping and
checking the target again, the second passed. These are one failed and one
passed final attempt, not two repeat passes. Earlier integration attempts retain
four harness failures (DPI coordinate round-trip expectations, premature popup
geometry, a rejected Return input token and an unfocused keyboard command) plus
one complete 31.986-second pass under
`build-gacui-preferences-validation/artifacts/entry-visual-workflow`.
All failed runs remain evidence; no product defect was confirmed in this batch.

The retained native captures inspected for this run are
`EntryVisualSaveAsPreservesCompleteAssAndSavedCheckpoint`,
`EntryVisualFreshProcessConsumesNewRendererAndSavedSource`,
`EntryVisualContinuedUnicodeEditUndoRedoAndSave`, `old-session-after-apply`,
`fresh-session-new-dictionary` and `renderer-popup`. Inspection confirmed
the intended placement before/after restart, the continued ` Ω😀` suffix in the
native video and text/grid, old-session `wrng` versus fresh-session `typo` with
English selected, and the two ordered OpenGL/libplacebo popup rows. This is
visual inspection, not a strict cross-renderer pixel-equality test.
`verified-summary.json` binds the final run to the same executable and
profile, stable per-process source generations and OpenGL-only process A versus
libplacebo-only process B observations; the two-request UIA helper also exits 0.

The current trial-off `AegisubGac` and `gacui-workspace-smoke` build completed
with exit 0. The fresh `gacui_workspace_smoke` CTest passed 1/1 in 33.725 seconds,
with all 52 exact ordered PASS markers, no SKIP markers and worker exit 0.
Its verification record is
`build-gacui/entry-visual-workflow-trial-off-workspace.verified.json`; the complete
case output is retained in
`build-gacui/artifacts/gacui-workspace-fee1882d4b9f4ada9eb497eba69fe800/workspace-result.txt`.
Related current-source regressions passed 4/4 through CTest in 83.68 seconds:
`gacui_entry_persistence_http_smoke`, `gacui_spell_checker_http_smoke`,
`gacui_dictionary_preferences_http_smoke` and
`gacui_preferences_dictionary_process_e2e`. Their complete output and JUnit
report are retained as `entry-visual-related-regressions.log` and
`entry-visual-related-regressions.xml` in the validation build directory.
The fresh base-entry report contains 31 unique assertions and its 13 expected
CLI rejection records; those records are not failed test cases.
The current full C++ gate records 2,889 discovered cases, 2,867 passed, 22 skipped
and zero failures in
`build-dir/artifacts/entry-visual-workflow-cpp-final`. This gate is separate from
the historical base-entry C++ result below. Normal shutdown/restart is in scope;
crash recovery, failed/cancelled Save As, external conflicts, detached-host
restart, additional visual tools and automatic ASS highlighting are not.

## Validation boundaries

The Automation port is compiled into the real entry only in an automation-trial
build and binds the existing native HTTP service to localhost. Port-enabled entry
runs replace the native clipboard service with the existing process-local fake
and use a private Discord IPC pipe derived from the child process ID. Ordinary
startup retains the normal native services and does not open an HTTP route.

The harness creates the complete isolated Windows Roaming and Local AppData
folders, Documents and Desktop before launching a child. The AppData folders are
necessary because the existing path
service queries platform defaults before applying explicit profile overrides.
Documents and Desktop provide the native file picker with isolated shell locations.
It does not modify the path service or bypass configuration initialization.
The no-argument case also waits for the existing C++ startup lifecycle. The
workspace queues Automation initialization after its window opens; autoload and
local script loading each run through the native progress dialog, including
when the isolated profile has no scripts or document. A visible main-window
title or a synchronous responsiveness ping is not proof that those modal tasks
have finished. The harness observes both owned startup dialogs and their normal
completion before issuing its single native close request. The observer performs bounded compiled native sampling instead of processing the complete desktop inventory in a PowerShell loop; it filters by the candidate PID, visibility and window class before reading window details. It does not suppress
script initialization, bypass a cache, retry close, or extend the exit deadline.

Malformed entry arguments and caller-owned profile files are checked before
configuration fallback, and their supplied contents must survive unchanged.
Automated image artifacts use the existing native final-composition capture
helper through a trial-only request in the explicit profile's artifacts folder.
The helper reads the actual Direct2D/D3D11 render surface before presentation;
it does not redraw a Controls tree or sample the foreground desktop. Requests
are restricted to live native windows of the current process, and capture
observations expose only native window identity, geometry and pixels, not
configuration or workspace fixture state. The capture timer stops before HTTP
and workspace teardown. The no-argument portable case uses ordinary native
startup and persisted files; it has no automation route or pixel-capture claim.
Capture validation distinguishes native physical pixels from Controls logical
coordinates. It requires bitmap dimensions to match the owned HWND's physical
client size, then uses that HWND's actual DPI and the vendor's integer
`native * 96 / dpi` conversion to compare logical bounds. A nonzero capture API
return or nonblack color count alone is not accepted as window identity proof.
## Recorded base-entry validation

The Windows RelWithDebInfo validation uses the actual `AegisubGac` entry,
not the preferences fixture as a substitute for the main executable.

| Requirement | Evidence |
| --- | --- |
| Real-entry persistence and consumers | `gacui_entry_persistence_http_smoke` passed through CTest; 27 named assertions include two independent entry launches, cross-page Apply/Cancel, shortcut replacement, actual grid font and inserted-line duration, Timecodes loading/Recent/MRU, 13 rejected CLI partitions, and the ordinary no-argument portable branch. |
| Isolated profiles and retained caller files | Each run creates a Unicode-and-space profile plus isolated Windows folders; both normal entry launches and portable close return 0. Rejected entries return 2 with no owned visible window, and caller-owned sentinel bytes survive. |
| Production build excludes the control port | A separate trial-off executable rejected the port with exit 2, retained the caller sentinel, and created no configuration files in its isolated environment. |
| Shared C++ gate | `test-aegisub`: 2866 tests from 287 suites, 2843 passed, 23 skipped, zero failed. |
| Native pixels | Eight real final-composition BMP/PNG captures per successful entry run; owned identity, DPI and dimensions are checked. The ordinary portable branch has no pixel-capture claim. |
| Additional generic preferences E2E | The repaired runner passed all thirteen groups in 83.62 and 94.30 seconds with its original 110-second worker deadline and assertions unchanged. The earlier two ten-group timeout runs remain failed artifacts. See the bounded-scene diagnosis in `gacui-preferences-port.md`. |
| Static analysis | Changed entry C++ files were checked using a separate compile database. Existing included-header/readability warnings remain; no owned new modernize/performance warnings were observed. |

The production entry was built with the existing trial-off CMake configuration.
The separate trial entry was compiled and linked against the matching successful
production libraries and resource objects, with its private trial definition and
capture include path; this was not a claim of a fresh full trial dependency-graph
build. Runtime DLLs and exact executable/script hashes are retained with the
validation artifacts. The additional generic fixture was compiled with the current host's complete feature definitions and SDK include paths to avoid stale capability metadata; its runner and assertions were not changed.

CTest can reproduce the registered real-entry scene after the trial executable
has been built:

```powershell
ctest --test-dir build-gacui-entry-trial -C RelWithDebInfo `
  -R '^gacui_entry_persistence_http_smoke$' --output-on-failure
```

Failed runs and bounded CDB diagnostics remain artifacts rather than passing
results. No pre-change counterfactual run was performed, and compilation or old
artifacts are not used as substitutes for the completed behavior runs. Neither
real Discord activity nor Visual Tools is part of that base-entry change.
## Startup observer race found during the regression rerun

The first follow-up real-entry CTest passed twenty-six assertions but failed
portable readiness. The first observed Automation HWND was still visible with
owner zero, the main window was already enabled, and no owner-verified modal had
been recorded. `GuiWindow::ShowModal` clears the native parent and enables the
owner before hiding the modal, so this was a closing-stage sample, not proof of
an invalid startup window. The PowerShell observer introduced in `6134f79ce`
had missed the short owner-bound interval and correctly refused to invent it.

The observer now performs the bounded sampling loop in the existing compiled
native helper. It filters the owned desktop by PID, visibility and window class
before reading window details and samples every millisecond. This removes
PowerShell pipeline work and irrelevant hidden-window reads from the sampling
path. It still rejects a previously unseen modal whose owner is not the actual
main window. Each of exactly two distinct Automation HWNDs must first be seen
with that owner and later disappear; only the unique enabled No document main
window may remain. The five-second readiness limit, remaining 300-second scene
budget, responsiveness check, single close request and five-second exit limit
are retained. No application startup work is suppressed or delayed for the test.

The first compiled-observer full CTest passed all twenty-seven assertions in
34.42 seconds. Its portable record shows two different owner-bound HWNDs,
subsequently closed at 820 and 896 ms, with readiness complete at 896 ms. The
initial observer failure remains a failure artifact, not a pass or an accepted
unverified window. The final rerun passed the complete twenty-seven-assertion entry scene through CTest in 42.52 seconds with the remaining total-scene budget enforced inside the observer as well.
