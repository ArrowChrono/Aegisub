# GacUI Background Tasks and Font Checking

## Service boundary

The host implements the existing `agi::BackgroundRunnerFactory`,
`agi::BackgroundRunner` and `agi::ProgressSink` interfaces. This is a contextual
window service: the editor creates its default factory with the editor's weak
lifetime, or accepts an explicitly injected factory. `WorkspaceWindow` uses that
same editor path. There is no new global AppRuntime hook or parallel progress
interface, and the factory is used by the real **Tools > Check fonts...** action.

The existing audio/video opening runners are deliberately unchanged. They run
inline on session-owned background threads, use stop tokens and publish modeless
progress. Replacing them with synchronous UI marshalling would change their UX
and could deadlock UI-owned worker joins. The new modal service is for consumers
whose existing `BackgroundRunner::Run` contract is synchronous.

## Task, modal and shutdown ordering

`Run` blocks its caller until the task has exited, its worker has been joined,
and the modal owner has been restored. The task runs off the UI thread. A worker
caller may enter through the factory using the installed main queue; the UI
continues to process accepted synchronous callbacks while the task is running.
An unavailable owner cancels before executing the task, rather than silently
substituting an inline runner. Recursive/concurrent use of one runner is an error.
The owner and runner must outlive an active call; deleting either from within a
nested callback is not a supported way to cancel.

The synchronous modal uses GacUI's own `ShowModal` plus `RunOneCycle`, following
the pinned framework's fake-dialog implementation. It does not nest native
`Run`, replace the main-window identity or introduce a broad Win32 message pump.
The ShowModal close callback only marks closure: it runs before GacUI restores
the owner, so return/destruction must wait until the enclosing cycle unwinds.

The pinned async service originally removes all due delayed callbacks into an
outer stack-local batch before invoking ordinary callbacks. A worker-marshalled
modal call can then strand already-due timers outside the nested loop. The
bounded factory test exposed this: its observer first ran only after the worker's
gate expired. This is not repaired by changing test timeouts or moving only one
kind of callback ahead of another.

The build applies a narrow checked adaptation to a build-directory copy of
`GacUI.cpp`: due timers remain pending in the shared queue until each one is
claimed for execution. The claim rechecks cancellation, rescheduling and whether
a nested loop already handled the timer. Each pass still has a bounded entry
snapshot. The pinned submodule and its generated source remain untouched, and a
changed upstream source must pass the adaptation checks rather than silently
losing the fix.

Cancel, Escape and title-bar close request cooperative cancellation while a
task is active. The dialog stays alive, displaying **Cancelling...**, until the
task actually leaves. A disabled modal owner rejects close before the editor
attempts any loader join. Merely adding a later close veto would be too late
if an earlier handler had already begun waiting for a UI-dependent worker.

If the inner event loop consumes a native quit signal, it requests cancellation,
services already accepted native async work while awaiting the worker, joins,
finishes its owned modal close and reposts quit for the outer loop. It does not
detach or terminate a live worker. Consequently **cancellation is not guaranteed
to finish within a fixed time**: task implementations must cooperate. Smoke
supervisors provide finite process deadlines; those are not production task
cancellation deadlines.

## Progress, reports and failures

Worker updates go to a synchronized mailbox, not directly to controls. A UI
timer consumes the latest title/message/progress and accumulated log output.
This coalesces progress bursts without queuing one UI callback per update and
does not truncate report text.

- Positive totals display a clamped 0–1000 progress value; `3/8` displays 375.
- Nonpositive totals and `SetIndeterminate` display **Working...** rather than
  inventing a percentage.
- Log output is selectable/read-only and retained in order.
- Successful work with no log closes automatically. A completed report remains
  until Close; acknowledging it is not cancellation.
- Cancellation closes only after worker exit and reports `UserCancelException`.
- Other worker exceptions retain their original type and content and are
  rethrown after cleanup. A real failure is not hidden by a concurrent cancel.
  Logged errors may be read before acknowledgement; explicit cancellation does
  not require a second report acknowledgement.
- Reusing a runner starts with fresh progress, cancellation, error and log state.

This intentionally does not copy the old wx dialog's exception swallowing.
The existing wx implementation and its animation/taskbar behavior are not
refactored by this increment.

## Real consumer: read-only font check

The former Rows dropdown is now **Tools**. Its existing nine entries keep their
positions, followed by **Check fonts...**. Its command ID is the honest host-only
`gacui/tool/check-fonts`, not `tool/font_collector`: this action does not pretend
to implement the full collection dialog. It requires a loaded document with no
pending load or unapplied text/timing draft.

The UI makes an `AssFile` copy before starting the task. A per-run
`FontCollectorSession` uses the existing Platform matcher and `GetFontPaths` on
that snapshot. The worker never borrows the live editor, selection or history.
It does not invoke the copy/folder/ZIP collection paths and does not write fonts
or subtitles. Windows uses the already-linked platform resolver; no package or
wx dependency is added.

The report preserves backend information, missing styles/fonts, matched paths,
font usage, synthetic bold/italic and missing glyph diagnostics. Codepoints make
invisible missing characters identifiable. **All fonts found** and **Fonts with
missing glyphs** are separate findings: finding the family does not establish
that it contains every required glyph. A memory font is described as in memory,
without promising to dump it to a file.

Cancellation is checked before starting, at collector event boundaries and after
resolution. Some native indexing, font resolution and subtitle-analysis phases
do not emit intermediate events. The UI stays responsive while waiting, but
this action does not promise immediate or per-row cancellation. Cancellation,
success and failure all leave the original document, selection and history
unchanged. The displayed report describes the captured applied snapshot.

## Acceptance scope

The dedicated isolated-desktop smoke covers actual progress controls and native
modal ownership, worker/UI thread boundaries, synchronous callbacks, report
acknowledgement, cancellation gates, exceptions, reuse/lifetime and the real
editor font-check action. It uses framework events and owned windows rather than
global mouse/keyboard input. Runtime hooks are the production main queue/timers,
not a manually flushed substitute.

Final executed targets, named checks, configuration and evidence limitations are
recorded in [the progress tracker](gacui-probe-progress.md). Font copying/packaging,
the full font-collector dialog, other ordinary tools, script UI, real IME and
remaining platform/recovery obligations are not completed by a read-only check.
