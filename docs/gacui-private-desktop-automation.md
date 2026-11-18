# Private-desktop automation

Native GacUI smokes run on a fresh supervisor-owned
`AegisubResizeProbe_...` desktop. The supervisor never calls `SwitchDesktop`, and
SDK IO addresses observed owned window IDs rather than injecting global mouse
or keyboard input.

A private desktop does not isolate audio devices or the system clipboard. The
workspace and media-command fixtures inject the shared test-only `SilentPlayer`
from `tests/smoke/gacui_test_services.h`; source loading and the playback state
machine still run, but no audio device is opened by the player. Each workspace
constructor in the workspace fixture also receives an in-memory row clipboard.
Both fixtures substitute the stock text/image clipboard with GacUI
`FakeClipboardService` before creating their windows. The row clipboard and
stock control clipboard are different boundaries and must both be isolated.
The trial `AegisubGac` entry also selects these player and row-clipboard
substitutions when `--automation-port` is present; normal builds and launches
without that option retain their production services. The entry checks the
non-input desktop before creating its window and again before starting HTTP,
and writes its receipt under the profile artifacts directory. `Entry-Start`
checks the current PID and retains a separate receipt for each launch phase.
The single-document completion startup workflow has exercised four normal trial-entry
lifetimes with matching per-phase PID/UOI_IO receipts, plus CLI rejection, editing,
saving and recovery. Its evidence is bound to the entry-startup patch and binary,
not to later product changes. It does not exercise playback or row-copy commands,
so this wiring and startup pass are not dynamic proof of those substitution paths.
Audit their side effects and retain the same entry guards before running them. In particular, the SDK HTTP.sys `localhost` URL prefix routes by
Host header, not by listening interface, and the current public start API has no
peer-address filter. Loopback-only binding remains unverified. The completion run is authorized to
use the existing HTTP route from local clients under the user-approved local
network conditions; that is an environment/usage assumption, not proof of SDK
interface binding or external inaccessibility. Do not change machine-wide
HTTP/firewall settings to seek a passing result.

The guard queries the current thread's borrowed desktop handle with the public
`GetUserObjectInformationW(..., UOI_IO, ...)` API. It requires the supervisor
name prefix, successful query and `receives_input == FALSE`. The output starts
as TRUE, and any API failure still rejects the run. It does not open the input
desktop, which can be protected by Winlogon's ACL when the session is locked.
This preserves the safety purpose without depending on access to that object.
The owned-IO helper records the successful non-input query in
`desktop-isolation.tsv`, then checks the actual target HWND, process, UI thread
and native owner before every IO command. `owned-window-io.tsv` records the
validated window identities for that fixture process. Neither file replaces the
live checks, expected scenario inventory, supervisor result or teardown proof.

The historical single-document combined restart receipt is bound to its recorded source and binaries, not to later workspace readiness or full-family acceptance. That scene reuses these guards and one profile across four normal process lifetimes. Its final scoped source has complete current-draw, saved-byte and per-lifetime PID/UOI receipts. The restore-only counterfactual fails the intended source assertion with a clean enabled primary and a drawn video; restoring the exact correct bytes and rebuilding returns the same scene to green. Earlier startup/header/report-helper failures remain retained and counted; they are not reclassified as behavioral reds. The cumulative budget is 11 of 12 actual runs, with all other scenario budgets unchanged. Native error acknowledgement is followed by fresh Controls binding to the original main HWND before resize or more input.

The proof is instantaneous, not permission to switch a test desktop into the
interactive session. Rendering/device failures remain failures; an unavailable
or black image is not visual acceptance. No lock/unlock action is automated.

The video HTTP fixture records the actual query in `desktop-isolation.json` and
bounded shutdown milestones in `shutdown-stages.txt`. Screenshots read the owned
window's completed Direct2D composition before its DISCARD swapchain presents,
not pixels from the user's input desktop.

A query-only negative probe also exercised the real guard on a non-probe desktop
that was receiving input. It rejected that desktop before any IO command:
`build-gacui/desktop-proof/guard-negative-result.json`.
Positive native scene artifacts record `UOI_IO`, `receives_input: false` and no
global input. These facts do not claim coverage of every disconnected-session,
driver or DPI combination.

API contracts:
- [GetUserObjectInformationW](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-getuserobjectinformationw)
- [GetThreadDesktop](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-getthreaddesktop)
- [Desktops](https://learn.microsoft.com/en-us/windows/win32/winstation/desktops)

## Runtime smoke deadline and failure capture

The runtime smoke supervisor establishes one monotonic deadline before preparing
its isolated worker. Preparation, the scenario wait, workspace UIA observation,
and Motion reload all consume that same deadline; none restarts a relative
scenario timeout. The requested total timeout and scenario assertions stay unchanged.

For the full `editor` suite, the supervisor checks that the longest recovery
fixture path, including the generated run directory, fits the legacy Windows
limit of 259 characters before creating the run directory. If the path is too
long, pass a shorter `-ArtifactsRoot` as indicated in the error.

When `AEGISUB_GACUI_RUNTIME_FAILURE_DEBUGGER` names a debugger executable, the
scenario ends 15 seconds before the supervisor deadline: eight seconds are
reserved for failure collection and seven for cleanup. Without a debugger, only
the seven-second cleanup reservation is deducted. Target cleanup ends two
seconds before the original deadline, leaving the supervisor its final output
drain and fallback termination interval. Cleanup waits never add time beyond
that deadline.

Collection records an empty window list when the private desktop is empty and
reports Win32 enumeration errors. It revalidates the owned PID, executable and
creation time immediately before attaching. It records all-thread stacks and a
minidump, explicitly detaches, and requires completed output, a successful dump
and a detach receipt before reporting a completed capture. Malformed debugger
images are rejected through `PEReader` before entering the OS loader. Collector
and cleanup errors remain secondary to the original scenario failure. `runtime-budget.json`,
`failure-debugger.json` and `runtime-cleanup.json` record phase deadlines,
completion and the live debugger state observed before target termination.

The focused Windows regression uses owned blocked processes on private desktops,
with both hidden native windows and an empty desktop. It requires PowerShell 7,
an existing `cdb.exe` and the Windows .NET Framework compiler. Run the following
command from the repository root with a new artifact directory.

```powershell
pwsh -NoProfile -File tests/smoke/test-gacui-runtime-deadlines.ps1 -ArtifactsRoot artifacts/runtime-deadline-check
```

Use `-Cases WindowlessCapture` to test an empty desktop, or `-Cases ImageValidation`
to check debugger image validation without starting a target process.
