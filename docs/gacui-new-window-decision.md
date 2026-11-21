# UI-10: New Window ownership decision material

UI-10 is deferred as a future feature. [GacUI roadmap](gacui-overall-plan-and-roadmap.md)

Source baseline: `85e7208ca` (2026-10-25). This is source-only investigation and
a recommendation, not a second-window implementation or GUI/native acceptance.
The current single-workspace workflow is intentional, not classified as a bug.
The narrow Windows loop follow-up below uses `27b0cc853` (2026-10-25).

## Verified starting point

[wx app/new_window](../src/command/app.cpp) invokes
`wxGetApp().NewProjectContext()`: **same process, another FrameMain**, not a new
process. [AegisubApp](../src/main.cpp) owns the frame collection, exits its main
loop after the last frame disappears, and `CloseAll()` closes frames in turn,
stopping on cancellation. Already closed frames are not restored on cancellation.

[Gac GuiMain](../src/ui/gacui/main.cpp) currently owns one window, document,
loader, activation and workspace around one AppRuntime and main queue.
`GetApplication()->Run(window)` returns before config flush and cleanup.
[GuiApplication::Run](../vendor/gacui/Import/GacUI.cpp) associates its one main
window with the native message loop; the framework also has a window collection.
That does not make repeatedly calling the current GuiMain a multiwindow design,
nor establish how a replacement main-window owner should keep the loop alive.

## Windows loop follow-up: first-window closure is not independent

Source call chain, at the follow-up baseline:

1. [GuiMain](../src/ui/gacui/main.cpp), lines 460-461, calls
   `GuiApplication::Run(window.get())`, then flushes config after it returns.
2. [GuiApplication::Run](../vendor/gacui/Import/GacUI.cpp), lines 383-390,
   retains that `GuiWindow*` and passes its native window to
   `INativeWindowService::Run`. The public contract in
   [GacUI.h](../vendor/gacui/Import/GacUI.h), lines 10550-10557, is one main
   window, not an application-owned workspace collection.
3. [WindowsController::Run](../vendor/gacui/Import/GacUI.Windows.cpp), lines
   2107-2118, records that native window's exact HWND in `mainWindowHandle`,
   shows it and pumps `GetMessage`/`DispatchMessage` through `RunOneCycleInternal`
   (lines 2097-2104).
4. `GuiControlHost::Close` (`GacUI.cpp`, lines 2670-2674) calls native
   `Hide(true)`, which posts `WM_CLOSE` (`GacUI.Windows.cpp`, lines 1708-1710).
   `BeforeClosing` can cancel; only an accepted close raises `AfterClosing`
   (lines 611-627). The controller hides an accepted window and suppresses the
   default procedure only for a non-main window (lines 1998-2006).
5. On **`WM_DESTROY` for the recorded main HWND**, the controller destroys the
   remaining native windows and posts `WM_QUIT` (lines 2015-2044); the pump
   returns false when `GetMessage` returns zero (lines 2099-2100). This identity
   check survives `DestroyNativeWindow` clearing the `mainWindow` pointer
   (lines 2076-2088).

Thus another registered/visible workspace does **not** keep the current `Run`
alive after the first main window is destroyed. This is direct source evidence,
not a two-window runtime test. Registration only updates collections
(`GacUI.cpp`, lines 296-319); the quit branch does not count them. Non-main
`WM_CLOSE` normally hides rather than destroys, so successful close and complete
workspace retirement must also remain distinct.

`RunOneCycle` is an existing pump primitive, not a demonstrated replacement
app-lifetime contract. Calling it without `Run` does not establish either main
identity; for example, Windows UIA `BindWindows` returns without binding roots
when `GuiApplication::GetMainWindow()` is null (`GacUI.Windows.cpp`, lines
17249-17252). The inspected public application/window-service interfaces expose
no separate main-window reassignment or app-stop operation. A bare
`Show`/`RunOneCycle` loop is therefore an implementation candidate requiring
service/lifetime validation, not a proved drop-in solution. `GetWindows` also
includes menus and hidden popups (`GacUI.h`, lines 10561-10563), not just live
workspaces. The controller's existing internal `GodWindow` serves timers and
clipboard ownership (`GacUI.Windows.cpp`, lines 1943-1952, 2235-2246); it does not prevent the recorded
main HWND's quit branch and is not a replacement workspace owner.

**Gate:** no-go for merely registering another workspace under the current
`Run(firstWorkspace)`. Before implementation, establish an app-owned pump/stop
contract independent of any one document HWND, maintain the live-window identity
needed by native/automation services, and retire only the accepted workspace
after its callbacks/jobs are finished. No hidden dummy document window should
be needed. The app, not native main-window destruction, must decide final stop
and the single persistence boundary. Whether the last workspace closes the
application, which window geometry is persisted, and Exit's sequential partial
closure versus all-window preflight remain user choices. No GUI, native runtime,
hosted/remote-mode or non-Windows acceptance was performed in this follow-up.

## Candidate comparison

| State / service | Same-process independent workspaces | Separate processes |
| --- | --- | --- |
| Document, selection, history, dirty/save | One `SubtitleDocument` per workspace; independent projects, not two views of the same document | Naturally process-local; reopening the same file still needs a conflict policy |
| Media/playback, loader generations, secondary subtitles | Existing workspace-local media; propose a loader per workspace (currently entry-owned and borrowed) | Process-local instances; duplicated resources and concurrent output remain an acceptance concern |
| Automation scripts/macros | Existing `AutomationSession` per workspace; Lua engine registry remains process-wide | Session and registry each process-local; external script side effects are not isolated by this alone |
| Clipboard | OS data shared; a native adapter per HWND/lifetime | Same OS data shared; process isolation does not isolate the clipboard |
| Options, profile, locale, dispatch, timer host | One application owner; settings visibility and window-state write policy must be explicit | Separate memory but potentially the same files; same-profile concurrent writes are not proved safe |
| Close / Exit | Close one workspace; Exit coordinates all workspaces | Close normally ends that process; "Exit all" would require a separate cross-process contract |

Evidence: [SubtitleDocument](../src/ui/gacui/subtitle_document.h),
[WorkspaceWindow](../src/ui/gacui/workspace_window.cpp),
[AutomationSession](../src/ui/gacui/automation_session.cpp),
[RowClipboard](../src/ui/gacui/row_clipboard.cpp).

## Required owner split versus unproven risks

- A single app-level owner must retain AppRuntime, config/runtime services,
  dispatch/main queue, timer host, locale and the native message-loop lifetime
  until all windows and their jobs are retired. Per-window initialization or
  shutdown of [AppRuntime](../src/app_runtime.cpp) is not suitable: it initializes
  global locale/config facilities and shuts down shared dispatch/services.
- Proposed window-owned bundles retain document/history/selection, loader, editor/media,
  automation session, activation, HWND-bound interaction/notification/clipboard
  adapters and the callbacks borrowing them. Closing one must invalidate only
  that window's result delivery and join its jobs, not close the app queue.
- Workspace constructs its own automation session even though the Gac entry
  disables the other runtime script-factory hook. Lua engine registration is
  process-wide and sessions own script collections. Existing single-session
  operation does not prove concurrent macro execution or plugin safety.
- [Native clipboard adapters](../src/ui/gacui/row_clipboard.cpp) verify the
  creating thread, live HWND and activation lifetime. Sharing OS contents is
  not permission to reuse an adapter whose owner was closed.
- `App/Language` is a next-start choice; active translation and C numeric/ctype
  locale are process-level. New Window should not silently create a different
  language within the current process. A new process could observe a different
  persisted choice, which is an observable difference requiring a decision.
- Entry currently writes maximized state and flushes config after its one
  window loop. Multiwindow needs an explicit last-active/last-closed window
  state policy and one normal application-persistence boundary.
- [AutomationRuntimeProfile](../src/automation_runtime_profile.cpp) creates
  directories but does not establish a process lock. Separate profiles isolate
  trial files, not the intended production sharing semantics for settings/MRU.
  This investigation does not prove a universal production single-instance
  restriction or absence of all possible locking. Concurrent production-profile
  writers remain an evidence requirement, not a claimed reproduced corruption.

## Recommended state transitions, pending product choice

**Prefer same-process independent workspaces** to preserve the verified wx
command meaning and share one runtime/config/locale owner. First establish the
app/message-loop owner and window collection; do not implement by duplicating
GuiMain or by treating process launch as automatically equivalent.

1. New Window creates a new window-owned bundle with independent document and
   media state; failed construction unwinds that bundle only.
2. Close Window uses the existing window's modal/busy guards, loader cancellation
   and save/discard/cancel flow. Cancel/save failure leaves that workspace alive.
   Successful close retires that workspace's callbacks and producers; others
   remain operable. The current editor cancels a borrowed entry-owned loader;
   its cancel/join scope must become window-local in the proposed owner split.
3. Exit Application stops accepting new windows and coordinates each workspace's
   existing close flow. Whether to use wx-compatible sequential partial closure
   or an all-window preflight is a product decision. Do not promise rollback of
   already saved/closed workspaces.
4. Under the proposed exit-on-last-window policy, app shutdown starts only after
   all accepted window-close transactions finish. Do not deactivate delivery
   needed by save/cancel prompts.
   Once a window's close is accepted, invalidate its callback lifetime before
   joining its jobs and retiring the workspace. Current entry cleanup is
   activation deactivation -> loader cancel/join -> workspace destruction ->
   main-queue flush -> runtime shutdown -> queue close. Keep the queue available
   through runtime shutdown; the exact multiwindow ordering and one shared
   persistence boundary still need review. Preserve exception-unwind ownership
   as well as normal exit.

The current [Close/Exit contract](../.github/Memories/gacui-close-exit-lifecycle.md)
and its accepted single-window cancellation/save behavior remain unchanged.
The replacement app-loop contract, Exit cancellation policy, window geometry
persistence, simultaneous playback/macro behavior and whether independent-process launch is
also wanted remain decisions; this document does not lock the final architecture.

## Smallest next phase and representative acceptance

First choose the owner/Exit/profile policy and prove the replacement app loop can
outlive the first document window without leaking an invisible owner. Then make
one app-owner change and add New Window; do not mix updater or new script features
into that phase. Reuse per-workspace document/media/automation components.

A later bounded combination should open two independent subtitles/media sets,
edit both and verify separate history/selection/drafts; use window-owned clipboard
adapters; close one with a pending job and dirty-save Cancel while the other
remains responsive; then Save/Close it and continue the survivor. Cover explicit
Exit cancellation and final successful Exit, last-window shutdown, shared option
persistence and next-start language. Bind fresh Controls/native identities and
normal process/worker receipts. Current single-window acceptance cannot stand in
for those results.
