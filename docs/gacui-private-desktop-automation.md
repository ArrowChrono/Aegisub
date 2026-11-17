# Private-desktop automation

Native GacUI smokes run on a fresh supervisor-owned
`AegisubResizeProbe_...` desktop. The supervisor never calls `SwitchDesktop`, and
SDK IO addresses observed owned window IDs rather than injecting global mouse
or keyboard input.

A private desktop does not isolate physical audio devices or the system clipboard. The test-only `SilentPlayer` and `MemoryRowClipboard` provide the existing injection boundaries without changing the playback state machine. In trial `AegisubGac` launches with `--automation-port`, the entry selects these services and the stock fake clipboard; ordinary launches keep their production services. The entry checks the non-input desktop before window creation and again before starting HTTP. `Entry-Start` validates the actual PID/thread/UOI receipt and retains a separate copy for each normal process lifetime. The restart workflow does not exercise physical playback, row-copy commands, IME or the real clipboard.

Successful CLI document startup uses the existing exact three-Automation-modal contract, unlike the blank-startup pair. An expected native error is acknowledged only through the verified owned dialog, then fresh Controls must bind the original main HWND before resize or later input. Reports retain failed fixture runs rather than resetting their budgets.

The existing localhost HTTP route is used under the user-approved local-network conditions. That is a usage assumption, not proof that the SDK HTTP.sys prefix binds only to loopback; interface binding and external inaccessibility remain unverified. No machine-wide HTTP/firewall changes are part of this workflow.

The guard queries the current thread's borrowed desktop handle with the public
`GetUserObjectInformationW(..., UOI_IO, ...)` API. It requires the supervisor
name prefix, successful query and `receives_input == FALSE`. The output starts
as TRUE, and any API failure still rejects the run. It does not open the input
desktop, which can be protected by Winlogon's ACL when the session is locked.
This preserves the safety purpose without depending on access to that object.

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

When `AEGISUB_GACUI_RUNTIME_FAILURE_DEBUGGER` names a debugger executable, the
scenario ends 15 seconds before the supervisor deadline: eight seconds are
reserved for failure collection and seven for cleanup. Without a debugger, only
the seven-second cleanup reservation is deducted. Target cleanup ends two
seconds before the original deadline, leaving the supervisor its final output
drain and fallback termination interval. Cleanup waits never add time beyond
that deadline.

Collection revalidates the owned PID, executable and creation time immediately
before attaching. It records all-thread stacks and a minidump, explicitly detaches,
and requires completed output, a successful dump and a detach receipt before
reporting a completed capture. Malformed debugger images are rejected through
`PEReader` before entering the OS loader. Collector and cleanup errors remain
secondary to the original scenario failure. `runtime-budget.json`,
`failure-debugger.json` and `runtime-cleanup.json` record phase deadlines,
completion and the live debugger state observed before target termination.

The focused Windows regression uses owned blocked processes with hidden native
windows, not application GUI workflows. It requires PowerShell 7, an existing
`cdb.exe` and the Windows .NET Framework compiler; it installs nothing. Run
from the repository root with a new artifact directory:

```powershell
pwsh -NoProfile -File tests/smoke/test-gacui-runtime-deadlines.ps1 -ArtifactsRoot artifacts/runtime-deadline-check
```

Use `-Cases ImageValidation` for the non-process image guard checks only.
