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

The E2E drives the actual AegisubGac main window and its process-specific HTTP
route. It does not claim true Discord integration or Visual Tools support.
Validation results are retained in the bounded runner report and supervisor record.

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
## Recorded validation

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
real Discord activity nor Visual Tools is part of this change.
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
