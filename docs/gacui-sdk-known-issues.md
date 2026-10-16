# GacUI SDK known issues

## UI Automation shutdown misinterprets WM_QUIT

### Decision and scope

Recorded, not repaired locally. The user requested that the SDK remain unchanged
and that this issue be reevaluated after an upstream update. Do not introduce the
Gac SDK into exp, suppress the failure, consume quit as a test workaround, or
report this shutdown boundary as accepted.

`vendor/gacui` is a Gac-only submodule of
<https://github.com/vczh-libraries/Release>. The exp branch does not contain it.
The pinned release is **1.5.0.0**, commit
`1351fc7fba67c467a058023a58abff1d1f4f6a83`. It was imported by the Gac repository
commit `5aac6279f` (`gacui: Upgrade the Windows host to release 1.5.0.0`).

Local upstream history identifies the unchecked dispatcher drains as introduced
by [`be3f6bd7a836b5487b8d9ebae447aebc47562504`](https://github.com/vczh-libraries/Release/commit/be3f6bd7a836b5487b8d9ebae447aebc47562504),
`Publish easy layout and prepare tutorial automation baselines`. Both blame and
`git log -S 'void WindowsUIAutomationDispatcher::Stop()'` identify this commit;
the function is absent from its parent. The locally available `origin/master`
contains the commit. No upstream fetch or SDK modification was performed.

### Root cause

`Import/GacUI.Windows.cpp`, `WindowsUIAutomationDispatcher::Stop`, has two
range-filtered queue drains:

- Lines 15127-15131 filter `UiaIdleMessage`, then interpret `message.lParam` as a
  pointer to an idle request and dereference it.
- Lines 15136-15140 filter `UiaQueueMessage`, then interpret `message.lParam` as a
  pointer to an action and invoke it.

Win32 `PeekMessage` retrieves `WM_QUIT` regardless of the specified message range.
A range filter is therefore not a proof of the payload type. A pending quit with
zero `lParam` enters the first drain and produces a null dereference. The second
drain has the same unchecked message-type boundary, although it was not the
observed crash site.

### Observed trigger and evidence

The complete Automation macro diagnostic run reached fifteen cases, including
real success/Undo/Redo, cancellation/error rollback and empty-style cases. A
subsequent F10 capture reached the existing five-second GPU-readback deadline
and raised `Timed out waiting for owned-window GPU readback`.

The application loop then unwound. Destruction of the fixture's main native
window posted quit through `WM_DESTROY` (`GacUI.Windows.cpp:2015-2044`). No
application loop remained to consume that new quit. Renderer teardown called
UI Automation listener/context/dispatcher Stop (`2992-2995`, `15165-15179`,
`17229-17246`), which misinterpreted it as an idle request and entered WER.

Evidence is retained under:

`build-gacui/artifacts/automation-resume-diagnostic/gacui-automation-http-6923433e79884f94bb10001ea3f10d13/`

- `fixture-error.json` and `fixture-result.txt`: original GPU-readback failure.
- `result.json`: fifteen completed cases followed by failure, not a passing suite.
- `failure-stack.log`: the UI thread in WER with
  `WindowsUIAutomationDispatcher::Stop+0x85` on its original failure stack.
- `failure.dmp`: small live-attach snapshot of the failed process.
- `sdk-stop-locals.log`: CDB inspection with the then-matching binary/PDB.

CDB frame/local evidence:

```text
~0s
.frame /r 0xb
dv /t

WindowsUIAutomationDispatcher::Stop+0x85
mov rcx,qword ptr [rbx+8]
rbx = 0
message = {msg=0x12 wp=0x0 lp=0x0}
request = 0
```

`0x12` is `WM_QUIT`. This identifies the bad payload dynamically, rather than
attributing all subsequent failures to graphics. The snapshot was obtained by
live attach after failure: its latest exception record is the debugger's attach
breakpoint, not an original second-chance AV record. The WER stack, frame,
registers and locals provide the evidence above. The original graphics timeout
was recorded independently; this SDK diagnosis does not establish its driver
root cause.

The owned fixture used an inactive private desktop, isolated profile and SDK
clipboard substitution. CDB attached only to that fixture. No input desktop
switch, global mouse/keyboard input, GPU reset or driver setting change was used.

### HTTP ownership is a separate boundary

Stopping the HTTP service before destruction of the windows it serves is a
reasonable ownership order, but **not a fix for this crash**. The HTTP stop
function only stops/deletes the server. The renderer owns the UI Automation
listener, and its later Stop can still retrieve the pending quit.

An ownership cleanup must also consider pending HTTP callbacks waiting for the
UI thread; moving a blocking join alone is not proof of safe exceptional exit.
Do not use a scope-order-only change to claim the dispatcher issue is repaired.

### Future upstream acceptance

Review both queue drains in a newer upstream version. A correct repair must
identify the message type before interpreting its payload, preserve quit and its
exit code, and avoid immediately reposting quit inside the same PeekMessage
loop, which would create an unbounded loop. Dispatcher cleanup must still finish
and signal its actual pending requests.

After upgrading, repeat the actual capture-error teardown and parameter nested
loop terminal-quit scenarios, require bounded normal termination, and verify
that cancelled parameter execution does not publish subtitle edits or history.
Normal Manager/parameter passes alone do not cover this boundary. Keep the
original artifacts and report new runs separately; no deadline increase or
assertion weakening should be needed to accept the SDK fix.

## Retired composited probe generated overlay

The old `AegisubGacCompositedGLProbe` has a separate generated-overlay problem.
It remains outside the audio-display preferences scope. The current production
`AegisubGac` target is the build and acceptance target; no SDK or old probe
overlay repair is included in this round.

## Stock file picker absolute input in a remembered directory

Recorded during advanced media acceptance, with the SDK unchanged. At the
pinned SDK commit `1351fc7fba67c467a058023a58abff1d1f4f6a83`,
`Import/GacUI.cpp:55386` parses display strings without resolving paths, and
`FileDialogViewModel::TryConfirm` at line 55412 resolves every selected name
with `wd / path`. The unconditional join is present since
`f1a46d0fe15a0f33f715ebea18f3fb8393cf59ae` (`Update release`). Windows
`ConcatPath`, `Import/VlppOS.Windows.cpp:53`, appends the raw name unless the
current folder is the SDK root.

After the first audio open remembers its directory, entering another absolute
filename appends it to that directory. The captured 143-character directory
and 153-character absolute filename form a path beyond the Windows SDK
`MAX_PATH` check; `FilePath::Initialize` throws `The path is illegal.` The
workspace error handler then tries to show a notification while the original
file dialog still disables its owner, producing the secondary
`GuiWindow::ShowModal ... The owner should not have been disabled.` assertion.
CDB confirmed the nested file-dialog and notification call stacks. The fixture
now retains the original SDK exception before notification dispatch.

Reproduction evidence is retained under
`build-gacui/artifacts/advanced-media-preferences/`
`gacui-preferences-http-09a4efe3e4a04a46ae8122a7022044db`:
`AdvancedMediaNativePickerReady3.json`, `workspace-native-errors.jsonl`, and
`fixture-result.txt`. CDB logs and diagnostic-only runner copies remain under
`build-gacui/artifacts/advanced-media-debug`.

The project-local `GacuiAsyncDelay.cmake` adaptation now resolves FileDialog
selection input with the Windows `std::filesystem::path` root-name and
root-directory rules before constructing an SDK `FilePath`. Fully-qualified
input replaces the remembered directory; ordinary relative input remains based
on it. The SDK represents a drive-root directory as `C:` after trimming its
separator, so the adapter first restores only that already-resolved left-hand
directory to `C:\`. It does not rewrite drive-relative user input on the right.
This does not change the SDK's global relative-only `operator/` or modify
the pinned/generated vendor source. The source fingerprint and exact-once
snippet checks still guard the build-local patched copy.

The advanced-media acceptance scene deliberately supplies absolute filenames on
first open and on the audio reopen after observing the remembered non-root
media directory. The video reopen retains a relative filename. It independently
checks the raw input/folder resolution against the generated media, records it
in `AdvancedMediaNativePickerReady<n>.json`, and keeps the real provider
replacement, buffer telemetry, editor draft and restart checks. This is the
regression scenario, not a basename workaround.

The adaptation only repairs selection resolution. It does not extend the pinned
`VlppOS.Windows.cpp` path initializer's `MAX_PATH` buffer or its handling of UNC
and device paths: that initializer still prepends the process directory to
non-drive-letter paths. UNC/device-share opening is therefore not claimed as
supported by this fix. The notification owner/lifecycle failure is a separate
host issue and must be verified independently of successful media opening.

The fixture retains basename observations for existing callers and separately
records `file_full_paths`, `process_directory` and `drive_relative_probe` for
path-resolution acceptance. The optional advanced-media drive-root scene uses
`AEGISUB_GACUI_DRIVE_ROOT_FIXTURE` only with an explicitly isolated temporary
`subst` drive. Its native process works in a nested directory of that drive,
navigates the real picker to the drive root, enters `root-fixture.mkv`, and
checks the SDK's actual returned full path against the root file. The native
working directory and independently observed drive-relative probe must differ
from the selected root. No persistent file is placed in a real volume root;
the drive mapping is removed and its backing files remain as build artifacts.

## Notification owner and lifetime adaptation

The Gac host's notification sink now resolves an open, enabled, unblocked
window in the bound window's actual native modal-parent chain. It never chooses
an unrelated application window or forcibly enables a disabled owner. A
notification during the SDK opening transition (after owner disable but before
child parenting/show) waits for actual window lifecycle events, then rechecks
readiness before display. A still-open picker in its close callback is a valid
nested owner; this is not treated as a fictitious hidden-window phase.

Pending delivery owns one set of event subscriptions per actual notification,
not a timer/retry loop. Wake and destruction callbacks only coalesce a queued
cleanup/delivery task. They do not synchronously detach a currently executing
`GuiGraphicsEvent` node: the pinned event dispatcher reads that node's `next`
after callback return. Destruction flags prevent touching native event hosts
which are already tearing down, independently of the later SDK disposed flag.
The notification sink captures its bound window's disposed flag at construction,
so even a caller-supplied lifetime which outlives that window cannot dispatch
through a stale window pointer.

This does not change the SDK global event dispatcher or modal-close ordering,
and does not claim that posting escapes every possible foreign observer's
nested event loop. The scoped native scenarios cover the existing host path:

- `NotificationOpeningTransitionDefersUntilOwnerRestored`
- `NotificationLivePickerOwnerPreservesOriginalError`
- `NotificationCloseCallbackUsesCurrentModalOwner`
- `NotificationInitiallyDisposedOwnerDoesNotDispatch`
- `NotificationHiddenDeferredOwnerDestroyedDoesNotDispatch`

Run the focused real native fixture (using the normal resource locks):

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/notification-owner `
  -Backup -NotificationOwner -Port 8995
```

The focused result records `scope=notification-owner-only` and
`remaining_backup_workflow=not-run`; it is not a full Backup pass. It retains the
original workspace exception before dispatch, actual native-parent ownership,
blocking/restoration state and normal process exit. The destruction case starts
with a native-alive hidden owner, enters deferred delivery, destroys that native
window, and checks cancellation after queued cleanup. It is not a claim that a
disabled modal owner was destroyed while its child was still active. Disabled
owner deferral/restoration is separately covered by the real opening transition.

The normal `-Backup` run retains its subsequent workflow and deadlines. Two
initial full runs failed around an external-reload prompt during the driver's
source rewrite; both failed artifacts are retained. Source review established
that the original invalid layer/margin draft deliberately defers external-change
prompts. The driver now makes a legal body-only dirty edit, writes the same
SECOND source, verifies the existing exact dirty-reload prompt, declines it and
checks the complete dirty snapshot before establishing the original invalid
draft and continuing the original reopen/backup assertions. Declining records
that exact external snapshot, preventing a duplicate prompt from racing the
invalid draft. No external-change production code, deadline or subsequent
assertion was changed. A single strict full rerun passed all 19 groups with
normal process exit; the focused five-case report remains separately scoped.
