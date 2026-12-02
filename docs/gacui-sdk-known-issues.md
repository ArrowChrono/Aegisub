# GacUI SDK known issues

Current dependency: **1.5.2.1**. The
[current upgrade assessment](gacui-1.5.2.1-upgrade.md) records its source review
and bounded native regression verification. Item 7 of issue #119 now cancels
both pending open and lifetime-close delays in the stock host destructor;
the paired old/new reproduction and remaining local boundaries are recorded
there. The sections below retain their original 1.5.0.0
investigation context; the [1.5.1.2 measured issue matrix](gacui-1.5.1.2-upgrade.md#issue-119-shipped-behavior-and-local-adaptations)
remains historical evidence. Its upstream item 8 fix, partial item 11 fix and
local native-popup retirement adaptation are retained. The new picker
`FileOperationsChanged` subscription is also retired locally.

The 1.5.2.1 UIA dispatcher still interprets both queue-drain payloads without
checking their message types, and the Direct2D background merger still lacks
a horizontal-adjacency check. Stock 1.5.2.1 also retains a long tooltip's width
after its label shrinks and crashes in `CloseOwnedPopups` on native-tooltip reuse.
The application retains the retirement adaptation and now passes the unchanged
shrink reproduction. See the [tooltip refit measurements](gacui-1.5.2.1-upgrade.md#tooltip-refit-follow-up).

## UI Automation shutdown misinterprets WM_QUIT

### Decision and scope

Recorded, not repaired locally. The user requested that the SDK remain unchanged
and that this issue be reevaluated after an upstream update. Do not introduce the
Gac SDK into exp, suppress the failure, consume quit as a test workaround, or
report this shutdown boundary as accepted.

`vendor/gacui` is a Gac-only submodule of
<https://github.com/vczh-libraries/Release>. The exp branch does not contain it.
The original investigation used **1.5.0.0**, commit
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

Rechecked on 2026-12-02: GacUI issue #119 remains open, including item 12,
and `1.5.2.1` is still the latest published SDK. Neither GacUI nor Release has
an open pull request. Release `f7ca1a4a` changes the Windows import relative to
the tag but leaves both `WindowsUIAutomationDispatcher::Stop` drains unchanged.
At GacUI `93541ef8`, `WindowsUIAutomation.Windows.cpp` still has the same Git
blob (`1209e4cd6e36ae556b271bde2fcc3aea546fa6f9`) as in `1.5.2.1`.[^uia-upstream]

**Blocked pending an upstream candidate.** This check reviewed source and
GitHub metadata only; no candidate was found in those revisions or open pull
requests, so the bounded `uia-quit` CDB retest was not run. The SDK, quit
handling and historical failure evidence remain unchanged. The check receipt is
`build-dir/artifacts/uia-quit-wckp-20261202/upstream-check.json`.

[^uia-upstream]: [GacUI issue #119](https://github.com/vczh-libraries/GacUI/issues/119) · [Latest published SDK at the check date](https://github.com/vczh-libraries/Release/releases/tag/1.5.2.1) · [Release comparison](https://github.com/vczh-libraries/Release/compare/95c674217fcf9767a96d522558ab86a61eae7ccf...f7ca1a4afd207c1043237981e15c4ace981e6c09) · [GacUI dispatcher source](https://github.com/vczh-libraries/GacUI/blob/93541ef829f10dc9b8de7624ea033438469ac68a/Source/PlatformProviders/Windows/UIAutomation/WindowsUIAutomation.Windows.cpp)

Review both queue drains in a newer upstream version. A correct repair must
identify the message type before interpreting its payload and preserve quit for
the owning loop, including the original exit code (37 in `uia-quit`). Reposting
quit immediately inside the same `PeekMessage` loop would prevent termination.
Dispatcher cleanup must still finish and signal its actual pending requests.
The pinned `uia-quit` probe checks the pending quit only after `Stop` returns;
it must report `stop_returned quit_preserved=1` and exit 0. Here 37 is the
preserved `WM_QUIT.wParam`, not the probe's success exit status. A debugger exit
code alone is not acceptance.[^uia-repro]

[^uia-repro]: [Pinned `uia-quit` probe](https://github.com/MIRIMIRIM/gacui_issues/blob/8dc3f451414ee51a21bdcafb7ebb179c17dea36b/main.cpp#L195-L205)

After upgrading, repeat the actual capture-error teardown and parameter nested
loop terminal-quit scenarios, require bounded normal termination, and verify
that cancelled parameter execution does not publish subtitle edits or history.
Normal Manager/parameter passes alone do not cover this boundary. Keep the
original artifacts and report new runs separately; no deadline increase or
assertion weakening should be needed to accept the SDK fix.

## Fractional-DPI native extent conversion undercuts minimum size

### Decision and scope

Upstream source defect located; adapted in the project's build-local Windows
runtime copy with user authorization. The pinned `vendor/gacui` source and gitlink
`1351fc7fba67c467a058023a58abff1d1f4f6a83` remain unchanged. This is not an
upstream repair or a claim that a GitHub issue has been filed. It is separate from
the recorded, unrepaired UI Automation `WM_QUIT` shutdown defect above; that
decision and its failed evidence still apply.

The exp branch has no GacUI source or dependency. This boundary belongs to the
Gac Windows native runtime, not shared document/media business logic, so no SDK
or adaptation is introduced into exp.

### Root cause and introducing history

`WindowsForm::Convert(Size)` in `Import/GacUI.Windows.cpp` scales each logical
extent using integer division: `extent * dpi / 96`. At a fractional scale this
rounds down. The reverse `Convert(NativeSize)` also truncates. A native client
size can therefore be smaller than the minimum requested by the logical layout.

The observed Single Choice minimum was `634 × 419` at 120 DPI. Forward truncation
produced `792 × 523` native pixels; reverse conversion returned `633 × 418`
logical units. The inner prompt consequently received width 599 although its
natural minimum was 600. Render-time minimum enforcement requested the same
logical minimum again, converted it to the same native size, and reread the same
bounds; repeating layout could not converge to the requested minimum.

CDB captured the constructor → `SetClientSize` → `UpdateClientSize(Size(634,419))`
path. The failure is at the logical-extent/native-size boundary, not prompt text
measurement, EazyLayout spacing or selection state. The earlier Table layout
reproduced the same 600/599 result, retained in the
[P7 historical baseline](gacui-xml-layout.md#p7-普通-table-的渐进整理).

Local upstream history identifies the truncating conversion in release commit
[`10c1178920acb29f7e2bd3711fb387df9876be59`](https://github.com/vczh-libraries/Release/commit/10c1178920acb29f7e2bd3711fb387df9876be59)
(2019-01-29). Application commit
`6fe4ea06c404e22682ea45d2a1ca8b2288787ea7`, the first experimental native-host
import, already contained it in SDK baseline `3f8b914a8f23d316314522871fa52cb532144e05`.
Commit `4b3cf6c1742264201b60491a58df7db60c13007b` subsequently used content minimums
for these owned choice dialogs. Neither the SDK upgrade `5aac6279f` nor the
P7 Table migration `57a2cdc81` introduced the truncation.

### Project-local adaptation

`aegisub_prepare_gacui_windows` in `cmake/GacuiAsyncDelay.cmake` reuses the
existing LF-normalized fingerprint and exact-once replacement guard. CMake emits
and compiles `gacui-patched/GacUI.Windows.cpp` under the build directory. A changed
upstream fingerprint or missing/duplicate source snippet fails configuration and
requires review; there is no unchecked replacement or vendor-file edit.

`WindowsForm::Convert(Size)` rounds each nonnegative extent up to the
smallest native pixel count that satisfies the requested logical size. Point and
Margin conversion and the reverse NativeSize-to-Size conversion remain unchanged.
This does not add caption-based horizontal scrolling to TextList, normalize user
window placement, or change the dialog's completion, owner or media lifetimes.

### Verification and remaining coverage

The final strict trace at the actual 120 DPI reported logical preferred
`634,419`, converted/native `793,524`, roundtrip/client `634,419`, and prompt
minimum/actual `600,20,600,20`. Twelve actual-DPI size boundaries, including zero,
small nonmultiples and the dialog's neighboring extents, were checked against
independent minimal-device-pixel and logical-roundtrip inequalities. The strict
prompt minimum assertion was retained rather than relaxed to 599.

Three bounded same-size/shrink cycles preserved exact logical/native sizes and
recovered the content minimum without drift. The four completion cases retained
one callback, native owner/focus restoration, selected-result/cancellation and
source/document invariants. Initial and expanded screenshots were inspected;
long-caption clipping and the absence of caption-based horizontal scrolling are
unchanged.

A separate owned-child CDB diagnostic exercised the SDK's 96-DPI-unaware path by
changing only that child's `InitDpiAwareness` argument from true to false once.
Actual `GetDpiForWindow` was 96; twelve extent cases, three resize cycles and all
four completion cases passed their assertions. Its prompt minimum/actual was
`480,16,480,16`. The child was intentionally stopped after those scenes: this is
not a normal full-workspace CTest pass, an application DPI-mode change, or a
global display-setting change.

Final selected regression covered 24 distinct CTests in Windows RelWithDebInfo,
including native workspace/Jump/font-picker/media, Preferences/UIA, English,
Chinese and fallback localization, large fonts, style/progress/paste/export/font
consumers, and ordinary non-trial shipping UIA. The complete C++ suite reported
2,853 passes and 23 configured skips out of 2,876 tests, with no failures. The
font consumer required its fixture to calculate the actual host layout before
publishing cached geometry; its two post-change ordinary runs passed. One earlier
round-four libass five-second wait remains an unexplained observation, not a
claimed backend repair. Inspection of the other failed result identified a
geometry mismatch, not a second timeout. The failed evidence and subsequent
comparisons are retained.

Clang-tidy completed for the changed smoke sources and generated Windows source
with no parse errors or new modernize/performance diagnostics in changed code;
unmodified upstream diagnostics were retained. CMake checks verified the exact
generated diff, fail-closed fingerprint/missing/duplicate cases, and an unchanged
output timestamp on a no-op preparation.

No all-DPI, multi-monitor, non-Windows or UI Automation shutdown acceptance is
implied. A future SDK upgrade must review the conversion and retire or revise
the guarded adaptation only with equivalent minimum-size and lifetime evidence.

## Font Collector smoke-test deadline (not an SDK defect)

The Gac Font Collector scenario introduced by
`bce4f57c97c6c3796cf3808b439941ce7564cf56` applied the generic five-second
UI-state wait to completion of the entire asynchronous font collection job.
There is no corresponding five-second job-completion contract. The first
libass run constructs a fresh full system-font catalog before publishing its
backend diagnostic; the eager catalog was introduced by
`4c7f007999d1f4cb3a1b88997c308154a9608ec1`. An empty log during this stage does
not establish that the UI or worker is stuck.

The collector-specific completion loop now uses the existing scene-wide
75-second deadline without restarting it. Job activation still has the original
five-second state wait, and each live Controls request retains the original
five-second response limit. Pending observations require the same modal owner,
window generation, run counter, disabled busy controls and pristine document.
Periodic real Controls responses verify the exact native host and geometry;
completion still requires the final log and restored controls. No backend,
application lifetime or SDK implementation was changed.

A controlled first-catalog latency replay failed the old five-second wait while
the worker continued enumerating fonts. With the corrected scenario, the same
replay completed all five collection runs and normal shutdown. Round four's
first busy observation to completion spanned 17.8 seconds, with 17 successful
live Controls probes (maximum response about 124 ms). A diagnostic copy with a
shorter ten-second scene budget failed at that total deadline while round four
was still running, confirming that job waits do not reset the scene budget.
These are controlled checks, not natural reproductions of the original slow
operation. Its particular slow system call remains unknown; no backend
performance repair is claimed. Ordinary HTTP regression retains real font
resolution, copied-byte hashes, close/reopen, owner and document checks.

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
`GuiGraphicsEvent` node: the original 1.5.0.0 dispatcher read that node's `next`
after callback return. Version 1.5.1.2 retains the executing handler and skips
detached handlers; deferred delivery still serves modal readiness and lifetime
ordering and is retained. Destruction flags prevent touching native event hosts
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

## GAC-EDITOR-MARKER-001: Current-line character markers shelved

### Decision and classification

On 2026-10-25 the user explicitly shelved current-line whitespace/invisible
character markers and policy-based error hints, declining upstream changes.
Do not restart this feature, edit vendor, or introduce a build-local SDK
interface adaptation without a new explicit decision. This is a statically
identified presentation-capability boundary, not a reproduced upstream
regression or a claim that an external issue has been filed. No introducing
bug commit was established.

The inspection was bound to application HEAD
`3632f8aa19e1a736326630906a2d0e144bfff16a` and pinned GacUI Release
`1351fc7fba67c467a058023a58abff1d1f4f6a83`. The shared
`subtitle_character_markers` scanner, display/error policies and ICU names
already exist; their availability does not establish a Gac presentation consumer.

### Confirmed stock boundaries

- `WindowsDirect2DParagraph::GetCaretBounds` returns an empty rectangle for
  positions rejected by `IsValidCaret` (`Import/GacUI.Windows.cpp:4188-4192`,
  `4299-4310`). Shaping-cluster endpoints are not independent scalar positions
  for every ZWJ/variation-selector occurrence. Nearest-caret fallback cannot
  establish distinct per-occurrence hit rectangles.
- `DocumentImageRun` and `DocumentEmbeddedObjectRun` expose replacement text;
  `ExtractTextVisitor` includes or omits it according to its mode
  (`Import/GacUI.cpp:46757-46758`, `46811-46825`). Replacing source scalars with
  these runs violates the unchanged viewer-text contract.
- The paragraph interface has source-range `SetInlineObject`, but the stock
  document consumer has no public equivalent decoration entry point
  (`Import/GacUI.h:11855-11865`, `19117-19133`, `20331`). Accessing protected
  caches or replacing the text engine was not accepted as an integration route.
- `DocumentParagraphRun` and `IGuiGraphicsParagraph` do not expose reserved
  annotation space per soft-wrapped visual line. `SetParagraphPadding` separates
  model paragraphs rather than those visual lines (`Import/GacUI.h:11564-11576`,
  `11806-11918`; `Import/GacUI.cpp:30499`). This inspection did not find a
  stock-only overlay meeting dense-marker separation, unchanged source,
  non-obscuring text and wrap/scroll/resize ownership together.

This checkout contains the generated Release Import files, not upstream Source.
Its guidelines prohibit direct edits to Import. Existing project-local runtime
adaptations are not authorization for a new header/source presentation contract.
No SDK, text-model or renderer change was made in this batch.

### Preserved work and future closure

The incomplete Preferences/View draft and fixture/oracle scaffolding were
preserved as eight tracked-file changes and three new files, then removed from
the live source tree. Exact backup bytes were checked; the six original user
dirty files remained unchanged and unstaged. See the
[shelf and restoration precautions](../artifacts/gac-character-markers-20261025/shelved/README.md)
and [closeout receipt](../artifacts/gac-character-markers-20261025/shelved-status.json).

Builds, unit-test runs, focused GUI entries, composition entries and native/CDB
diagnostics were all zero. An attempted generic XML parse failed on Gac's
existing `ez` prefix; it was not an SDK resource validation or product failure.
No feature acceptance, commit or push occurred. EDIT-13/PREF-04 remain Partial;
the delivered assistance consumers are not reopened.

Reconsider only after an explicit scope decision or a suitable SDK capability
becomes available. Any future solution must preserve original source and
grapheme editing semantics, distinguish adjacent marker occurrences, bind hover
to current source/revision, and pass real geometry plus same-session composition
acceptance. Static shared tests alone cannot close this issue.
