# FILE-05 subtitle Recent intake

## Inventory and selected batch

Source audit of FILE-02 through FILE-06 precedes this delivery:

| Ledger row | Existing boundary and remaining consumer |
| --- | --- |
| FILE-02 | ASS/SSA/SRT ordinary Open is connected. Other registered readers exist, but the Gac extension gate is limited to those three. TXT has import-option semantics; MicroDVD may require FPS selection; Matroska requires track selection and a background runner. Merely broadening an extension filter would not complete these workflows. |
| FILE-03 | Explicit charset and embedded-from-video commands remain disconnected. Forced UTF-8 ASS/SSA and SRT detection are not a general charset picker or a video adoption workflow. |
| FILE-04 | Recovery-copy writing, backup and external-change detection already exist. Discovering/selecting an autosave copy remains a separate missing input consumer. |
| FILE-05 | The shared MRU manager already owns the Subtitle category and the XML recent template already serves four media categories. Successful Gac subtitle Open/Save did not record that category, and no subtitle Recent menu or indexed route consumed it. This is the complete bounded batch selected here. |
| FILE-06 | Startup filename and native drop consumers remain absent. Their application/native-window lifetime boundaries require a separate batch; this audit does not claim either path was executed. |

The batch does not expand readers, encoding choices, recovery discovery, startup,
drop, close/exit aliases or multiple-document ownership. It introduces no second
loader and does not make the existing format limitation disappear.

## Replacement/adoption contract

Ordinary picker Open and Recent path input use the same editor-owned `OpenPath`.
The picker can cancel before any dirty prompt. The target is a path value copied
before the discard/save decision; a Yes -> Save As may reorder MRU but cannot
retarget the pending input to whatever later occupies its old index.

A single `SubtitleLoader` creates a detached document on its worker. The live
workspace is not parsed into. Loading disables competing subtitle replacement;
cancellation wins even after parsing but before main-thread publication. The
activation weak lifetime prevents publication after editor shutdown.

Only successful completion runs Backup and `SubtitleDocument::Adopt` on the UI
owner. Adoption resets content history, text/range selection and independent
selection navigation/pin according to the existing replacement contract. It
uses ordinary-load defaults, not the external-reload `restore_ui_state=true`
contract. Failed/cancelled parsing and a cancelled discard/save decision retain
the current source, revision, IDs, selection, caret, drafts, folds and history.
An explicitly accepted Save before replacement remains a real Save even if the
subsequent load fails; it is not rolled back or misreported as no mutation.

Recent entries use the existing numbered-basename XML template, including a
disabled Empty item, without another UI list-size ceiling. Full path values,
not labels or basenames, identify destinations. Menu callbacks capture path
values; indexed `recent/subtitle/N` commands use zero-based current MRU indices,
copy the resolved destination first, and then enter the same guarded path.
Invalid, missing and out-of-range command suffixes do not open a picker or a
fallback destination. Native/menu and command availability recheck the current
loading/modal/interaction owner. Native menu closures are not completion fences;
acceptance waits for the current loaded document identity and source content.

Only successful adoption and successful Save/Save As add/promote the actual
source/destination path. Repeat paths are deduplicated by `MRUManager`; pruning
and persistence remain its responsibility. New, cancelling a picker, cancelling
a dirty prompt, cancelling a load and failed parsing do not add entries.
A missing-file result removes only the captured attempted path. Other parse or
access errors keep the entry and remain visible through Gac's existing error
channel. This follows the shared subtitle load policy rather than the broader
media-error removal policy. The synchronous shared error-wrapper is not called
from an asynchronous completion just to swallow/reclassify its result.

## Ownership and lineage

The wx indexed route dates to `08ec92046f`; successful subtitle filename/MRU
publication dates to `a0d3dbc550`. Shared missing-file/error policy was extracted
in `8bf2bbeb72`. Gac's staging document began in `4d97e00c3` and its explicit
adoption boundary in `65ae9211fe`. The missing subtitle category consumer is a
Gac integration gap, not a defect in shared MRU rotation, wx reader selection or
those shared algorithms. The current FILE-02 extension/encoding boundary also
has its own history (`2d0237fce5`) and is intentionally unchanged.

## Acceptance protocol

Editor component assertions must be authored before their implementation; the
snapshot is retained under `build-gacui/artifacts/file05`. Native acceptance
uses complete multilingual folded sources, duplicate basenames in different
directories, real picker/menu/keyboard input, dirty refusal, Save As reordering,
missing/parse failures, same-profile restart and tag-display composition.

Declare at most three actual native attempts before execution, with fresh
artifact directories, no scene retry and all failures retained. Use immutable
600-second worker, 610-second supervisor and 625-second CTest deadlines. Require
exact ordered report-safe cases and two distinct owned processes with integer
zero normal exit codes. Results below are appended only after actual execution.

## Component and shared-boundary checks

`EditorRecentOpenPathUsesGuardedAdoptionAndAcceptedMru` was authored before the
corresponding implementation; its original source is retained as
`build-gacui/artifacts/file05/editor-tests-before-implementation.cpp`. Its absent
`OpenPath` API was established by source inspection, not claimed as an executed
red compiler run. The actual `editor-result.txt` contains its exact PASS name and
`STATUS passed`; its supervisor reports integer zero exit and no timeout.

The component scene checks ordinary picker publication, path-only input without
a picker, competing input during loading, invalid timing/body/caret/selection/pin
preservation on dirty refusal, missing-only prune, parser-error retention and
cancellation after the completion is posted but before UI publication. It also
checks accepted adoption resets, successful Save/Save As MRU order and a cancelled
SSA Save As preventing replacement. Passing a borrowed `GetEntry` value through
`OpenPath` while Save As reorders MRU proves the path-by-value boundary.

`directed-1.xml` reports all three existing `gacui_editor_smoke`,
`gacui_workspace_smoke` and `gacui_media_commands_smoke` passing in 61.19 seconds
(5.57 / 31.20 / 24.39 seconds respectively). The full `test-aegisub` target exits
zero: 2,947 tests, 2,925 passed, 22 explicit skips and no failures, retained in
`full-unit.log`. This target runs gtest itself; it was not followed by another
unit run to reset success counts.

## Retained failures and directed corrections

All attempts remain under `build-gacui/artifacts/file05` and the entry runner's
`build-gacui-preferences-validation/artifacts/entry-subtitle-recent` directories.
There is no scene retry, discarded failure or success-counter reset.

| Receipt | Actual result and interpretation |
| --- | --- |
| `integrated-build-1.log` | The editor/workspace/menu targets build successfully, followed by the passing three-target regression receipt. |
| `app-build.log` | The initial trial application build fails with C2248: the new observer queried private `EditorWindow::QueryCommandButton`. It now uses public `WorkspaceMediaCommands::QueryCommand`, the actual owner of the dynamic routes. This was an uncommitted test integration error, not an API visibility change. |
| `app-build-2.log` | The corrected trial application builds successfully. |
| Static review before native1 | A clean same-path reopen originally waited only for the already-true source path. It now requires a strictly newer committed revision plus the completed owner state; a no-op cannot satisfy that check. |
| `native-1.xml`, run `d9bd5c8e07bc44eaa95eb550df7a4d96` | Fails in 11.45 seconds after the Empty case. The D document was already published and loader loading was false, but the sampled MRU was still C/B/A and its commands disabled; the later persisted list was correctly D/C/B/A. The scene had mistaken a mid-completion sample for the end of the UI transaction. |
| Completion-boundary correction | `Recent-WaitAdopt` additionally requires the exact independently expected live MRU paths/order and each real indexed route ready, with optional revision advancement for same-path input. Full content and preservation assertions remain outside the wait. A wrong or absent Add/ready still fails within the same bounded operation/scenario deadlines. No product atomic-snapshot defect was established by native1 and no product workaround was added. |
| `native-2.xml`, run `f8817d21b8fc42a583f821c68071d0cc` | Fails in 36.48 seconds after four cases. The scene stopped the UIA client after its first prompt, then started another client while retaining the old transport sequence. The second client correctly rejected the nonconsecutive request; this was the scene's process-lifetime error. |
| Prompt-client correction | All seven dirty-decision prompts and two error prompts now use one first-session client and nine consecutive requests. It exits normally once before the first application closes; both scene and supervisor require typed lifecycle fields, exact request count and integer zero exit. Failure cleanup aborts only a still-live client. Shared UIA helpers, transport sequence and scenario success counts are not reset or changed. |
| `tidy-*.log`, `tidy-owned-diagnostics.json` | All four changed C++ translation units parse successfully against the separate analysis build. Existing style/header diagnostics remain visible, including 18 changed-line readability diagnostics; no changed line introduces a new modernize or performance-family warning. |

The Save-before-replacement receipt specifically checks its one row, complete body
and pending End value. It is not claimed as an every-field oracle for that newly
created default document. The final reopened 64-row ASS Save is separately checked
against the full source, styles, metadata, attachments and folding disk oracle.

## Explicit limits

Native certification is Windows x64 / RelWithDebInfo / 125% scaling, English UI
and multilingual subtitle content through AutomationService and actual rendered
Direct2D/native controls. Other platforms, DPI values, real IME and physical OS
input remain untested. Load cancellation at posted-completion/publication is
covered deterministically by the component harness, not by an immediate-cancel
native race. Modal/config-unavailable guards and repeat-key refusal are statically
reviewed common paths, not new dynamic passes. Invalid and out-of-range keys are
actually exercised; tail/negative/overflow variants have query-state checks, and
the empty suffix is statically reviewed.

## Integrated native acceptance

The third and final declared FILE-05 attempt, `native-3.xml`, passes in 58.04
seconds (58.05 seconds total CTest time). Run
`59326b6c3c04401a89baff4fae51af53` reports all eight ordered assertions, the exact
eight command routes, no failures and two distinct owned application processes
with integer zero exits. The supervisor passes with no timeout. The single UIA
client completes nine requests, drains output and exits normally with integer
zero, without abort or timeout. All 26 native menu-readiness records have
`ready=true`, `reason=ready`, and DPI 120; matching host/window identities,
ancestor clipping and native-client containment are checked before input.

| Requirement | Evidence |
| --- | --- |
| Empty category without a document has one disabled native leaf | `EntrySubtitleRecentEmptyWithoutDocumentHasDisabledNativeLeaf` |
| Ordinary ASS/SRT Open records a complete persistent numbered menu | `EntrySubtitleRecentOrdinaryOpenPopulatesCompletePersistentNumberedMenu` |
| Full path identity, equal basenames, promotion, deduplication and real same-path reload | `EntrySubtitleRecentDuplicateBasenamesResolveFullPathsAndPromoteWithoutDuplicates` |
| Dirty Cancel and invalid indexed keys preserve document, draft, selection, caret, navigation and pin | `EntrySubtitleRecentDirtyCancelAndInvalidIndexedKeysRetainCompleteOwnerState` |
| Cancelled Save As preserves owner; accepted Save As reorders MRU without retargeting captured input | `EntrySubtitleRecentSaveAsReordersMruButKeepsCapturedReplacementTarget` |
| Missing candidate alone is pruned, while current dirty owner remains | `EntrySubtitleRecentMissingCandidatePrunesOnlyAttemptedPathAndRetainsDraft` |
| Parser failure keeps its candidate and the complete previous owner | `EntrySubtitleRecentParseFailureKeepsCandidateAndCompletePreviousOwner` |
| Same profile across two processes composes persisted MRU, actual indexed hotkey, GRID-03 rendered text, explicit timing commit and full ASS disk Save | `EntrySubtitleRecentSameProfileRestartIndexedHotkeyTagsAndSaveCompose` |
| Loading refusal and cancel after completion is posted but before publication | `EditorRecentOpenPathUsesGuardedAdoptionAndAcceptedMru` |

The existing `gacui_entry_tag_display_http_smoke` also passes once against this
integrated binary in 38.67 seconds, with its exact six cases, empty failures and
two normal integer-zero application exits. This is a separate predecessor
regression, not another FILE-05 attempt. Its final case is
`EntryTagSameProfileRestartRetainsModeAndReplacementAndContinuesComposition`.

The primary reviewer inspected the accepted native screenshots: the numbered
Recent popup visibly has both equal basenames as separate entries; accepted Save
As adoption displays source A and its folded multilingual grid; the second
process shows literal `◇😀` simplification and the edited End 4.75 after Save.
The no-document main window and File parent popup were also inspected. The Empty
leaf's disabled state is proven by the native submenu observation and readiness
receipt, not claimed from a main-window screenshot after menu dismissal.

Independent assertion/gap/value review found no remaining blocking finding.
It identified the same-path completion hole before the first native run, now
closed by a strictly newer committed revision. Review used counterfactual source
reasoning; no executed mutation or preimplementation red compiler run is claimed.

## Reproduction and receipt binding

Run from the repository root with the existing Windows RelWithDebInfo trial
configuration; do not overwrite another build directory's configuration:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo --target AegisubGac --parallel
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo -R '^gacui_entry_subtitle_recent_http_smoke$' --output-on-failure
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo -R '^gacui_entry_tag_display_http_smoke$' --output-on-failure
```

The standalone non-trial `build-gacui` application also builds successfully;
that build does not substitute for native execution. `build-gacui/artifacts/file05/acceptance.json`
binds the baseline/final source revisions, trial executable SHA-256, selected
result/JUnit fingerprints, all three FILE-05 attempts, the predecessor run and
actual lifecycle fields. Both accepted FILE-05 spawn receipts identify the same
trial binary. The binary was built before documentation and the final commit;
its embedded baseline/work-in-progress version is not a claim that it embeds the
later commit ID. Fingerprinting is deliberately limited to key artifacts.

The initial temporary test-planning scratch disappeared; recovered research,
plan and final quality status are retained in non-stageable session scratch.
Tooling-only read/inspection failures are retained in
`build-gacui/artifacts/file05/tooling-failures.txt`; they are not product passes
or additional native scenario attempts.
