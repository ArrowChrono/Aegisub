# UI-07 default tool menu reachability

## Scope and ownership

This historical candidate was based on `e1764a000` in the VIDEO-03 worktree.
It adds only two XML leaves and two existing editor-command mappings:

- Subtitle: Swap Lines → **Select Lines...** → Select All.
- Timing: Shift Times... → **Timing Post-Processor...** → Kanji Timer...
  Shift to Current Frame and Snap to Scene retain their relative order.

The labels translate the existing `Select Lines` and `Timing Post-Processor`
gettext display msgids before appending an ellipsis. Workflow string concat is
XML-escaped as `&amp;`; the independent XML access keys are E and T. There is no
new default chord or Select Lines toolbar button.

No command implementation, dispatcher or dialog owner was added. The generic
`editor_items` binding continues to use `EditorWindow::QueryCommand` and
`ExecuteCommand`. Select Lines retains its editable-owner modeless singleton and
committed-text matcher. Timing Post-Processor retains its modal, revision and
deferred-completion boundary. A valid timing draft still commits before that
processor opens; Cancel does not undo this pre-entry commit.

This does not implement `video/focus_seek`, change shared algorithms, theme
Restore or Close/Exit, or modify another worktree's build directory. VIDEO-03's
preexisting dirty changes and accepted runtime remain independently preserved.

Current status: committed as `011f67b83` and merged in `318324c18`; fresh
post-merge workspace and media suites passed. The [four-task integration record](gacui-four-task-integration.md)
separates those runs from the historical candidate results below.

## Native behavior acceptance

| Requirement | Evidence |
| --- | --- |
| Actual leaves, command/popup identity, reference adjacency and no-document native refusal | `WorkspaceUi07NativeMenuInventoryAndNoDocumentGuards` passed |
| Native Subtitle entry, same modeless native singleton, editable owner, regex Apply, unapplied-query Cancel, pending draft, complete events and global Undo/Redo state preservation | `WorkspaceUi07SelectLinesNativeSingletonPreservesDraftAndHistory` passed |
| Native Timing entry, invalid-draft/loading/competing-modal guards, pending completion, clean Cancel, exact selected-only lead-out and one native Undo | `WorkspaceUi07TimingPostProcessorNativeModalCancelApplyUndo` passed |
| Exactly 98 editor menu mappings, both labels/access keys/live guards/real popups and adjacent tool grouping | `EditorMenusUseXmlLeavesAndNativeSharedDocumentCommands` passed in the full media regression |

The Timing case owns a separate real WorkspaceWindow/document so its Apply does
not destroy the main fixture's existing redo branch. Its independent literal
oracle changes only the first event end from 990 to 1090 ms; the second stays
1000–2800 ms. It checks full serialized events and exactly one content commit,
then restores all event data with one native Undo. Shared events, revisions,
selection/history and rendered subtitle pixels survive local-window teardown.

Select Lines actually matches both committed events using regex `MMMM|WWW`,
preserving the same active row and pending timing draft. Unapplied-query Cancel
leaves that selection and committed content/history unchanged. The final owner
artifact records a null Win32 GetParent result but exact expected GW_OWNER and
framework-parent identity, confirming the corrected observation contract.

## Validation and retained failures

All runs use this worktree's own build directories. Artifacts are under
`build-dir/artifacts/ui07`; `protocol.json` owns the launch budget. The other
close/exit chat was allowed to finish before each GUI slot. No message was sent
to that chat and no shared build directory was written.

| Stage | Actual result |
| --- | --- |
| Test-first old-product workspace build | Exit 0, 31.153 s; EXE/PDB, DLLs and `runtimes` saved before product edits |
| Initial candidate resource build | Exit 1, 31.270 s: Workflow rejects numeric String `+`; raw failure retained |
| Corrected product workspace + media build | Exit 0, 140.308 s |
| Workspace-only owner-oracle rebuild | Exit 0, 29.756 s; product and media target unchanged |
| Workspace run 1: preserved old product | 10 existing PASS, then missing first Subtitle/Select Lines leaf assertion; worker 1, no timeout. Timing route was not reached |
| Workspace run 2: candidate | 50 PASS, including the new menu/no-document case, then new test's incorrect native-owner query; worker 1, no timeout. Reentry/Apply/Cancel and new Timing case were not reached |
| Workspace run 3: corrected owner oracle | `gacui_workspace_smoke`: **64 PASS**, exact ordered inventory, final `STATUS passed`; JUnit 40.2618 s |
| Single media regression | `gacui_media_commands_smoke`: **29 PASS**, exact ordered inventory, final `STATUS passed`; JUnit 41.8726 s, including all four VIDEO-03 navigation markers |

Run 2 used Win32 GetParent to query an ordinary top-level window's owner. The
vendored SDK establishes GWLP_HWNDPARENT and removes WS_POPUP for normal windows;
[Win32's documented owner query](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-getparent)
is GetWindow with GW_OWNER. The fixture now requires both that exact HWND and
framework INativeWindow parent identity, retaining all other behavior assertions.
It also writes and explicitly closes `ui07-select-lines-owner.tsv` before the
assertion. Run 2 did not record the query values; the null result above belongs
only to run 3. No product fix or tolerance was introduced to satisfy the test.

The old-product run and first candidate shared the same frozen test source.
The final harness differs only by this owner-query correction/diagnostic output;
do not call the full red/green pair byte-identical. The first two runner stderr
logs also retain subsequent incomplete-toolbar-UIA checks after early exit;
those are not the first failure or a process timeout.

Workspace GUI budget is **3/3 consumed**, media **1/1 consumed**, automatic retries
**0**. All failures remain preserved. Each new case retains one nonresettable
15-second total deadline; runner 120 s / CTest 135 s are unchanged. Both successful
supervisors report worker 0, no timeout, private desktop and `global_input=false`.
No additional native launch is authorized by this record.

Other checks:

- Existing complete C++ suite rerun: **2,828 cases, 2,778 passed, 50 skipped,
  zero failures/errors/disabled**. RelWithDebInfo, wx host ON, GacUI/Skia OFF;
  unchanged shared sources and unit executable were verified before reuse.
  This does not prove GacUI behavior or the skipped optional runtimes.
- Full-config clang-tidy completed for layout / final workspace / media smoke:
  exit 0, 17.141 / 203.687 / 84.406 s, no timeout, zero new owned modernize,
  performance or analyzer diagnostics. Final workspace has 56 changed-line
  readability warnings; this is not warning-clean. Bugprone was not enabled.
  The earlier 184.437 s workspace analysis and all intermediate evidence remain.
- `protected-video03-check.json` confirms the original VIDEO-03 patch still
  reverse-checks and its scoped document is unchanged. Its accepted executable
  is preserved under `build-dir/artifacts/video03/accepted-runtime` rather than
  relying on the reused live build output path.

Reproduction and evidence identities:

- `test-first-source.patch`, `baseline-runtime-receipt.json` and `baseline/`
  bind run 1; `candidate-source.patch`, `candidate-identity.json` and
  `candidate-run02-runtime/` preserve run 2.
- `candidate-run03-source.patch`, `candidate-run03-identity.json`,
  `workspace-final-junit.xml`, `workspace-final-run-directory.txt` and
  `workspace-final-audit.json` bind the successful workspace run.
- `media-tested-source.patch`, `media-regression-identity.json`,
  `media-regression-junit.xml` and `media-regression-audit.json` bind media.
- Each run directory retains its complete report/supervisor; successful workspace
  also retains populated menu, selection, owner and timing TSV artifacts.

## Coverage boundary

This section records acceptance of the then-unmerged Windows x64 RelWithDebInfo
candidate, not the later post-merge runs. The cases do not prove translated-locale rendering,
actual Alt-key activation, valid-draft pre-entry commit, media/keyframe processor
combinations, other DPI settings or non-Windows hosts. Gettext keys and XML access
keys are inspected; actual English values are pinned by the media inventory.
Historical tool passes do not substitute for this menu-entry composition or the
separate [post-merge verification](gacui-four-task-integration.md).
