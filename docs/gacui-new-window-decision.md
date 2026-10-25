# UI-10: New Window ownership decision material

Source baseline: `85e7208ca` (2026-10-25). This is source-only investigation and
a recommendation, not a second-window implementation or GUI/native acceptance.
The current single-workspace workflow is intentional, not classified as a bug.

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
4. Last Window Closed triggers app shutdown only after all accepted window-close
   transactions finish. Do not deactivate delivery needed by save/cancel prompts.
   Once a window's close is accepted, invalidate its callback lifetime before
   joining its jobs and retiring the workspace. Current entry cleanup is
   activation deactivation -> loader cancel/join -> workspace destruction ->
   main-queue flush -> runtime shutdown -> queue close. Keep the queue available
   through runtime shutdown; the exact multiwindow ordering and one shared
   persistence boundary still need review. Preserve exception-unwind ownership
   as well as normal exit.

The current [Close/Exit contract](../.github/Memories/gacui-close-exit-lifecycle.md)
and its accepted single-window cancellation/save behavior remain unchanged.
Exact loop lifetime, Exit cancellation policy, window geometry persistence,
simultaneous playback/macro behavior and whether independent-process launch is
also wanted remain decisions; this document does not lock the final architecture.

## Smallest next phase and representative acceptance

First choose the owner/Exit/profile policy and prove the framework loop can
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
for those results. UI-10 remains an ownership decision and missing command.
