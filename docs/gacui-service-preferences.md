# Gac service preferences: consumer boundaries

## Baseline and scope

The independent service-preferences topic starts at `979793cccf23d01be2491f5fbe9bd92ec39849ec` on `agent/gac-service-preferences`. Its ancestry contains the native video keyframe tracker change `469876d01` and the audio overlay font consumer change `979793ccc`. Historical acceptance from another checkout is not a result for this topic.

Only Live Debug has an existing shared service and Lua invocation consumer that can be connected without introducing a new IDE or replacing the updater. The related native Preferences rows keep their stable identities `preview180..182`. General startup update checking (`preview000`) and Lua Workspace (`preview183..187`) remain read-only; saving their configuration would not implement them.

## Live Debug entry and activation

The native Automation menu owns `am/debug/toggle`, with checked listener state and a loopback host/port caption. It uses the existing `AutomationDebugService`, not the HTTP test driver. It does not enable a listener at application startup, publish tokens in status/menu text, change binding addresses, or change authentication defaults. Busy automation, blocked editor commands, media opening and owned video dialogs retain their existing guards.

The application lifetime already creates and destroys the service (`src/app_runtime_facilities.cpp`, `InitializeRuntimeOptionalFacilities` / `CleanupRuntimeOptionalFacilities`). `AutomationSession::RunMacro` calls the shared Lua macro implementation; `PrepareLuaDebugSession` in `src/auto4_lua.cpp` attaches the same service only after the remote client is configured. This is an external DAP debug connection, not a new built-in Lua debugger UI.

| Preferences row | Existing key | Consumer and timing |
| --- | --- | --- |
| Listen port, 0 = auto | `Automation/Debug/Listen Port` | Integer 0..65535; read by `LoadListenerConfig` on the next disabled-to-enabled listener transition |
| Require attach token | `Automation/Debug/Require Token` | Existing authentication policy, default true; next listener start |
| Attach token, blank = auto-generate | `Automation/Debug/Token` | Existing configured/generated credential policy; next listener start |

Apply and OK write only the existing options. A running listener keeps its original address and credential until explicitly stopped and started; connected clients are not silently disconnected by Preferences. Cancel discards pending edits. Confirmed Restore retains the existing global reset-of-editable-options semantics, rather than introducing a debug-only reset. Invalid port text stays visible and blocks acceptance; it is not silently normalized by the form.

The token editor is password-rendered and remains stored in the existing profile configuration format. Turning the authentication requirement off disables token editing but does not erase an existing configured token. The acceptance scene never starts a listener without authentication. For a usable external connection, set a known private attach token before enabling the listener; the automatically generated token is not exposed by this topic's menu. A secure connection-details/copy action is not added here.

The opt-in Windows HTTP AutomationService is a distinct native UI test transport. Its upstream composition dump includes the document behind a password-rendered textbox. Consequently the dedicated test scene must omit password-bearing compositions before retaining any HTTP response, must not log IO/DAP request payloads, and must scrub transient test credentials from retained profiles on both normal completion and supervisor failure. Production builds without the trial do not start this HTTP service.

## General startup update checking: not implemented

At this baseline the checker is compiled only inside `AEGISUB_BUILD_WX_HOST` / `WITH_UPDATE_CHECKER` (`CMakeLists.txt`, updater target block). `src/gui_wx_runtime_entry_host.cpp` performs the startup call and first-run policy prompt. `src/dialog_version_check.cpp` owns both the transport/parser and `wxGetApp` / `VersionCheckerResultDialog` result delivery. Gac `main.cpp` does not invoke that checker.

A safe Gac implementation therefore needs an exp-owned, host-neutral checker contract preserving the trusted endpoint and release/revision filtering, bounded connect/read/response limits, cancellation/shutdown and UI-lifetime-safe completion. It then needs a native manual operation and result/error UI before startup/Preferences wiring, with deterministic local fixtures for current/no-update/malformed/network-failure responses. No updater network request, download, execution or installation was performed in this topic. The existing unbounded transport is not copied into a second frontend.

## Lua Workspace: not implemented

The reusable `src/automation/lua_language_server.cpp` and `lua_language_server_process.cpp` backend classes do not by themselves create a Gac Workspace. The current owner is the wx `LuaWorkspaceFrame` / `LuaWorkspaceLanguage`: it mounts Scintilla source editors, subscribes to workspace options, drives language requests/status/diagnostics, and tears down the connection/process. `LuaWorkspaceFrame::ApplyEditorOptions` consumes wrap and font preferences for those Lua editors, not the ASS text editor.

Required Gac prerequisites are a real Lua document/source-editor operation, its owner and dirty/close semantics, editor wrap/font consumers, and a host adapter owning observable LuaLS start/connect/reconfigure/error/close behavior. Existing wx language-settings E2E is reference evidence only, not Gac validation. Enable LuaLS, directory, wrap, font face and font size remain unimplemented in this Gac host; no global LuaLS dependency was installed, no enabled-value test stands in for a process, and no ASS syntax/completion/IME or Visual Tools code was changed.

## Reproduction and current acceptance

Run commands from the repository root, with independent build/profile/artifact directories and a finite wait on `Local\AegisubGacPreferencesBuild` for compilation/linking and `Local\AegisubGacPreferencesNativeE2E` for native UI execution. Use Windows RelWithDebInfo. The full existing `test-aegisub` target requires the wx host to be enabled in the isolated validation configuration; this does not replace the Gac entry under test.

The affected build completed for `AegisubGac`, `gacui-preferences-http-smoke`, `gacui-discord-ipc-peer`, `gacui-preferences-options-e2e` and `gtest-run` in the isolated Windows RelWithDebInfo configuration. The full existing `test-aegisub` target exited 0: 2728 tests, 2682 passed, 46 skipped, 0 failures (`build-service/artifacts/full-cpp.xml` and `full-cpp-process.json`). Optional drawing/media/rendering runtimes account for most skips; skips are not passes. The separate CTest `gacui_preferences_options_process_e2e` passed with 0 failures/0 skips (`build-service/build-service/artifacts/preferences-options-process.xml`); it is a headless persistence test, not GUI consumer acceptance. The dedicated real-entry Live Debug scene passed all ten exact case IDs, with two normal application exits: worker 48973 ms, supervisor 50125 ms, no timeout under the unchanged 190/200-second limits. Its result is `build-service/artifacts/live-debug/gacui-entry-persistence-3cac99e5845449919968f0d28f49b280-profile Ω space/result.json`; the adjacent supervisor and three native capture metadata files identify the actual processes/windows. `service-preferences-acceptance.json` indexes the evidence and four key binary/result fingerprints. Independent clang-tidy completed the required modernize/performance acceptance described below. Source review is not a runtime pass.

Reproduce the dedicated scene after building `AegisubGac` with the opt-in entry trial. On this shared host, run the following in an elevated host-visible process; creating a same-named sandbox-private mutex does not coordinate other sessions:

```powershell
$native = [Threading.Mutex]::new($false, 'Local\AegisubGacPreferencesNativeE2E')
$held = $false
try {
  try { $held = $native.WaitOne(1800000) }
  catch [Threading.AbandonedMutexException] { $held = $true }
  if (!$held) { throw 'Native mutex wait exceeded 1800 seconds.' }
  pwsh -NoLogo -NoProfile -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
    -Executable build-service/RelWithDebInfo/AegisubGac.exe `
    -ArtifactsRoot build-service/artifacts/live-debug -Port 8980 -LiveDebug
  if ($LASTEXITCODE) { throw 'Live Debug acceptance failed; inspect retained artifacts.' }
} finally {
  if ($held) { $native.ReleaseMutex() }
  $native.Dispose()
}
```

The new scene retains 190-second worker and 200-second supervisor deadlines. Existing scenes' deadlines are unchanged. Its local DAP connection is bounded to 1500 ms, read/write operations to two seconds, frames to 1 MiB, and message waits to at most 64 frames with a five-second outer observation deadline; an in-progress synchronous read can consume its remaining stream timeout. HTTP requests retain their three-second timeout. Waiting for the cross-session mutex is separate and must not extend a scenario's own deadline.

### Requirement evidence from the accepted native scene

| Requirement | Evidence |
| --- | --- |
| Port 0 and 65535; adjacent negative/out-of-range, nonnumeric and overflow inputs; unrelated data preserved | `EntryLiveDebugPortBoundariesAndInvalidPartitionsPreserveForeignOptions` |
| Real auto-port listener accepts the correct token and rejects a wrong token | `EntryLiveDebugAutoPortAcceptsCorrectTokenAndRejectsWrongToken` |
| Apply does not restart or retoken the live listener | `EntryLiveDebugApplyDoesNotRestartOrRetokenActiveListener` |
| Explicit disable/re-enable adopts the new port and token | `EntryLiveDebugDisableReenableAdoptsNewPortAndToken` |
| Cancel discards staged port/token/authentication edits; disabled token editor rejects input | `EntryLiveDebugCancelDiscardsPendingPortTokenAndDisabledAuthentication` |
| Actual Lua entry stop, source stack, continue, same-thread exit, subtitle mutation and undo | `EntryLiveDebugAuthenticatedLuaStopsResumesAndPublishesRealEdit` |
| Occupied port produces the exact owned bounded native error, recovers owner and remains disabled | `EntryLiveDebugBusyPortReportsOwnedBoundedFailureWithoutEnabling` |
| OK persists the authenticated configuration | `EntryLiveDebugOkPersistsAuthenticatedConfiguration` |
| A fresh real process consumes the persisted port/token with authentication retained | `EntryLiveDebugFreshProcessReadsOkPortTokenAndRetainsAuthentication` |
| Restore No/Yes preserves or resets secure defaults without restarting the active listener | `EntryLiveDebugRestoreNoPreservesAndYesPersistsSecureDefaultsWithoutRestart` |

The fixture is a complex ASS document with three styles, eight events, used extradata, attachment and project/export sentinels. Full source/saved-document bytes and Debug-external configuration are fenced, rather than checking only a success flag. All three final-drawing PNGs were screened; root inspected the original Preferences capture, confirming port 0, the selected token requirement, blank token and contained new rows. The main-window captures do not by themselves prove the DAP exchange or constitute a built-in debugger panel.

Credential safety in the passing run: 139 password-bearing compositions omitted before retention, no IO/DAP request payload retained, profile token scrubbed after child disposal, and zero retained files containing any complete generated test secret. Eight earlier bounded native attempts remain marked failed in the index; they exposed fixture, layout timing, task-pipeline, closed-port oracle, invocation-event, password-document ownership and native child-ID assumptions. The original generic deadline failure also remains failed; its cause is not attributed to system load. No deadline was widened and no failed behavior was removed. The final run was not a retry-until-success loop.

## Static analysis and test-oracle evidence

The changed C++ lines were formatted without whole-file reformatting. A fresh Ninja configuration generated `build-service-tidy/compile_commands.json` (1177 entries), from which the three changed translation units were selected. Each preserves C++20, `UNICODE` / `_UNICODE`, `WINVER` / `_WIN32_WINNT=0x0A00`, and `/Zi /O2 /Ob1 /DNDEBUG`. Generated resource headers from this topic's successful build were reused read-only for analysis, not copied from another topic.

`tidy-owner-03.json` records configure and analysis exit 0 with no timeout. The three changed source files have no modernize/performance diagnostics, and the new header fields have no diagnostics. This is not a warning-free claim: changed lines have 13 readability diagnostics under the repository's existing style, and the preserved `/MP2` flag produces an unused-argument warning per translation unit. Existing visible headers contribute additional warnings; no check configuration or suppressions were changed.

The closed-endpoint oracle uses the OS TCP listening table and positively calibrates the same exact loopback-address query on every actual DAP connection. A connect timeout is never accepted as proof of closure. A Lua invocation ends with the same debug thread's `thread/exited`; the shared service remains attached for subsequent invocations and is not expected to emit service-level `terminated` after every macro.

Native error acceptance distinguishes a MessageBox return value from a child HWND control identifier. Production requests `DisplayOK`, which the pinned SDK maps to `MB_OK`. The exact owned error, a single visible enabled confirmation button and dismissal outcome are the relevant contract, not an unsupported assumption that every child button must have ID 1. Microsoft's [MessageBox API contract](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-messagebox) defines the function result; its official [single-button dialog example](https://devblogs.microsoft.com/oldnewthing/20050429-00/?p=35743) illustrates an OK button with `IDCANCEL` as its control ID. The actual native button identity is retained as evidence; no API return value is invented.

The earlier failed native attempts and the original generic Preferences deadline failure remain in `build-service/artifacts`. They are not reclassified as passes. The controlled unchanged generic regression subsequently passed all 13 assertion groups within its original 110/120-second worker/supervisor limits, and the original real-entry regression passed 31 assertions and two normal application exits within its unchanged 310-second supervisor limit. Their coordinator acquired both shared locks and records release in `controlled-regressions-process.json`.

## Integration handoff

This topic does not merge other sessions or modify the integration checkout. Its shared-file hunks are limited to:

- `src/ui/gacui/resources/preferences.xml`: three `Debug*` observable properties and the existing `preview180..182` rows; no shared remaining-field count.
- `src/ui/gacui/preferences_options.h` / `.cpp`: the three existing Live Debug option projections, read/write/reset only.
- `src/ui/gacui/preferences_dialog.cpp`: spinner validation, event bindings and Show/ReadForm/Refresh for those rows, plus the port validation message.
- `src/ui/gacui/workspace_window.cpp`: native `am/debug/toggle` menu/dispatch and propagation of the existing row checked state in command queries.
- `tests/smoke/run-gacui-entry-persistence-http-smoke.ps1`: separate `-LiveDebug` dispatch/deadline and credential cleanup restricted to that scenario's isolated final/atomic-temporary configuration files.
- `tests/smoke/run-gacui-preferences-http-smoke.ps1`: only the three new editable-row expectations; other scenes and capabilities remain unchanged.

The topic depends on the existing shared runtime/debug/Lua engine APIs in the baseline, not on any new exp/shared-service patch. The missing updater host-neutralization and Gac Lua Workspace lifecycle remain separate prerequisites; neither is silently claimed by the Live Debug delivery. The worktree and generated evidence must remain until the caller confirms integration and final regression.
