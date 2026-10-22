# Workspace subtitle-file drop (FILE-06)

> Historical batch record. The single-positional startup restriction and
> subtitle-only drop scope below are superseded by the current
> [single-project aggregation contract](gacui-project-input.md). Retained original
> failures and acceptance remain evidence for their original source version.

## Selected batch and remaining ownership

This batch adds Windows native file drops to the existing single Gac workspace.
A single dropped path goes directly to the ordinary replacement consumer. A
multiple-file drop presents an explicit **one-of-N** selection before any dirty
decision; only the selected path is opened. The chooser explicitly says that
other files will not be opened. It is not a queue of implicit replacements or a
multi-document session manager.

The existing single positional startup filename contract remains unchanged,
including `--`, invocation-relative Unicode paths, initialization completion and
explicit rejection of multiple startup operands. Multiple startup operands,
multi-document/application ownership, directory traversal and wx-style mixed
media/project drop classification remain separate FILE-06 work. Unsupported
selected paths use ordinary reader errors rather than being silently filtered.

## Native and editor boundaries

The application owns the native drop registration and subclass; no Gac vendor
sources are changed. Native `WM_DROPFILES` payloads are copied into owned paths
and released with `DragFinish` before invoking the editor or the error sink.
Registration is detached before workspace teardown; native-window destruction
also clears the borrowed handle. The native adapter does not choose a reader or
own document replacement.

The workspace accepts drops only after actual script initialization completion
and while the existing editor owner allows input. A drop delivered during a
modal, pending completion or active load is consumed without mutation or replay;
there is no deferred drop queue. Initialization retains its existing
report-and-recover policy rather than adding a second readiness state.

`EditorWindow::OpenPaths` takes an owned list, resolves each path to an absolute
lexically normalized path, and preserves input order and duplicates. Labels put
the filename first; distinct paths with equal filenames append the shortest
distinguishing trailing parent suffix, including the root only when needed.
Exact duplicate paths retain identical labels and separate indices. The owned
full paths, not display labels, determine selection and adoption. Empty filenames
use their full normalized path as a display fallback. An empty list is a no-op; an empty element is an
invalid contract, not a request to open the current directory. Existence and
format are checked by the ordinary loader after selection, not by a second
intake filter.

The multi-path chooser owns its candidates. Cancel, Escape, window close and an
invalid selection do not reach the dirty prompt, start a reader, flush editing
drafts or change MRU/configuration. Both its open and deferred-completion states
block competing commands and shutdown. Before handoff, the callback checks the
editor lifetime, original document revision and path; a stale selection cannot
replace a newer document.

After selection, ordinary `OpenPath` remains the sole owner of dirty Save /
Discard / Cancel, TXT options, MicroDVD FPS, Matroska track/runner interaction,
worker cancellation, source backup, adoption and MRU. Accepted TXT settings keep
their existing shared configuration and normal-exit persistence policy; the
drop consumer does not introduce rollback or an immediate flush. Input encoding
still follows ordinary automatic detection, not a remembered charset override.

Source backup eligibility is the source writer's `CanSave`, not the editor's
conversion-only Save policy. The rich ASS sources in this workflow receive
byte-exact backups. TXT's writer always rejects direct save, and the tagged
MicroDVD fixture fails its inherited writer check; neither should acquire a new
original backup. All source bytes must still remain unchanged. A recovery catalog
accepting an authored `.ORIGINAL.txt` does not prove automatic TXT backup creation.

## Acceptance protocol

Tests are authored before the corresponding editor and native implementation.
The predeclared allowance is at most three complete native drop-composition
CTests, four directed editor/workspace CTest cycles and two complete C++ runs.
Native worker/supervisor/CTest limits are 600/610/625 seconds, with one run
attempt and an immutable scene deadline. Failed attempts and static/build
failures remain retained; exhausting an allowance requires explicit approval.

## Retained failures and corrective evidence

- Trial build 1 failed because the native-message test fixture omitted the Shell
  header defining `DROPFILES`; adding that test include resolved the compilation.
- Directed cycle 1 failed both runner inventories despite both raw applications
  reporting success. The runner listed new PASS names in a different order from
  actual execution. Exact offline comparison corrected the inventory only; the
  original failed result remains failed. Cycles 2 (editor/workspace) and 3
  (final workspace test-only static cleanup) passed.
- Native cycle 1 passed the first five scenes and complete TXT adoption, then
  failed an incorrect test expectation that every loaded TXT creates an original
  backup. Source-writer eligibility is the actual policy. The corrected oracle
  retains four exact positive/negative backup receipts and all source-byte checks;
  it does not change the writer or remove a failed scene. The same audit corrects
  the producer-versus-catalog wording introduced in `c12ed4319`'s recovery record.
- Native cycle 2 passed all nine scenes, but actual screenshot review rejected
  the product UX: full-path labels were clipped to an identical directory prefix,
  hiding every filename. The original green CTest and the separate visual failure
  are retained. This batch's initial `OpenPaths` presentation caused the defect;
  it was not present in the parent commit. Compact filename-first disambiguation
  fixes the owning presentation boundary without changing generic choice dialogs
  or replacement/adoption. Tests pin literal labels independently of input paths.

A text node's full string and viewport-sized allocation do not prove visible ink.
Final selection UX therefore requires review of the actual compact-label image,
not merely another geometry containment assertion. Exceptional filenames or
parent suffixes can themselves be very long; this batch does not certify universal
arbitrary-path fit or provide a full-path detail viewer.

## Final-source acceptance

The selected batch passed on Windows x64 RelWithDebInfo:

- Final directed cycle **4/4**: `gacui_editor_smoke` and
  `gacui_workspace_smoke` passed **2/2**, 37.29 seconds. Raw inventories are
  **122 editor PASS** and **57 workspace PASS**, both `STATUS passed`, no SKIPs.
- Final complete native cycle **3/3**: `gacui_file_drop_http_smoke` passed,
  42.76 seconds CTest / 41,090 ms worker. All **nine exact scenes**, **13 real
  drop receipts**, **six chooser receipts**, **four backup-policy receipts**,
  **five preserved sources**, **four native UIA requests** and **two distinct
  zero-exit normal processes** passed. Accepted TXT settings persisted across
  the shared-profile restart. Supervisor completed without timeout.
- Root inspected all **six actual final chooser images**: filenames are fully
  readable and choices are meaningful. Identical `chosen.ass` entries are the
  intentionally preserved duplicate path. The C++ witnesses additionally prove
  distinct same-basename parent suffixes, common trailing parents and differing
  roots without changing selected full-path ownership.
- Complete C++ run **1/2**: **2,955 tests / 294 suites**, **2,933 passed**,
  **22 skipped**. The core sources were unchanged by the subsequent Gac-only
  label correction. No second complete core run was needed or claimed.
- Final trial editor/workspace/application and non-trial application builds
  passed. All five changed C++ translation units were checked with clang-tidy;
  no new changed-line modernize-/performance- diagnostics remain. The initial
  workspace test-only callback/reference/reserve warnings and all original logs
  remain retained.

The allowances were not reset: three complete native attempts, four directed
cycles and one complete C++ run were consumed. No extra runtime attempt was
used. The original failures, native2's green-but-visually-rejected result and
synthetic offline projections retain their distinct meanings. Final evidence is
`native-3-summary.json`, `native-3.xml`, `directed-4.xml`, final raw reports and
`static-final-summary.json` under the artifact roots described below; the older
`native-final-summary.json` summarizes native2, not final visual acceptance.

## Reproducing the bounded acceptance

Use the existing RelWithDebInfo build configuration, with the Automation trial
already enabled for the native harness. Do not reuse these commands as authority
to exceed a declared allowance:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo --target gacui-editor-smoke gacui-workspace-smoke AegisubGac --parallel
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo -R '^gacui_(editor|workspace)_smoke$' --output-on-failure
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo -R '^gacui_file_drop_http_smoke$' --output-on-failure
cmake --build build-dir --config RelWithDebInfo --target test-aegisub --parallel
```

The `test-aegisub` target itself executes the complete C++ suite. Native raw
reports, Controls, receipts, images and profiles are generated under the trial
build's `artifacts/file06-drop`; retained build/static/CTest protocol, failed
attempts, script snapshots and offline checks are under
`build-gacui/artifacts/file06-drop`. Reports distinguish original failed attempts
from later corrections and synthetic offline projection from actual execution.

## Behavior evidence map

| Requirement | Evidence |
| --- | --- |
| Empty/single path contract and original owned path | `EditorDroppedPathsRejectEmptyElementBeforeIntake`; `EditorDroppedPathsEmptyAndSingleUseSharedOpenPolicy` |
| Owned ordered unfiltered one-of-N, duplicate paths and readable disambiguation | `EditorDroppedPathsOwnOrderedUnfilteredAbsoluteChoicesBeforeDirtyPrompt`; `EntryFileDropBatchCancelPrecedesDirtyAndRetainsOrderedDuplicatePaths`; actual final picker image review |
| Cancel/Escape/close/pending gate and stale document | `EditorDroppedPathsInvalidSelectionCancelEscapeAndCloseRetainDirtyOwner`; `EditorDroppedPathsRejectStaleDocumentSelectionBeforeDirtyHandoff` |
| Dirty cancel, reader error, worker cancel and busy drops | `EditorDroppedPathsDirtyCancelFailureAndWorkerCancelRetainOwner`; `EntryFileDropSelectedDirtyCancelAndBusyDropRetainCompleteOwner`; `EntryFileDropDefaultZeroAndUnfilteredInvalidChoicesUseOrdinaryErrors` |
| TXT options/configuration snapshots and MicroDVD FPS | `EditorDroppedPathsTxtSelectionUsesOwnedOptionsAndSharedAdoption`; `EditorDroppedPathsMicroDvdSelectionUsesOwnedFpsAndSharedAdoption`; `EntryFileDropTxtCancelBusyAndAcceptShareOwnedImportSettings`; `EntryFileDropMicrodvdCancelAndAcceptUseExactFrameBoundaries` |
| Windows Unicode/order/duplicates/release and reentrant teardown | `NativeFileDropUnicodeOrderDuplicatesAndReleaseBeforeDelivery`; `NativeFileDropEmptyPayloadDeliveredAndReleased`; `NativeFileDropCallbackFailureReportedAfterRelease`; `NativeFileDropUnbindRebindAndNativeDestroyLifetime` |
| Pre-initialization drop rejection with no replay | `WorkspacePendingStartupRejectsCompetingInputsAndPreShowDestruction` |
| Startup, selected ASS, conversion/Save/Recent/source policy and same-profile restart | `EntryFileDropSingleStartupRetainsCompleteRichAssBaseline`; `EntryFileDropSingleAndSelectedBatchAdoptOnlyChosenCompleteAss`; `EntryFileDropConversionSaveRecentAndSourceBackupsCompose`; `EntryFileDropSameProfileRestartAndTwoNormalExitsRetainSavedContent` |

## Explicit verification limits

The native test posts genuine cross-process `WM_DROPFILES` messages to the owned
registered window on an isolated inactive desktop. It is not an Explorer mouse
drag gesture test. Native-query failure/fuzz injection, multi-DPI rendering,
Linux/macOS, Debug, sanitizers and an arbitrary-long-label detail affordance are
not certified. Matroska's existing shared runner is reused, not independently
rerun as a new dropped-container matrix. None of these limits changes the
separate startup/multi-document/mixed-media inventory above.
