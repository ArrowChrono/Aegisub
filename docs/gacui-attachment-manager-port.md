# GacUI Attachment Manager port

The production `subtitle/attachment` command rejects uncommittable owner input,
applies valid owner timing drafts, then stops video before opening a modal
Attachment List. Command query enablement uses the same input gate. XML owns the
list, the single six-button row in wx order and selection-derived Extract/Delete
enablement through the generated aggregate `HasSelection` property. Raw SSA names, encoded sizes
and `[Fonts]`/`[Graphics]` groups match the wx manager; selection controls Extract
and Delete. Font and graphics open filters retain the wx contract, including its
single-extraction `.ttf` save filter even when a graphic is selected.

The host document adapter prepares all attachment bytes before changing the ASS
file, then records one `COMMIT_ATTACHMENT` through the existing document history.
Delete removes the selected indices in reverse order. Empty attach/delete and
cancelled picker requests do not commit. Existing `SubtitleHistory` attachment
snapshots handle Undo/Redo without a shared-core modification. The dialog's
Delete, Escape, Ctrl-Z and Ctrl-Y use the key-down-only shortcut manager.
Undo/Redo dispatch through the editor host so its body and grid synchronize with
restored document history. The shortcuts are inactive while a nested picker has
disabled the manager. Opening prepares timing history before attachment history,
so modal Undo first reverses attachments while preserving the prepared timing;
a second Undo can reverse timing itself. Cancelled pickers and closing add no history.

Multi-open and single-save use the existing native SDK file service. Multiple
extraction uses the existing real `RequestSelectDirectory` shell adapter, followed
by `AssAttachment::Extract` for each selected item; no directory answer is injected.
The font-collector destination is persisted only after accepted extraction.

## Opt-in end-to-end fixture

From the repository root, in an already configured GacUI automation build:

```powershell
cmake --build build-gacui --config RelWithDebInfo --target gacui-attachment-manager-http-smoke --parallel
ctest --test-dir build-gacui -C RelWithDebInfo -R '^gacui_attachment_manager_http_smoke$' --output-on-failure
```

The HTTP runner uses the existing inactive private desktop supervisor. The SDK's
predefined open/save dialogs are genuine hosted windows, not canned file-picker
results. Inputs are small explicitly generated binary payloads (the `.ttf` fixture
bytes are deliberately not an installed or real user's font). Native text entry
selects two font files through the SDK's quoted semicolon filename syntax; real
list selection/Delete/Undo/Redo exercise the production manager. Native owner
timing entry also checks invalid query/runtime gating, pre-opening draft preparation,
and separate attachment/timing Undo history. An independent
PowerShell SSA encoding oracle checks raw names, groups and encoded sizes; saved
extraction bytes are compared to the independent source payload. Final subtitle
and style lines are compared with the repository fixture.

Artifacts include request/response logs, per-state JSON observations, a native
rendered dialog BMP, the extracted font bytes, final ASS, isolated profile, fixture
exit result and supervisor/result JSON. Total process and per-request deadlines
are finite; timeout fails rather than retrying indefinitely.

## Real shell multi-extraction

`gacui_attachment_manager_shell_smoke` runs the same production fixture with a
separate bounded inactive-desktop driver. It selects two imported fonts while
leaving a graphic unselected, discovers the actual native folder dialog and
verifies its PID, desktop, direct owner, class and control ancestry before any
input. Native Edit text entry and actual Cancel/OK buttons drive the Shell;
there is no canned directory response or test-side BFFM selection injection.
The accept result writes exactly the selected raw font names with independent
source SHA256 values. Cancel and accept preserve the observed ASS groups,
project properties, revision, dirty state, history and selection; only an
accepted destination updates the existing option.

The native runner preserves OS USERPROFILE/APPDATA/LOCALAPPDATA. The fixture's
explicit AppRuntime user/local directory overrides keep application settings
and logs in the run's artifact directory, and TEMP/TMP remain isolated. Replacing
OS profile variables before the first Shell namespace initialization prevented
the legacy dialog from creating in this environment; changing them afterwards
was ineffective in the same process. Fresh-process comparison distinguished
that harness failure from a production-service change. The existing Gac service
and vendor COM initialization are unchanged.

Multi-file extraction follows wx's incremental write contract: a later write
failure may leave earlier files written. It is not a filesystem transaction.
The loader does prepare all new attachment bytes before document mutation; that
separate guarantee must not be confused with extraction rollback.

## Central validation and coverage limits

RelWithDebInfo `AegisubGac` and the attachment HTTP fixture were built. The
representative HTTP scene passed with native owner input preparation, actual
open/save controls, independent SSA encoding and file bytes, multi-select
Delete, separate Undo/Redo transactions and complete saved subtitle/style rows.
The real native shell scene passed with Cancel and accepted multi-extraction,
normal exit, full observed model equality and exact independent output hashes.
Fresh main-window and shell captures were reviewed for the table, single-row
button order and intact native tree/path/choice controls. XML owns selection-
derived enablement; a percentage spacer keeps Help/Close compact rather than
stretching the final button across all remaining space.

The eleven registered attachment HTTP/shell, editor/grid/workspace/document,
collector, Timing Processor, Styling Assistant and two Translation regression
scenes passed together. The complete C++ gate ran 2825 cases: 2789 passed,
36 existing skips. Changed
C++ sources were checked using a separate clang-tidy database; new owned
modernize/performance diagnostics were resolved without unrelated cleanup.
Evidence is reproducible under the build directory: `attachment-central-core-gate.log`, `attachment-central-regressions.log`, `attachment-central-final-*.log`
and `artifacts/gacui-attachment-manager-{http,shell-http}-*/`. Native shell runs
also emit before/after snapshots, HWND ownership, folder controls, captures and
SHA256 manifests. Failed/diagnostic runs are retained, not used as passing proof.

Active Workspace video stop, native OPENFILENAME file-picker skin, owner teardown
inside an open picker, partial write errors, unavailable storage, empty/existing
or duplicate attachments and actual incomplete IME/body input remain outside
these executed scenes. The SDK predefined open/save windows are genuine hosted
controls, but are not proof of the production Windows file-picker skin. The
classic folder API's documented COM apartment assumptions remain an existing
adapter risk; this validation did not change that service or claim future
platform compatibility from one Windows environment.
