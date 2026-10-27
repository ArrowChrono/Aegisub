# UI-10: application-loop SDK gate and workspace contract

## Status and scope

Source audit on Aegisub `920c25f8a`, with the tracked GacUI gitlink
`1351fc7fba67c467a058023a58abff1d1f4f6a83`. This is a source-backed gate,
not an implemented multiwindow capability or a GUI acceptance result.

The initial request was same-process, independently owned document workspaces.
It is not another view, a second process, or a hidden document window that keeps
the application alive. The existing one-workspace behavior is not classified as
a regression, so there is no bug-introducing commit to assign.

The user subsequently cancelled UI-10 for this batch and authorized only Z-axis
rotation and X/Y scaling. UI-10 is not an active implementation deliverable.
The initial request also encountered the native/application-loop gate below.
No SDK update,
gitlink change, build-local patch, private-field access, or replacement message
pump is approved by this document. Independent rotation/scale work need not wait
for this decision. Prior roadmap entries that describe product choices as open
are historical context. The original defaults below are retained as decision
material, not an active implementation mandate or a claim of implementation.

## Current source evidence

| Boundary | Verified behavior |
| --- | --- |
| Entry | `src/ui/gacui/main.cpp`, `GuiMain`, owns one document, native window, loader, activation scope, workspace, queue and runtime; it calls `GetApplication()->Run(window.get())` before its one persistence/cleanup boundary. |
| Framework application | `vendor/gacui/Import/GacUI.cpp:383-390`, `GuiApplication::Run`, assigns the protected `mainWindow` pointer for one native `WindowService()->Run` call, then clears it. The public declaration at `GacUI.h:10550-10557` explicitly describes a main-window run, not an application-owned loop. |
| Native Windows loop | `GacUI.Windows.cpp:2107-2118`, `WindowsController::Run`, records the exact first HWND in `mainWindowHandle`, marks its form as main and pumps messages. `RunOneCycle` only invokes the same pump primitive; it does not establish application or native main identities. |
| First-window destruction | `GacUI.Windows.cpp:2015-2044` destroys remaining native windows and posts `WM_QUIT` when the recorded main HWND receives `WM_DESTROY`. Clearing the pointer in `DestroyNativeWindow` does not clear that HWND identity. Merely registering another visible workspace does not change this branch. |
| Non-main closure | `GacUI.Windows.cpp:1998-2006` hides an accepted non-main close and suppresses default destruction. Accepted close, native destruction, and workspace retirement therefore cannot be treated as the same event. |
| Automation Controls | `GacUI.cpp:66279-66290`, `AutomationService::DumpControlTreeInternal`, obtains `GuiApplication::GetMainWindow()` and dereferences it to serialize `MainWindow`. Running a bare `Show`/`RunOneCycle` loop with no application main window is unsafe, not just an automation feature omission. |
| UI Automation | `GacUI.Windows.cpp:17249-17252`, `WindowsUIAutomationContext::BindWindows`, returns without binding roots when the application main window is null. A working native HWND alone does not preserve this service contract. |
| Service substitution | `GacUI.h:3667-3689` lists Clipboard, Dialog and Automation as substitutable, but Window among the unsubstitutable services. The current public application/window interfaces expose neither main-window transfer nor application-scoped stop. |

The framework's process-owned internal native helper window is not a substitute:
it neither changes the recorded first-HWND destruction branch nor supplies a
live workspace identity to the application/automation/UIA APIs. Hosted and
remote controllers are different modes, not a demonstrated native multiwindow
replacement. No non-Windows or hosted/remote lifetime acceptance is claimed.

## Original proposed product and ownership contract

These record the original requirements before UI-10 was cancelled for this
batch. They are not changes already made to the source or approval to implement.

- One application owner retains `AppRuntime`, shared options/profile/MRU,
  process locale, main queue/dispatch, timer host, application services and the
  final persistence boundary. `AppRuntime` must not be initialized or shut down
  once per document: `src/app_runtime.cpp` installs process locale, timer and
  dispatch facilities and its cleanup resets those shared facilities.
- Each workspace owns its `SubtitleDocument`/history/selection, subtitle loader,
  editor drafts and visual interaction, audio/video/playback state, automation
  session, native window, activation lifetimes and HWND-bound UI adapters.
  Borrowed references must remain within that bundle's lifetime. A failed new
  window construction unwinds only the incomplete bundle.
- New Window constructs an independent bundle in the same process. It must not
  reuse another document, loader, renderer, capture or history merely because
  profile/services are shared.
- Close Window runs that workspace's existing Save/Discard/Cancel guard while
  dispatch needed by prompts and jobs remains alive. Cancel/save failure leaves
  it usable. Accepted close invalidates result delivery, cancels and joins its
  own jobs, retires capture/timers/previews and destroys its workspace before
  releasing the document/native dependencies. Native destruction must not stop
  other workspaces or shared dispatch.
- Global Exit stops accepting new windows while it sequentially requests close
  of the live workspaces. Cancellation or save failure stops the sequence and
  leaves the remaining workspaces usable. Already saved/closed workspaces are
  not rolled back. Reentrant close/Exit must not run the same close transaction
  twice. A cancelled Exit returns the application to accepting ordinary work.
- Last-workspace accepted close starts final shutdown only after all its jobs
  and callbacks retire. Drain accepted main work, shut down runtime, then seal
  and close the queue. Normal configuration flush is application-scoped and
  occurs once, with explicit failure handling; exception unwind still retires
  owned producers before shared services disappear.
- Shared option/MRU updates must remain visible without borrowing document
  state. Language remains process-wide and follows the existing next-start
  policy; there is no per-window language feature.
- Geometry follows the last active workspace's valid sample. On active-window
  close, choose the most recently activated surviving workspace and its valid
  non-minimized state; if none survives, retain the closing active workspace's
  last valid non-minimized sample for final persistence. A minimized/invalid
  sample never replaces a valid one. This does not add new geometry keys:
  current entry persistence records `App/Maximized` only. Any further geometry
  persistence is a separately declared implementation change.

The current editor maps both `subtitle/close` and `app/exit` to one window's
`Close()` (`src/ui/gacui/editor_window.cpp:572-575`); this is not the required
multiwindow Exit coordinator. Its `WindowClosing` handler calls `RequestClose`
(`942-946`), and `RequestClose` cancels/joins an active subtitle reader before
showing the dirty guard (`4916-4930`). Preserve those cancellation/save semantics
rather than deactivating the application queue before requesting close.

`WorkspaceWindow` already retires workspace-local callbacks and producers in
its destructor (`src/ui/gacui/workspace_window.cpp`, `~WorkspaceWindow`), including
activation, dialogs/automation, playback, audio and video. This source structure
is useful input, not proof that a future app owner has the complete ordering.

## Audio and Lua: audited structure versus unproven behavior

- `WorkspaceWindow` creates one `AutomationSession` and checks the process Lua
  registry before registering the engine (`workspace_window.cpp:436-438`). The
  registry owns a process-lifetime engine vector, rejecting duplicate names
  (`src/automation/engine/automation_engine_registry.cpp:27-47`). Registration
  must remain UI-thread/application coordinated, not race across constructors.
- Each `AutomationSession::Impl` owns its script collections, busy/macro/export
  state and document bindings (`automation_session.cpp:379-415`). `RunMacro`
  uses that instance's document and guards (`668-693`). `LuaScript` owns its
  `lua_State` and creates a new state (`src/auto4_lua.cpp:635`, `796`); the engine's
  explicit-services overload passes the caller's services (`2079-2084`). This
  does not certify simultaneous macro execution, arbitrary scripts' external
  side effects, the process debug service, or every loaded plugin.
- `AudioSession` owns its provider/player worker and publication lifetime
  (`src/ui/gacui/audio_session.h`, class contract). The XAudio2 player owns a
  unique playback thread (`src/audio_player_xaudio2.cpp:62-65`) which creates
  its own engine/master/source voices (`333-386`). No shared player singleton
  is established by these sources. Other backends have distinct boundaries:
  PortAudio calls `Pa_Initialize` per player and `Pa_Terminate` in its destructor
  (`src/audio_player_portaudio.cpp:68`, `115-120`). That alone neither proves a
  bug nor certifies concurrent device streams.

No new audio arbitration or global macro serialization is introduced. Two-window
playback/macro/device overlap and shared service behavior remain runtime acceptance
requirements. If those operations cannot be supported safely, record the exact
failure and ask for the smallest product restriction rather than silently sharing
state or globally serializing unrelated work.

## Minimum SDK proposal requiring authorization

An explicit, auditable SDK extension is the smallest identified path; its API
names and final patch remain subject to SDK review and user authorization:

1. Add application-scoped loop start/stop, distinct from `Run(documentWindow)`.
   The Windows pump retains its existing async-task servicing and error/quit
   semantics; stop is requested on the UI thread after workspace retirement.
2. Separate a live service/main-window identity from lifetime ownership, allowing
   a validated live workspace to replace a closing main window. Both framework
   and native identities change together, before the previous HWND disappears.
   Reject an invalid/dead target rather than retaining a stale pointer.
3. In application-owned mode, native document destruction must not destroy peers
   or post quit. Existing single-main-window mode must retain its behavior.
4. Keep Controls, directed IO, UIA roots, modal ownership and scheduled UI work
   valid across first-window closure. Define identity behavior when there is no
   workspace during final shutdown; do not expose a dead `MainWindow` object.
5. Cover accepted close, close cancellation, save failure, sequential Exit
   cancellation, final close and exceptional unwind at the SDK/host boundary.
   Updating only the Windows quit branch is insufficient: both framework and
   native identity/service contracts participate.

Do not implement this by modifying vendor files only in a build directory,
changing the gitlink without approval, using internal global symbols, retaining
a fake document window, or claiming a bare pump preserves native services.

## Acceptance still required

No GUI process was launched for this audit and no C++ source was changed.
No build, test, two-window action, UIA operation, or concurrent macro/playback
operation is marked passed. UI-10's directed GUI allocation remains unused.

If a later explicitly authorized batch reopens UI-10 and resolves the SDK
decision, verify two independent documents and
media sets, histories/selections/drafts, first-window close with continued editing
and saving in the survivor, dirty Cancel/save failure, partial global Exit
cancellation, and clean final retirement. The final merged rotation/scale workflow
would also need independent drawn/preview/capture identities, command routing,
Undo/Redo and save/reopen after the first workspace closes. Separate component
success would not be that combined acceptance. This is a future requirement,
not remaining work for the current rotation/scale-only batch.
