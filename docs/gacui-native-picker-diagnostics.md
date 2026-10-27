# Native picker stall evidence

## Scope and retained unknown

The retained VIDEO-02 run-09 failed the original five-second native subtitle
picker readiness gate. Its terminal inventory contains a hidden, enabled
subtitle chooser owned by a visible, disabled main window. It has no
failure-time stack or complete five-second visibility history. Root cause and
introducing commit remain unknown. Normal setup observations also contain
short-lived hidden choosers before they become visible; hidden state alone is
not a defect diagnosis.

## Offline narrowing

The subtitle command synchronously calls `RequestOpenFile`, then loads the
selected document only after the native API returns. `FileDialogService` runs
its callback directly on the UI thread, or via synchronous `MainInvoke` from a
worker. Gac's Windows adapter calls `GetOpenFileName` inside `ShowFileDialog`.
Document-loading completion cannot precede or unblock the initial filename
chooser in this chain.

In the pinned GacUI implementation, `SharedAsyncService::ExecuteAsyncTasks`
leaves its `taskListLock` scopes before invoking user callbacks. Application
`MainQueue::State::Flush` likewise releases its queue mutex before invoking a
job. Neither source supports a hypothesis that those queue locks remain held
across this chooser callback. A worker inside `condition_variable::wait` does
not by itself prove a deadlock or a held wait mutex.

## Cross-thread native bridge

The final directed setup completed normally. Its subtitle chooser belonged to
a different OS thread from the original main window; the untitled hidden
`#32770` belonged to the main-window thread. Video and audio choosers also used
separate owning threads. Thus caller/UI thread and chooser thread must not be
conflated. Thread IDs are retained in the raw timeline, not inferred from CDB
thread indexes.

The pinned Direct2D renderer requests MTA initialization through `CoInitializeEx`.
Bounded offline inspection
of `comdlg32.dll` version `10.0.26100.9549` (image size `0xF5000`, checksum
`0xF6808`) found this native bridge in the image associated with an older B2
dump, not in a run-09 failure capture:

- `GetOpenFileNameW` calls `GetFileName`, whose modern-dialog route leads through
  `NewGetFileName` and `_CreateNewFileOpenSaveInProc`.
- `_CreateNewFileOpenSaveInProc` tests the result of `OleInitialize` against
  `0x80010106` and routes that branch to `CSTADialog::ShowDialog`.
- `ShowDialog` uses `DialogBoxIndirectParamW`; its hidden-dialog procedure
  starts `s_DialogThreadProc` via `SHCreateThread` during initialization.
- The dialog thread calls `_InvokeNewFileOpenSave`, stores its result, then
  sends message `0x401` to the hidden proxy. That message ends the proxy's modal
  loop through `EndDialog`.

Relevant image RVAs are `0x83F64` (bridge creation), `0x818A4` (ShowDialog),
`0x8A8D0` (hidden dialog procedure), `0x8A850` (dialog thread procedure) and
`0x8A8AD` (completion SendMessage call). These are version-specific static
control-flow facts, not proof that run-09 took a particular branch or that its
completion message was lost. The observed split ownership in the successful
setup is consistent with this bridge. Its actual apartment/stack path was not
sampled during that successful chooser.

Consequently the application-level API remains synchronous, while the Windows
implementation can use an internal cross-thread request/completion chain.
A caller waiting inside that bridge can be normal; the separate chooser thread
must be inspected before diagnosing a main-thread deadlock. Changing COM
initialization globally is not justified by this evidence.

## Directed capture and interpretation

The capture remains inside the existing VIDEO-02 business/cleanup deadlines.
Every readiness sample records the owning OS thread ID with the HWND and PID.
At readiness failure, before debugger attach, `failure-picker-native.json`
records the request sequence, monotonic tick, owned window inventory, chooser
children and GUI thread state. `GetGUIThreadInfo` is queried only with nonzero
thread IDs obtained from owned windows; failure is explicit, and unavailable
GUI fields are null. It describes active/focus/capture state, not message-loop
progress. No input, WM_NULL probe or ShowWindow call is made.

CDB then records its OS thread table and up to 64 frames per thread, saves one
ordinary minidump and detaches. It retains the eight-second collector maximum,
six-second wait and seven-second disposal/staging reserve within the original
15-second cleanup. Symbol downloads are not added to that failure-time budget;
missing system symbols can be resolved offline against the retained dump.

| Candidate location | Supporting evidence needed | What is not sufficient |
| --- | --- | --- |
| Native initialization / shell / COM | Correlate both caller/main TID and chooser TID; chooser thread is in initialization descendants, with hidden chooser and child state at that instant | Assuming chooser and caller have the same TID; hidden HWND alone; a generic COM wait without its callers |
| Native modal message loop / proxy wait | Distinguish caller's hidden proxy modal loop from chooser thread's actual common-dialog loop; inspect both complete caller chains and window state | `GetMessage` alone; treating a normal proxy wait or GUI thread flags as proof of deadlock/liveness |
| Native cross-thread completion | Chooser thread has returned from `_InvokeNewFileOpenSave` and is sending completion to the exact proxy; caller/proxy TID stack and wait ownership explain whether delivery is blocked | Merely finding the completion SendMessage call in static code; a pre-display hidden chooser |
| Application outer message loop | Main-window TID is in Gac `RunOneCycleInternal` without an active native-dialog caller chain; separately check chooser TID | Assuming any remaining hidden HWND is the current chooser; excluding stack-unwind failure without checking symbols |
| Synchronous dispatch / thread wait | Initiating thread waits in `MainInvoke` / dispatch; UI TID and complete callers identify whether it entered the file-service callback; any claimed deadlock also needs the awaited object and owner/cycle | A worker waiting on a condition variable; ordinary idle worker stacks |

Correlate `request_sequence` with `requests.jsonl`, picker timelines and the
failure-debugger receipt. Native inventories and debugger attach are different
instants, not an atomic snapshot. If PID/TID/HWND identity changes, record that
boundary rather than merging observations. A single stack does not establish
continuous lack of progress or a deadlock. Ordinary minidumps may omit memory
needed to prove a wait-owner cycle; report missing memory as unavailable.

## Allowance result

All three invocations of the field-capture allowance completed normally;
subtitle readiness was 304, 293 and 254 ms respectively. The final invocation
used the reviewed owning-thread and native-state capture revision, not an
unchanged retry. No invocation reproduced run-09 or executed the new
failure-only native-state branch. Helper compilation, invalid-thread/null-state
checks and a synthetic snapshot exercise do not replace failure-time runtime
validation. An offline system-symbol/stack expansion exceeded its fixed
120-second envelope and remains a retained partial output; subsequent bounded
local-cache disassembly succeeded without launching the application.

No GUI allowance remains. None of this is a VIDEO-02 B1–B7 acceptance or
permission to extend a historical allowance. Root cause and introducing commit
remain unknown; no product repair is claimed.
wx-like behavior remains deferred.

## Session closeout by acceptance decision

After the user explicitly accepted closing this investigation if additional
bounded repetitions did not reproduce the stall, a fresh allowance of at most
three setup-only invocations was fixed before launch. It retained the original
180/15/200/205-second business/cleanup/supervisor/outer limits and three-second
HTTP limit, with an eleven-minute batch cap and stop on first failure.

All three completed with normal exit0. Business times were 6,987, 6,611 and
6,476 ms; cleanup was 2 ms each. No native picker stall or new failure capture
occurred. The earlier failures and all exhausted ledgers remain retained.

**Session disposition: closed by user acceptance after non-reproduction.**
This is not a causal repair: root cause and introducing commit remain unknown.
The retained run-09 failure is not retroactively changed to a pass. This decision
does not close GAC-VIDEO-001/002 or claim full VIDEO-02 acceptance, wx-like parity,
other-platform coverage or runtime validation of the new failure-only branch.

The native-thread correlation and failure snapshots are diagnostic capabilities,
not changes to COM initialization, selector visibility, readiness conditions or
playback behavior. Reopen this investigation if the same stall is observed with
the retained evidence collection enabled.
