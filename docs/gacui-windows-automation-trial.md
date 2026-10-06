# Opt-in WindowsAutomationService trial

This experimental fixture exercises the actual GacUI WindowsAutomationService,
not Windows UI Automation. It is disabled by default and does not enable an HTTP
listener in the production application.

With the normal GacUI host and smoke configuration, enable
`AEGISUB_GACUI_AUTOMATION_TRIAL=ON`, then build
`gacui-windows-automation-smoke`. Run from the repository root:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-windows-automation-smoke.ps1 `
  -Executable build-dir/RelWithDebInfo/gacui-windows-automation-smoke.exe `
  -ArtifactsRoot build-dir/artifacts -Transport http -Port 8888
pwsh -NoProfile -File tests/smoke/run-gacui-windows-automation-smoke.ps1 `
  -Executable build-dir/RelWithDebInfo/gacui-windows-automation-smoke.exe `
  -ArtifactsRoot build-dir/artifacts -Transport direct
```

HTTP requires an already usable HTTP.sys localhost URL registration for
`http://localhost:8888/Automation/AegisubColourFixture/`. The trial does not
create URLACLs, change permissions/firewall rules, or elevate. URL registration failure records `prerequisite_missing` and fails the run;
other startup failures retain their actual reason as failures. Direct-service
success is independent evidence, never an HTTP success or an automatic fallback.
Each mode starts a separate fixture process.

The SDK HTTP service is unauthenticated. A localhost URL prefix is not a proven
network security boundary; keep this listener confined to the dedicated local
test executable and do not enable it in a production application.

## Scenario and evidence

The fixture uses the production ColorPickerDialog and a fixture-only owner
button. All interactions are dispatched through the installed
WindowsAutomationService. HTTP forwards raw UTF-8 commands with the required
`Content-Type: application/json; charset=utf8`; the command body is not a JSON
string. The local HTTP client bypasses proxies only for this fixed localhost
endpoint and decodes response bytes explicitly as UTF-8 because .NET does not
recognize the SDK's `utf8` charset alias. Direct mode forwards the same commands through a bounded file mailbox
to that same service. Neither mode directly sets a control value.

The driver saves actual control-tree dumps and obtains each native window ID
from its unique window title. Every click also requires an associated-control
composition in the actual tree whose bounds exactly match the observed target
control bounds. IDs are reacquired between interactions; commands
are single-flight. `Queued` means accepted, not completed. Subsequent tree reads
and actual fixture-state observations establish completion before proceeding.
The fixture publishes actual control centers, the open dialog's
ColorPickerDialog::GetColor() (or committed color once closed), committed color,
and completed-callback counts. This observation is explicitly
separate from the control tree; it does not pretend that the tree exposes input
values. Existing owned-window CaptureWindow supplies rendered BMP evidence.

The representative scenario edits RGB channels, checks that ASS BGR input
preserves alpha, edits independent ASS alpha, cancels without changing the
committed color, reopens, accepts a different BGR/alpha pair once, and exits the
owner through normal `!Exit` IO. Exactly two completed callbacks, one cancel,
and one committed-color update are required. This is **not** a claim about
SubtitleDocument transactions, editor undo/redo, or persistence; the existing
color-picker native suite covers those behaviors.

The supervisor reuses the repository private inactive desktop helper and an
isolated profile. It never switches desktops, sends global input, or accesses
the real clipboard. The fixture plugin substitutes mandatory process-local
clipboard and owned automation services during Load, depending on
Custom_DefaultSkinPlugin. Load does not request either service; GuiMain checks
their identities after Utilities initialization.

Requests and observation waits have five-second limits; the worker reserves
shutdown time within the ninety-second total supervisor limit. Timed-out process
trees are terminated and never count as a normal exit. Before teardown, fixture
tasks are drained and the HTTP listener is stopped only after successful Start.
Repeated Start is not treated as idempotent. Failed HTTP construction is not
retried in the same process because the release implementation lacks complete
constructor-failure ownership.

Each run saves `supervisor.json`, `result.json`, `requests.jsonl`, raw response
files, `stage-*-state.json`, `stage-*.bmp`, and `fixture-result.txt`. Results must
be evaluated against those newly generated artifacts, not compilation or an old
run. Imported-library experiment builds must additionally record the actual
source/resource revision and immutable library hashes; a fixture checkout's
revision alone does not identify externally built production objects.

Live observation uses immutable, fixed-width numbered `state-*.json` snapshots.
The single writer closes each temporary file before publishing it under a new,
previously unused name. The reader selects only the latest completed `.json`,
never `.tmp`. Observations are published when their values change; no existing
published file is replaced. `state.json` is written only after the scenario as a
compatible last-observed summary, without rereading destroyed native windows.

The original mutable `state.tmp` replacement could fail while a normal reader
held the destination, even with FileShare.Delete. A bounded Windows NTFS probe
reproduced MoveFileEx replacement error 5 with the temporary file already closed
and a reader explicitly sharing read/write/delete. The original observed trial
failure did not record its numeric Win32 code; it must not be relabeled as a
captured error 5. Immutable publication removes that replacement/reader failure
window rather than adding retry or weakening the five-second observation limit.

The representative scenario passed through both HTTP and direct service on the
1.5.0.0 baseline, first with a frozen-library experiment build and then with the
normally configured test target. Each run issued 26 real control-tree reads and
26 IO requests and required exit code zero. This does not imply native Windows
clipboard coverage; that independent suite has a separate window-station
permission prerequisite.
