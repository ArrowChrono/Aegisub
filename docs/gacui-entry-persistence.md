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
`c0e1ea1cc`. The initial eleven-case extension is recorded in `2471fe711`; the
current test-only follow-up adds edited-filename Save As cancellation and retry.
Neither establishes a new product defect or changes the earlier enabled-state
defect history in `1f481f5e44`.

Process A opens a multi-event ASS and real generated video, starts an old-directory
spell checker, applies dictionary/editor-height/renderer preferences, cancels a
later draft and proves continued old-engine traversal. A native Drag commits one
transaction. After its Undo/Redo, the scene edits the native Save As filename
and cancels, continues Unicode editing, and checks another Undo/Redo while the
visual result remains unsaved. A retried Save As persists both edits; two
Undos and two Redos traverse the saved checkpoint without changing disk bytes.
Process A exits normally. Process B reuses the same isolated
profile, opens the saved ASS, consumes libplacebo at construction time and the
new dictionary in a fresh spell-check session, then reopens the ASS, continues
Unicode editing and performs Undo/Redo and ordinary Save before normal exit.
The exact thirteen ordered assertions and their limits are recorded in
[workflow acceptance](gacui-workflow-acceptance.md).

### Edited-filename cancellation and retry

Before the first successful Save As, the real native picker changes `input.ass`
to the nonexistent `cancelled visual Ω😀.ass`. The helper validates the owned
dialog, original main-window owner and filename Edit control, then performs one
bounded `WM_GETTEXT` read into a fixed 32,768-unit UTF-16 buffer. The read is
limited to one second; a result filling its available text capacity or a mismatch
between the returned count and string length is rejected. There is no separate
length-query/read interval and no retry before the changed filename is accepted
as evidence.
After native Cancel, that dialog must close and the same original main owner
must be visible and enabled within the existing five-second limit.

The fresh workflow observation compares the complete document JSON, including
path, revisions, dirty/history flags and bookmark, with its pre-dialog state.
The same native owner, source generation, frame revision and actual-drawn image
must survive with no pointer capture or visual interaction pending. The
cancelled candidate and retry destination must remain absent, and the original
ASS bytes must remain untouched.

Native typing appends ` Ж😀`; one Undo restores the still-dirty visual result,
not a clean checkpoint, and one Redo restores the edit. Retrying Save As saves
that complete body. The subsequent two-Undo/two-Redo traversal verifies both
the original visual content and the intermediate visual-only edit as well as
the clean saved result, retaining the prior visual/history coverage. Process B
must reopen the post-cancel text and still consume the persisted renderer and
dictionary, then append its existing ` Ω😀` suffix. Independent UTF-16 end
bookmarks relative to the serialized `MMMM` prefix are `prefix + 35` before
cancellation, `prefix + 39` after process A's edit and `prefix + 43` after
process B's edit. The cancelled candidate remains absent through final exit.

This closes the combined edited-filename cancellation path only. It does not
exercise overwrite confirmation/cancellation, a real write failure, an external
conflict or crash recovery, and it does not change product C++.

### Reproduction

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

### Current cancellation/retry validation record

The first current Windows x64 `RelWithDebInfo` direct run passed all thirteen
exact ordered cases in 40.876 seconds, with an empty failures array and two
distinct zero-exit `AegisubGac` processes. Its artifacts are retained in
`build-gacui-preferences-validation/artifacts/entry-cancel-retry/gacui-entry-persistence-ee0d7c5c07744118ba38f6e2d37c58ea-profile Ω space`.
`first-edited-cancel-picker.json` records the original `input.ass`, exact changed
Unicode filename readback, closed dialog and same restored visible/enabled main
owner. Ordered case JSON, workflow observations, native captures and saved ASS
snapshots retain the cancellation, post-cancel edit and retried checkpoint
evidence. Four native captures were inspected: cancellation retains the unchanged
visual result and dirty `input.ass*`; continued typing shows ` Ж😀` while still
dirty; process B opens the clean saved ` Ж😀` result; its final save contains
` Ж😀 Ω😀`. The picker proof records the original disabled owner becoming the
same enabled HWND after Cancel. These are native-capture inspection and owned
window evidence, not cross-renderer byte equivalence.

Independent review then identified a theoretical prefix-truncation race in the
initial helper's separate filename-length query and text read. The helper now
uses the single fixed-capacity read described above; this was not a reproduced
runtime failure or product defect, and no retry or deadline was added. The
40.876-second pass remains evidence for the initial helper version. The
final-helper run passed all thirteen exact ordered cases in 39.787 seconds, with
both distinct entry processes exiting 0, an empty failures array and normal UIA
helper shutdown. Its retained directory is
`build-gacui-preferences-validation/artifacts/entry-cancel-retry-final/gacui-entry-persistence-000a5c00e4864b6c88a95fa64af3b649-profile Ω space`.
The four corresponding native captures from this final run were also inspected;
they confirm the same dirty/cancelled, post-cancel, reopened and final-save
outcomes described above. `verified-summary.json` binds the exact case list,
native filename/owner evidence, shared profile, binary and key script hashes.
These two runs exercised different helper revisions, not repeated attempts to
obtain a pass for an unchanged version. No runtime failure occurred in this batch.

Current-source related regressions passed through CTest:

- `gacui_runtime_smoke`: all 17 ordered cases, including native Save cancellation
  and overwrite rejection/cancellation/confirmation.
- `gacui_editor_smoke`: all 33 ordered cases, including
  `ModelFailedSaveRetainsPathDirtyHistoryAndSourceBytes`,
  `EditorFailedCloseSavePreservesUnsavedAndExternalData` and
  `EditorSaveAsCancelAndRecoveryPreserveCurrentDocument`.
- `gacui_workspace_smoke`: all 52 ordered cases. These three native suites passed
  3/3 in 40.580 seconds; complete inventories and supervisor records are retained
  in `build-gacui/saveas-cancel-retry-native-regression.verified.json` and the
  adjacent log/JUnit files.
- `gacui_entry_persistence_http_smoke`: 1/1 in 58.81 seconds, with 31 assertions
  and 13 expected CLI rejection records. The validation build retains
  `entry-cancel-retry-baseline.log` and `entry-cancel-retry-baseline.xml`.

The actual entry and affected smoke targets were rebuilt with their existing
configurations. This batch changes tests and documentation, not product C++ or
vendor code; it has no new full C++ gate result.

### Prior initial real-entry batch: `2471fe711`

That batch's final Windows x64 `RelWithDebInfo` direct run passed all eleven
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
All failed runs remain evidence; no product defect was confirmed in that batch.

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

That batch's trial-off `AegisubGac` and `gacui-workspace-smoke` build completed
with exit 0. The fresh `gacui_workspace_smoke` CTest passed 1/1 in 33.725 seconds,
with all 52 exact ordered PASS markers, no SKIP markers and worker exit 0.
Its verification record is
`build-gacui/entry-visual-workflow-trial-off-workspace.verified.json`; the complete
case output is retained in
`build-gacui/artifacts/gacui-workspace-fee1882d4b9f4ada9eb497eba69fe800/workspace-result.txt`.
Related regressions for that batch passed 4/4 through CTest in 83.68 seconds:
`gacui_entry_persistence_http_smoke`, `gacui_spell_checker_http_smoke`,
`gacui_dictionary_preferences_http_smoke` and
`gacui_preferences_dictionary_process_e2e`. Their complete output and JUnit
report are retained as `entry-visual-related-regressions.log` and
`entry-visual-related-regressions.xml` in the validation build directory.
The fresh base-entry report contains 31 unique assertions and its 13 expected
CLI rejection records; those records are not failed test cases.
That batch's full C++ gate records 2,889 discovered cases, 2,867 passed, 22 skipped
and zero failures in
`build-dir/artifacts/entry-visual-workflow-cpp-final`. This gate is separate from
the historical base-entry C++ result below and is not a fresh run for the
cancellation/retry follow-up. The eleven-case batch covered normal
shutdown/restart but not Save As cancellation; the new thirteen-case scope above
adds only edited-filename cancellation and retry. Write failures, external
conflicts, detached-host restart, additional visual tools and automatic ASS
highlighting remain outside that scope.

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
