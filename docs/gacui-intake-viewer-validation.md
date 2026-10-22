# Intake and tools validation after the shared body viewer

## Scope and version boundary

This is a separate acceptance repair after completed FILE-06 commit `9d5ab8622`,
not a new reader or a reopening of its closed retry allowance. The user selected
existing integration/acceptance gaps before additional product capabilities.

Shared-editor commit `7052bef9c` changed `editBody` from `MultilineTextBox` to
`DocumentViewer`. The original field remains a different selectable text box.
Three excluded native consumers still identified the editable body by the old
ancestry. Their full-content checks were sound, but could never establish the
actual new body binding. Charset and Matroska consequently exhausted their
existing twenty-second adoption wait; tools rejected a correct native bookmark.

Only `Char-EditorBinding`, `Mkv-EditorBinding` and `Tools-Bookmark` change:

- Charset/Matroska reuse `Grid-NativeBodies` with **independent literal**
  `editor_bodies`, retaining complete events, styles, script info, extradata,
  attachments, row identity, exact timing/mode, history and MRU assertions.
- Tools keeps its existing Sample API and imports. It requires the observed
  main-window identity, exact published body allocation, exactly one actual
  `DocumentViewer` body, full decoded text and main/viewer containment. Both
  native UTF-16 selection endpoints and the document bookmark/insertion oracle
  remain exact.
- All use the already always-loaded `Entry-BodyText` decoder, preserving stock
  whitespace tokens. Generic caption/list-label decoding is not changed.

There is no product, reader, configuration, fixture, scenario-inventory,
deadline or CMake-source change. The RelWithDebInfo Automation-trial executable
is unchanged from the accepted merged FILE-06 product; its key fingerprint and
the tested three-file patch are retained. No C++ rebuild, component rerun or new
full-C++ result is claimed for this PowerShell-only repair.

## Bounded red and green evidence

The predeclared allowance was **three complete serial cycles**, each containing
exactly these three CTests once. Worker/supervisor/CTest limits remained
**600/610/625 seconds**. Two cycles were used; the third was not executed.

| CTest | Cycle 1: unchanged red baseline | Cycle 2: final source |
| --- | --- | --- |
| `gacui_entry_charset_http_smoke` | FAIL, 50.81 s; three cancellations passed, body-binding wait failed | PASS, 46.18 s; nine exact cases, two normal exits |
| `gacui_entry_matroska_http_smoke` | FAIL, 42.74 s; track cancellation passed, body-binding wait failed | PASS, 40.55 s; nine exact cases, three normal exits |
| `gacui_entry_tools_workflow_http_smoke` | FAIL, 40.01 s; first five cases passed, bookmark binding failed | PASS, 113.65 s; twelve exact cases, two normal exits |

Cycle 1 exited CTest 8; all three failures and complete CDB dumps/logs remain.
Actual retained state/Controls prove the full literal content and published
fields/ranges were already correct, with exactly one strict viewer match. Those
snapshots contain no whitespace tokens: their failure is obsolete topology, not
an observed decoder defect. A separate prospective styled/space/tab/astral
corpus establishes the decoder and UTF-16 rejection partitions.

Before edits, 28 prospective checks passed. After edits, 25 current-source
positive/negative checks and three explicitly labeled preserved-red-source
checks passed, plus twelve exact real-failure replay checks. Wrong type, text,
allocation, window, clipping, duplicates and both native/owner bookmark endpoints
are rejected. These are **offline helper evidence**, never a native pass or a
reclassification of the original failed CTests. Fourteen reachable script files
parse without errors; independent review found no remaining obsolete body reader
in the selected inherited call chains and no removed final assertion.

Final CTest exited zero, **3/3**. The three raw reports and supervisors passed,
with **30 ordered cases and seven distinct normal GUI lifetimes**, no timeout or
ignored failure. Charset reports unchanged encoding configuration, three
completed UIA requests and two normal processes; Matroska has two completed UIA
requests and three normal processes. Tools has no UIA-client report field; its
two normal exits and owned clipboard are checked by its own contract, not
invented missing-field defaults. The parent also inspected actual final charset,
Matroska and tools-navigation captures, including multilingual text and the
highlighted report range in the new body viewer.

| Requirement | Evidence |
| --- | --- |
| Picker, dirty and charset cancellation retain the prior owner/settings | `gacui_entry_charset_http_smoke`: `EntryCharsetFilePickerCancelRetainsDirtyOwnerAndDoesNotPrompt`, `EntryCharsetDirtyDecisionCancelPreventsCharsetPrompt`, `EntryCharsetChoiceCancelRetainsFullDirtyOwnerMruConfiguration` |
| Full explicit decoding, conversion, ordinary detection, Recent and same-profile restart | `gacui_entry_charset_http_smoke`: all nine cases, including `EntryCharsetLegacyAssScrolledChoiceAdoptsFullLiteralContent`, `EntryCharsetOrdinaryAutoDetectAndRecentDoNotInheritOverride` and `EntryCharsetRestartSavedAssEditSaveAndTwoNormalProcessesCompose` |
| Track choice/cancellation, worker retirement, complete container content and startup lifecycle | `gacui_entry_matroska_http_smoke`: all nine cases, including `EntryMatroskaAssTrackAdoptsCompletePrivateMetadataAndExactEvents`, `EntryMatroskaCompletedImportsRetireProgressAndRestoreNativeOwner` and `EntryMatroskaStartupEditAssSaveAndThreeNormalProcessesCompose` |
| Modeless replacement, exact native UTF-16 navigation, owned clipboard, stale results, save and restart | `gacui_entry_tools_workflow_http_smoke`: all twelve cases, including `EntryToolsReportNavigationAndOwnedClipboardFormats`, `EntryToolsUndoRestoresOriginalNavigationAndRedoMarksReportStale` and `EntryToolsRestartRealFindAllUndoSaveAndBothNormalExits` |

## Reproduction and retained artifacts

```powershell
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo `
  -R '^gacui_entry_(charset|matroska|tools_workflow)_http_smoke$' `
  --no-tests=error --output-on-failure
```

- Protocol, both logs/exit codes, baseline/frozen helpers, offline reproduction
  scripts/reports, reviewed source patch and key binary anchor:
  `build-gacui/artifacts/intake-viewer-validation/`.
- Both original JUnit reports:
  `build-gacui-preferences-validation/artifacts/intake-viewer-cycle-{1,2}.xml`.
- `final-native-receipts.json` in the protocol directory indexes exact case names,
  raw profile run directories, exits, captures and supervisor outcomes. Original
  result/Controls/capture/debugger evidence remains under `artifacts/entry-charset`,
  `artifacts/entry-matroska` and `artifacts/entry-tools-workflow` in that build.
- Tool-only query/parser failures are also recorded in the protocol; they do not
  consume or masquerade as native attempts.

## Remaining boundary and next batch

This certifies only the selected Windows RelWithDebInfo trial workflows, isolated
profiles/native desktops and observed 120-DPI captures. It does not certify every
charset/SSA/attachment/backend, default-profile behavior, other platforms, full
shared-editor parity or FILE-03 current-video composition on this binary.

Source review finds existing primary/secondary host rebinding and cooperative
resource shutdown, but **detached-secondary composition and live aggregate
Resources teardown remain unexecuted**. The next bounded acceptance batch should
exercise actual secondary dock/detach/seek/timing/hide/show/native-close/reattach
draws, separately from deterministic pending-secondary resource teardown. The
main body belongs to the main client; `video.native_client_bounds` describes the
video host and cannot validate that body after detachment. Current public seams
can observe worker cancellation/join and absence of late publication, but not
direct private pending-document weak-pointer expiry. Bitmap/embedded-secondary,
sole-media CLI, multiple documents and recursive directories remain separate
product batches, not requirements silently added to FILE-06.

The subsequent [detached-secondary/lifecycle acceptance](gacui-detached-secondary-lifecycle.md)
executes those two planned boundaries. This record's original results, exclusions
and closed attempt allowance remain historical evidence, not rewritten passes.
