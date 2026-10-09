# Private-desktop automation

Native GacUI smokes run on a fresh supervisor-owned
`AegisubResizeProbe_...` desktop. The supervisor never calls `SwitchDesktop`, and
SDK IO addresses observed owned window IDs rather than injecting global mouse
or keyboard input.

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
