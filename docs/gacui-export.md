# GacUI subtitle export

The retained built-in Export workflow is centrally integrated, with its historical
RelWithDebInfo x64 verification recorded below. Current Gac also has Lua export
filter/configuration adapters and the XML EBU interactive options form. These are
not blanket missing features, and their presence is not complete wx export parity.
See the [current roadmap reconciliation](gacui-probe-progress.md#current-roadmap-reconciliation),
the [Automation port boundary](gacui-automation-port.md) and
[EBU export options](gacui-ebu-export-options.md) for their separate scopes.
This reconciliation is a source audit, not a new execution of those acceptance
scenarios or a repair claim for Save As/file-replacement failures. The port reuses
existing shared timing, style, charset and writer algorithms.

## Retained behavior

File > Export opens a generated native dialog with the two retained built-ins,
Transform Framerate and Fix Styles, plus filters supplied by the active Lua
session. Selection, descriptions, Move Up/Down,
Select All/None, all CFR/VFR/Reverse/From video settings and charset selection
are wired to a host-local DTO. Filters execute in visual order on a copied ASS.
The same shared writer ExportFile path is used as wx. It receives the transformed
destination framerate and selected charset, including interactive format FPS
choices. A canceled format choice is recorded even if a writer returns void.

The shared charset aliases distinguish `Unicode (UTF-16)` (`utf-16`) from
`Unicode (UTF-16BE)` and `Unicode (UTF-16LE)`. The Windows GNU libiconv 1.18
converter writes generic UTF-16 in big-endian order with a byte-order mark.
The native scenario therefore selects the generic option, checks its actual
index and displayed text, requires the exact `FE FF` BOM and verifies the
complete independently specified payload decoded as big-endian UTF-16.
Explicit little-endian output is a separate charset choice; the generic option
is not a promise of LE output. This follows `libaegisub/include/libaegisub/charsets.def`,
`libaegisub/common/charset_conv.cpp`, `src/text_file_writer.cpp` and the
libiconv 1.18 `lib/utf16.h` output contract.

Input is destination and Output is source, matching the retained wx convention.
Reverse swaps them after selecting constant output or project timecodes.
From video uses project timecodes FPS; initial Input uses provider FPS when
available and otherwise project timecodes or 23.976. Invalid rate drafts are
rejected before opening Save. Equal FPS does not bypass traversal: override
parsing and text reconstruction are retained. Unloaded backend FPS returns
before traversal; the UI requires loaded timecodes for Variable output.

The initial built-in-only increment did not execute Automation filters. That
historical boundary is superseded by `AutomationSession::ExportContext`,
`EditorWindow::ShowExport` and the `ExportDialog` script-configuration and worker
adapters. The export lease keeps the referenced scripts and filters alive through
completion; checked Lua filters execute against the export snapshot rather than
the live document. The Automation topic retains the lifecycle and persistence
limits and its own historical acceptance evidence.
Unrecognized stored filter names remain opaque preferences and survive closing
or exporting; they are not silently treated as executed filters. New dialog
openings use filter priority order and restore checked membership, as wx does.

The stock native save service and message service are used. The HTTP fixture
substitutes SDK FakeDialogService, which creates the SDK's real predefined
Save/message windows; it does not supply fixed paths, answers or fake writers.
All input goes through native HTTP automation in an isolated desktop. Choice
uses the production GacUI SingleChoiceDialog and a stop-aware worker bridge.
Keyboard side effects use the SDK key-down shortcut manager only.

Legal pending timing drafts commit through existing editor/history before the
ASS snapshot is copied; invalid timing/Unicode drafts block the command. Live
body edits already use the existing document transaction path. Preparing this
snapshot may therefore legitimately commit a pending draft. Filtering/writing
cannot mutate owner rows, styles, attachments, history, selection or filename.

Closing the export dialog persists checked filter preferences, including Cancel.
After the Save picker accepts, encoding persists before the writer attempt.
These preference effects do not create document history entries. Save-picker
Cancel leaves the export dialog open and does not change encoding. Writer
attempt completion closes the export dialog even on cancel or error, matching
wx. No partial-output cleanup or mid-write cancellation guarantee is invented.
The shared `agi::io::Save` writer closes a temporary file before renaming it to
the destination. Its existing Windows access-denied rename mapping reports
`Access denied to path: ` followed by the temporary source path, not a raw
Windows sharing-violation message. A failed rename can retain that completed
temporary file; only explicit `Save::Cancel()` removes it. The locked-file
scenario independently records the directory before writing, requires exactly
one new nonempty `locked_tmp_[0-9a-f]{8}.ass` artifact, and builds the exact
message expectation from that file's filesystem identity and the shared error
format. It does not extract an expected path from the candidate message. These
are existing wx/shared boundaries, not a new GacUI writer bug or a new cleanup
guarantee; see `libaegisub/common/io.cpp`, `libaegisub/common/fs.cpp` and
`libaegisub/include/libaegisub/fs.h`.
EBU uses the existing core persisted export settings and now obtains interactive
choices through `ExportDialog::ShowEbuOptions` and `EbuExportOptionsDialog`.
`ExportSubtitleSnapshot` supplies the local EBU writer adapter; this does not
replace the shared conversion algorithm or imply validation of every writer.

## Bounded native verification

`AEGISUB_GACUI_AUTOMATION_TRIAL=ON` enables the opt-in
`test-gacui-export-http` target and `gacui_export_http_smoke` CTest scenario.
Use the established Gac build configuration. Run from the repository root:

```powershell
cmake --build build-dir --config RelWithDebInfo --target test-gacui-export-http
./tests/smoke/run-gacui-windows-automation-smoke.ps1 `
  -Executable build-dir/RelWithDebInfo/test-gacui-export-http.exe `
  -ArtifactsRoot build-dir/artifacts/export -Transport http -Scenario export -CaptureDialogs
```

Use the configured GacUI build directory instead if different; do not reconfigure
an existing user build merely to run this scenario. The supervisor and each
state wait have finite deadlines. The runner writes result JSON, published
native observations, process logs and actual exported output files into a fresh
artifact directory. The C++ fixture uses the real production File menu, dialog,
DTO, shared filters and writers; stock SDK Save/error windows are observed by
actual native host identity and geometry.

The native scenario covers a six-event multilingual ASS and a real loaded
graphic attachment, checked membership,
selection/reordering, save-picker Cancel, CFR 25-to-50 transformation with
independent complete event/tag literals, Fix Styles, actual pipeline-stage
order, writer FPS, ASS project-garbage/extradata omission, TXT Unicode literals,
UTF-16 BOM/decoded literals, 50-to-25 Reverse, 23.976-to-25, equal-25 traversal
and leading-zero tag canonicalization, reverse 25-to-23.976, real default-provider
VFR video opening, all 64 independent PTS, variable output/From video defaults,
complete VFR event/tag/tail literals, unloaded Workspace defaults and actual
MicroDVD FPS choice Cancel/accepted PAL with complete overlap/frame literals,
unknown-format and exclusive-file unwritable errors, invalid ordered timing
draft command blocking and valid disjoint-selection draft commit/Undo.
Owner identity/content/history/selection, filename and attachment invariants
are observed. The extended Export supervisor has a finite 180-second total
budget (175-second supervisor worker wait and 170-second worker scenario
deadline). The extended representative matrix gets this finite total scene
budget; other scenarios retain their 75-second worker deadline. Each existing
state/request deadline and assertion remains unchanged. Source-level observations
are not proof that this scenario has run successfully.

## Accepted retained-workflow evidence

The final native run on 2026-10-08 completed ten representative assertion groups
with normal integer-zero process exit. Reproducible artifacts are in
`build-gacui/artifacts/gacui-automation-export-http-31683fb66e58462aaff7e2f82be261d1`:
immutable state snapshots, native request/response records, actual ASS/TXT/
MicroDVD output files, independent literal comparisons, the retained failed
rename artifact, and four original BMP captures. The integrator reviewed the
CFR form, real charset popup and both writer-error windows. The form retains
wx's one-row filter buttons and inline charset controls; its XML DocumentViewer
wraps descriptions and starts changed descriptions at their first line without
resetting an unchanged user viewport.

The actual stock overwrite OKCancel confirmation and writer-error modal are
separate transactions. Exact title/text, creation/return counts and disabled
owners are checked before input. Geometry is collected with the composition's
pure layout calculation, not the host helper that round-trips native client
size; input still requires the same exact native host identity and bounds.
Invalid timing is recovered by editing the actual time field back to its
baseline value, not by exposing the hidden migration-only Discard button.
VFR controls are tested only after their real filter is enabled.

The final production host/fixture build and Editor, Workspace, menu and Export
native regressions passed. The complete C++ gate ran 2825 cases: 2789 passed
and 36 existing prerequisite-dependent tests skipped. Separate clang-tidy
completed without new owned modernize/performance findings. These results
apply to the retained workflow, not every shared writer or all wx options.

## Remaining coverage and capability limits

Additional native coverage remains for a deterministically observed
pending-video-open operation, nonempty transient-font preservation,
invalid Unicode input, other DPI settings, minimum-size
clipping and complete keyboard/accessibility navigation. The current scenario
observes a null transient-font resource only. Unloaded Workspace defaults and
MicroDVD prompting are not a direct backend unloaded-FPS traversal test.

Lua export execution and EBU prompting are present in the current source. Their
focused topics, linked above, distinguish those adapters from remaining lifecycle,
configuration and native coverage limits; preserving an unknown filter name alone
still is not evidence that the filter executed.
Workspace now supports external timecodes and keyframes through the existing
filepicker. The dedicated native file scene distinguishes raw video input FPS
from an effective external VFR timeline; see `docs/gacui-timeline-files.md` for
its evidence and remaining linked-file/Recent-menu limits.
Neither resource generation, compilation, the CFR Reverse tests nor the normal
VFR test closes the remaining coverage limits. Historical native results below
remain scoped to their recorded source, binary and configuration, not complete
wx export parity or fresh verification of the companion exp merge.

## Additional Export boundary evidence

The native extension on 2026-10-08 completed twelve assertion groups with normal
integer-zero exit. Fresh artifacts are in
`build-gacui/artifacts/gacui-automation-export-http-cb6c1144361e4f2d899511219b46e6e0`.
Ordinary Cancel and native caption Close retain checked filter membership but
not an unconfirmed charset change. Reopening restores that membership and the
previous charset. Cancelling Save after changing charset retains the open draft
without persisting charset or changing owner content/history.

The caption test first resolves the actual HTTP hit-test composition, then
selects the owned inactive desktop on a dedicated native thread. Enumeration
requires a unique visible, enabled Export HWND with the fixture PID, exact title
and published handle before posting `WM_SYSCOMMAND/SC_CLOSE`. This exercises
native closing rather than invoking the dialog's Cancel handler; it neither
switches the input desktop nor sends global input.

Reverse VFR uses the real provider's 64 timecodes as the destination and CFR25
as the source. Checks compare all six serialized ASS events and timing tags
against independently calculated literals, including averaged tail padding and
the ASS centisecond boundary. Complete writer PTS, numerator, denominator, last
timestamp, drop-frame flag and filter order are observed. No shared timing or
export algorithm was changed. The integrator reviewed all six fresh original
captures, including the unchecked form and Reverse VFR controls; these captures
do not establish other-DPI, minimum-size or accessibility coverage.
