# GacUI Search Reports and Font Usage List Composition

## Contract and ownership

This record covers TOOL-02 per-subtitle-line replacement reports and the TOOL-09
Font Usage List frontend, integrated from two worktrees based on `b56552069`.
Shared editor entry points, workspace XML and CMake wiring have one integrator;
GUI validation is serialized. The implementation reuses the existing replacement
report data and font analysis/aggregation engine, not a second replacement engine
or font scanner.

- Find reports remain per occurrence. Replace All reports aggregate every
  occurrence on one subtitle line into one row with complete original and final
  field text and all ordered original/final UTF-8 ranges. The displayed row count
  and total replacement occurrence count are distinct values.
- Actual File -> Font Usage List and Edit -> Find and Replace entries create
  owner-local modeless surfaces. The inventory has one retained instance per
  editor; it must neither disable its owner nor take ownership of the subtitle.
- Inventory inputs are saved ASS files/directories, independent of the current
  in-memory document. Unsaved replacement and Undo/Redo cannot change the list or
  disk. Normal Save must reach the native watcher and publish a fresh current
  inventory before the new saved content can be claimed visible.
- Font usage counts distinct used `(start_ms, end_ms)` intervals within each file
  and sums files independently. Comments, unused styles, empty/tag-only text and
  drawing-only events do not manufacture uses. Threshold zero disables only low
  usage; otherwise low usage is strictly below the threshold.
- Names and status are separate readonly selectable fields. Names/full-list
  copy retain their exact CRLF/TAB formats and complete reasons. Empty, busy or
  unavailable-all-sources inventories cannot copy an old publication. Fragment copy and
  independent user focus must survive publication only under the stated stable
  identity/text contract.

The shared inventory contract is described in
[Font Collector](fontcollector.md#aggregate-font-usage-inventory). Search report
lifecycle and reconciliation are described in
[Find and Replace](gacui-search-replace-port.md). The normal-program one-shot
`fontcollector inventory` CLI is a separate entry, not an AegisubGac capability.

## Current validation result

### Current-source completion recheck (2026-10-20)

The completion audit starts at `b56552069` and checks integrated source
`358e628a8`, including the independent Font Audit safety correction
`4322775f4` and audio-test synchronization correction `358e628a8`. TOOL-02 is
recorded by `3e76250b3`; TOOL-09 and the common real-entry scenario are recorded
by `10ce06ddc`. Both original attached worktrees are clean, including their
indexes, and their committed implementation is included in the central tree.
No uncommitted tool implementation was left behind. Submodule status is outside
that worktree cleanliness check.

No implementation or shared-entry gap was found within this contract. Both hosts
prepare the same replacement-line aggregation before mutation. The Gac inventory
calls the shared scanner with owned sources/options rather than borrowing the
subtitle document. Its actual File-menu item, workspace command mapping,
editor-owned modeless instance and generated XML/CMake linkage are present.
The non-wx-grid name/status layout remains intentional. Two active overview
documents still described these frontends as missing; those statements are now
reconciled without extending their unrelated menu/roadmap claims.

The current producer was rebuilt before one new complete real-entry run. All
12 ordered cases below passed in **102.48 seconds**, using the same profile and
first main window for the continuous document workflow, including its explicit
rebind, before a distinct second process. Both processes exited normally, with
exit code zero; the supervisor also exited zero without timeout. The raw run is
`build-gacui-preferences-validation/artifacts/entry-tools-workflow/gacui-entry-persistence-885379f2ad044e85811517f48abcb792-profile Ω space/`.
The actual busy-close chain is sequence 120 -> 121 -> 133, retaining the inventory
instance and publishing the exact 196608/24 usage totals. The subsequent
busy/user-focus chain is 145 -> 147 -> 150, with threshold text and publication
both 6 after typing without refocusing.

The eight related GUI CTests then passed **serially**: full search, continuation,
Chinese status, grouped search, collector, corrected Font Audit, workspace and
editor. This is a new eight-of-eight result, not a relabeling of the historical
seven-of-eight report below. Automation-enabled and ordinary Gac entries both
built in their preserved Windows x64 RelWithDebInfo configurations. The complete
tools run used English UI and 120 DPI; the separate Chinese search lane does not
establish a localized inventory run.

No C++ or test source changed in this recheck. The already completed, exact
current-source C++ gate was verified and reused, not rerun: 2936 cases,
2914 passed, 22 configuration skips and zero failures, including 48 completed
report/watcher contract cases. Its original XML remains
`build-dir/artifacts/audio-cache-preemption/gac-full-cpp-accepted.xml`.
Historical normal-CLI and focused watcher receipts remain separate, not newly
executed results. No scenario, timeout, assertion or corpus was changed to obtain
this recheck's passes.

The recheck index is
`build-gacui-preferences-validation/artifacts/tool02-tool09-recheck/final-validation.json`.
It binds the audited source, both worktree checks, exact cases, current producer
fingerprints, `combined.xml`, `related-gui.xml`, original request/response state,
the reused C++ gate and primary review of three current original PNGs. All
earlier failed attempts and the scope limits below remain intact.

### Historical integration acceptance

**Original complete two-process composition: accepted in the seventh bounded attempt.**
`gacui_entry_tools_workflow_http_smoke` passed in 110.83 seconds on Windows x64,
RelWithDebInfo, 125% scaling and English UI. Its raw run is
`build-gacui-preferences-validation/artifacts/entry-tools-workflow/gacui-entry-persistence-6b9bde9976ee404b97fc68954e0e3260-profile Ω space/`.
`result.json` contains exactly the ordered 12 cases below, no failures and
`normal_exit: true`. Two distinct process IDs completed `tools-first` and
`tools-second`, each with exit code zero; `supervisor.json` records worker exit
zero and no timeout. The six earlier attempts remain failures, not retroactive
passes. The non-resettable 600-second scenario deadline was not increased.

The final attempt uses a strengthened, real workload: 24 ASS files,
each with 8192 renderable requested-family dialogues at distinct intervals and
one base-family dialogue. The independent oracle is therefore 196608 requested
uses and 24 base uses, with per-file counts 8192 and 1. It changes the scenario's
corpus, not production scan speed, the busy assertion or timeout. One normal-CLI
calibration completed in 3.421 seconds with exit zero, no timeout, all 24 files
and those exact counts, recorded in
`build-dir/artifacts/tool02-tool09/busy-corpus-calibration/result.json` with
`gui_test: false`. The actual GUI run then observed accepted-source busy at
workflow sequence 119, normal close at 120, and a newer complete same-instance
publication at 132. The subsequent F5/user-focus transition records busy at 144,
fresh publication at 146 and threshold text/result both 6 at 149, without
refocusing after publication. The dedicated receipts are
`tools-accepted-busy-close-reopen.json` and `tools-refresh-user-threshold-focus.json`.

Separate final gates are retained under `artifacts/tool02-tool09` in their
respective build directories:

| Gate | Actual result | Original report |
| --- | --- | --- |
| Complete configured C++ target | 2936 cases: 2914 passed, 22 configuration-dependent skips, zero failures | `build-dir/artifacts/tool02-tool09/full-cpp-accepted.xml` |
| Focused native/shared watcher selection | 11 passed, including six new watcher cases and five existing watched-file cases | `build-dir/artifacts/tool02-tool09/native-focused.xml` |
| Normal-program inventory CLI | 20 passed | `build-dir/artifacts/tool02-tool09/inventory-cli-final/result.json` |
| Four search GUI scopes | Full, continuation, Chinese-status and grouped all passed | `final-related-gui.xml` |
| Related collector, workspace and editor GUI | Three passed | `final-related-gui.xml` |
| Related font-audit GUI | Failed before its first case; pre-baseline safety/oracle inconsistency, not skipped | `font-audit-preexisting-diagnosis.json`, raw run below |

The eight-test GUI group therefore remains **seven passed, one failed**, not an
all-green suite. Raw font-audit run
`build-gacui-preferences-validation/artifacts/gacui-font-audit-http-4a0630f6489b4265846f64b7663ba990/`
has 10 complete findings and three safe selected names, while the old smoke
requires eight. Arial is resolved; missing fonts are not the demonstrated cause.
The conservative policy `a27d12aed`, imported by `a953b8c9e`, predates the requested
baseline; the relevant audit implementation and fixtures have no task diff.
The existing Gac name-target rebuild also bypasses that combined preflight,
although final Apply retains its global safety gate. This separate audit issue
was recorded, not silently fixed, relaxed or folded into either TOOL commit.
Later language-toggle/variant/Apply/Undo/Save audit paths were not reached in that run. The subsequent independent [Font Audit safety-entry correction](gacui-font-audit.md#safety-integration-correction) and its [native regression record](gacui-font-audit-native.md) supersede the open audit gap, not the historical seven-of-eight result above.

Both ordinary and automation-enabled Gac entries and the normal wx/test targets
built successfully. Changed C++ translation units were analyzed with the separate
`build-tidy` database; inherited warnings remain recorded, with no new own-code
modernize/performance diagnostic. Original populated inventory, busy-reopen and
multi-range report pixels were inspected separately from the data assertions.
`final-validation.json` binds accepted source commits, configurations, a few key
producer/result fingerprints, exact cases, raw failures and visual-review receipts.

## Real-entry scenario and common invariants

Source: `tests/smoke/gacui_entry_tools_workflow_http_scenario.ps1`. The exact
ordered IDs are also declared in `toolsWorkflowCases` in
`tests/smoke/run-gacui-entry-persistence-http-smoke.ps1`. The registered CTest is
`gacui_entry_tools_workflow_http_smoke`; it launches the actual `AegisubGac`
entry, not a special tools fixture executable.

The combined workflow is:

**same session/profile/main window/document -> real Font Usage List and Replace
entries -> five replacements in two subtitle rows -> unsaved/disk separation ->
normal Save -> fresh watcher publication -> Undo/Redo and historical-report
staleness -> independent document rebind -> source recovery -> close/reopen and
busy-worker boundaries -> first normal exit -> same-profile second process ->
real Find/Replace/Undo/Save -> second normal exit.**

The first process starts with 48 events and a bounded realized grid viewport.
The fixture includes multilingual and supplementary text, composed/decomposed
characters, distinct timing/layer/actor/margins/effect, comments, empty text,
tags-only and drawing-only events, and an unused font style. Two deliberately
absent requested families provide stable missing-font oracles without installing
fonts. Repeated `\fn` requests contribute two distinct used intervals, not five
uses. A separate directory fixture gives five nonrecursive and six recursive
uses for the requested family, with independent base-family totals. The larger
24-file corpus is used only for real accepted-busy lifecycle observations.

Every `Tools-Observe` obtains current Controls traffic and then a fresh
sequence-bound workflow snapshot. Sequence, process ID, opaque native window ID,
actual HWND and original grid instance must agree. Inputs use actual menu and
control nodes, native-owner chains, ancestor clipping and complete native-client
containment. The clipboard is the owned SDK substitute, not the system clipboard.
`Tools-Content` checks every complete event and preserves non-target styles,
Script Info, extradata, attachments, project fields and stable row IDs where
document adoption has not intentionally replaced them. Assertions require no
pending timing draft or document load. Scan waits remain bounded by the
non-resettable scenario deadline rather than receiving a new timeout on every
observation.

## Exact 12-case acceptance matrix

These are the required assertions in the current scenario. A case is completed
only when the matching run's ordered manifest and original evidence record it;
the matrix itself is not a result. The case IDs remain stable while the scenario
and corpus evolve.
| # | Exact case ID | Cross-boundary assertion and independent oracle |
| --- | --- | --- |
| 1 | `EntryToolsInitialCompleteSourceAndRealModelessEntrypoints` | First process opens the saved 48-event ASS through the normal picker with clean Undo/Redo/dirty state and a virtualized viewport. Actual File -> Font Usage List twice and Edit -> Find and Replace produce one retained owner-local inventory instance and the query simultaneously; the empty-source inventory has no fabricated result. Complete source content is unchanged. |
| 2 | `EntryToolsDiskInventoryExactOracleAndIndependentOwner` | Actual directory picker and threshold inputs exercise 0, 5, 6, then 5; equality at five is not low usage and zero removes only low-usage reasons. Recursive selection changes five requested-family/one base-family uses into six/two, across the exact two source files. Returning to the explicit main saved file yields exactly two requested-family and one base-family uses, `missing_font` plus applicable `low_usage`, null unknown name/glyph metadata, and exact source paths/count sums. Inventory controls preserve main document revision, clean history and complete ASS. Source: `Tools-Inventory` / `Tools-DirectoryInventory`. |
| 3 | `EntryToolsReplaceAllAggregatesEveryOccurrencePerSubtitleRow` | Real query controls and Replace All change five occurrences on subtitle rows 1 and 3 in one history transaction: revision and committed revision each increment once. The replacement report has exactly two line aggregates and occurrence count five, complete frozen original/final fields, and every ordered named UTF-8 original/final range endpoint. Non-target events, metadata and stable IDs remain unchanged. Source: `Tools-Report`. |
| 4 | `EntryToolsUnsavedReplacementPreservesDiskInventoryAndSources` | In-memory ASS contains the full replacement, but the inventory still describes the original saved family. Inventory generation, scan count and source ownership remain at their captured baseline; original disk bytes are unchanged. This specifically proves that the list does not consume unsaved editor changes. It does not claim coverage of an incomplete timing draft, which the common invariant excludes. |
| 5 | `EntryToolsNormalSavePublishesFreshWatcherInventory` | Actual main-window Ctrl+S preserves replacement Undo history, clears dirty state and writes the complete expected ASS. A watcher-driven scan count increase and strictly newer request generation must publish the replacement family with `published_generation == generation`, `busy == false`, exact counts/reasons and unchanged source selection. A previous result file or merely changed label cannot satisfy this boundary. Source: `Tools-Disk`. |
| 6 | `EntryToolsReportNavigationAndOwnedClipboardFormats` | The second aggregate's actual list/Return input navigates to subtitle row 3 and the first final match's exact UTF-16 body selection; document bookmark and native document selection must agree. Selecting all report rows copies each original field once with LF. Inventory names/full actions copy exact independently sorted CRLF and TAB formats with every applicable reason. Both name and summary fragment selections survive actual F5, a newer complete publication, and Ctrl+C without refocusing the field; copied fragments are exactly `Tools` and `1 u`. Complete ASS and applied report remain intact. Source: `Tools-Bookmark`, `Tools-Clipboard`, `Tools-RefreshFragment`. |
| 7 | `EntryToolsUndoRestoresOriginalNavigationAndRedoMarksReportStale` | Undo restores every original event and makes the document dirty relative to its saved replacement checkpoint; the report becomes an unapplied, usable original-coordinate aggregate and navigates to the exact original UTF-16 range. Inventory remains on the saved replacement. Redo restores the exact final events and saved clean checkpoint, deliberately makes the historical replacement report globally stale with copy disabled, and neither rewrites nor rescans disk. |
| 8 | `EntryToolsDocumentRebindPreservesIndependentInventorySources` | Normal Open adopts the unrelated one-event ASS with clean document history and newly adopted rows. The old replacement report remains stale. The original inventory instance, source text, captured request generation and exact saved-file result remain independent of the new active document; opening another subtitle cannot hijack inventory source ownership. |
| 9 | `EntryToolsUnavailableSourceDisablesOldCopyAndWatcherRecovers` | Moving the selected saved source out of place causes a new non-copyable empty/error publication, disables both whole-list copy controls and preserves prior clipboard text. Moving it back publishes a newer complete result with unchanged source ownership while the unrelated active document stays clean. A subsequent real saved-file append increases the base-family count from one to two, and restoring exact saved bytes returns it to one through further fresh scans. Recovery must therefore retain a live subscription, not just expose a recovered snapshot. |
| 10 | `EntryToolsNormalToolCloseReopenAndFirstNormalExit` | Close query/report/list normally, mutate the saved source while closed, then reopen the retained inventory source and receive fresh exact content. The 24-file accepted batch must be observed actually busy before native Close; old publication is not copyable. Reopen retains the same per-editor inventory instance, retires the old job and publishes a newer complete 24-file result with 196608 requested-family/24 base-family uses (8192/1 per file) and exact per-file sums. An additional actual F5 must be observed busy before clicking the threshold; after publication, typing 6 without refocusing proves user focus was not stolen, then threshold returns to 5. Return inventory to the main saved file, normally reopen that file in the editor, verify clean adopted history, exit normally and verify saved bytes/exit zero. Idle close or idle focus transitions are explicit failures, not substitutes. Dedicated raw receipts include `tools-accepted-busy-close-reopen.json` and `tools-refresh-user-threshold-focus.json`. |
| 11 | `EntryToolsSameProfileRestartSavedContentCleanHistory` | A second distinct owned process uses the same profile and opens the same saved 48-event ASS. The entire saved content and non-target metadata remain intact, row IDs are newly adopted, document history is clean, and query/report/list are initially closed. This is a real restart, not reopening windows inside the first process. |
| 12 | `EntryToolsRestartRealFindAllUndoSaveAndBothNormalExits` | In the second process, reopen Font Usage List via the actual menu and explicitly select the saved source; its exact replacement-family inventory must publish. Real Find All retains its five per-occurrence, read-only report contract, distinct from replacement aggregation. Actual Replace All changes back to the original fields; one Undo restores complete saved replacement content and clean checkpoint while inventory remains on disk. Normal Save and second normal exit preserve saved bytes; the final report requires two distinct owned process lifetimes and exit zero for both. |

## Failed attempts and corrections

All six attempts are retained under
`build-gacui-preferences-validation/artifacts/entry-tools-workflow/`. Each name
below identifies the `gacui-entry-persistence-<id>-profile Ω space` directory;
its `result.json`, raw requests, snapshots and captures remain bound to that
attempt. Summary logs/XML are under
`build-gacui-preferences-validation/artifacts/tool02-tool09/`.

| Attempt | Result and retained run ID | Diagnosis and correction boundary |
| --- | --- | --- |
| 1 | **Failed**, 10.60 seconds, 0 complete cases; `dc989d908e0a4d278129930a42b87e4a`; `tools-first.log` / `.xml` | The harness rejected an ambiguous real-menu caption. Menu input is now tied to the unique owning runtime MenuBarButton/MenuItemButton, not an arbitrary matching text node. This was not a successful product entry check. |
| 2 | **Failed**, 12.50 seconds, first case complete; `8ceb1e0075634c059cef9c362d6d4e09`; `tools-second.log` / `.xml` | Published and Controls bounds were compared by JSON serialization, so different property order rejected matching geometry at `inventory.choose`. The harness now compares each named integer edge rather than serialized object order. Exact control identity, ancestor clipping and native-client containment remain required; no geometric tolerance or fallback click was added. |
| 3 | **Failed**, 12.91 seconds, first case complete; `181e6bdb48a44626813f4712bb52eb93`; `tools-third.log` / `.xml` | The old `ValidateEntryWindow` parsed an opaque Controls ID but always returned the main HWND; using it to match a child tool produced an identity mismatch. The root observer now supplies the actual all-created-native-window ID-to-HWND map; child windows use `ValidateOwnedWindow`, then exact owner-chain and client checks. No offset or identity tolerance bypasses the guard. |
| 4 | **Failed**, 426.54 seconds, first case complete; `20f905f5e21142eaae2c7ecd930bfa91`; `tools-fourth.log` / `.xml` and `tools-fourth-loop-evidence.json` | Coarse parent invalidation observed the workflow's own artifacts and continuously retriggered inventory scans. This was an actual Gac integration defect. The owned child was intentionally stopped after diagnosis, not counted as a crash or normal exit. The fix reuses the existing precise native watcher instead of broad parent invalidation. |
| 5 | **Failed**, 599.22 seconds, first case complete; `9bfabac270ca45e19bb2961a14521f80`; `tools-fifth.log` / `.xml` and `tools-fifth-threshold-evidence.json` | With precise watcher activity stable, the actual threshold text was 0 but the published result remained 5. Singleline's built-in editable key handling marked Enter handled before the window bubble handler could commit it. Threshold Enter is now handled on the threshold's own focusable composition. Attempt six subsequently exercised the unchanged exact 0/5/6/5 result oracles. |
| 6 | **Failed**, 67.25 seconds, first nine cases complete; `a99c12add40d4c168d86a9296b5a8d62`; `tools-sixth.log` / `.xml` | Twenty-four copies of the small 48-event fixture completed before the required accepted-busy close observation. The case explicitly refused to count idle close as busy-close coverage. The replacement corpus contains 8192 real renderable, distinct-interval requested-family dialogues plus one base dialogue per file; the exact usage oracle changes accordingly. No production delay, hidden pause, idle downgrade or longer total deadline is introduced. |

The fourth loop summary records 895 sampled observations and retains three
example entries, including generation 8 / scan count 6 and generation 1052 /
scan count 1039 during the threshold-zero wait. These are scan/publication
observations, not end-to-end latency or scheduling measurements. The fifth
threshold evidence records text 0 versus result 5 at the same stable generation
4 / published generation 4 / scan count 2, distinguishing its key-delivery defect
from the fourth attempt's watcher loop. Terminal cleanup/transport errors do not
replace these captured behavior diagnoses, and none of the six runs supplied
the required two normal exits.

## Reproduction and original evidence

Run from the repository root against the final rebuilt producer and a fresh run
directory. The direct invocation is equivalent to the registered serial CTest:

```powershell
tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/AegisubGac.exe `
  -ArtifactsRoot build-gacui-preferences-validation/artifacts/entry-tools-workflow `
  -Port 9013 -ToolsWorkflow
```

The worker has a fixed 600-second scenario deadline; the supervisor and CTest
have separate bounded cleanup allowances. A scenario timeout or forced exit is
failure. An accepted-busy workload that finishes before the required observation
also fails rather than substituting an easier idle transition.

Retain the exact command/configuration, source revisions, a small producer
fingerprint record, `result.json`, `supervisor.json`, both launch records,
stdout/stderr, every failed attempt and the exact ordered case list. Acceptance
requires all 12 case IDs, an explicit empty failure inventory, two distinct owned
PIDs and both normal exit codes. Partial manifests or intermediate checks cannot
stand in for completion. Paths inside committed fixtures and these instructions
are repository-relative; runtime paths belong to isolated generated artifacts.

Per-request artifacts include `request-starts.jsonl`, `requests.jsonl`, original
Controls/IO responses and fresh `tools-<sequence>-<id>.json` snapshots. Input
readiness receipts bind current Controls nodes to actual native
window/owner/client geometry. `tools-busy-corpus-oracle.json` records the exact
24-file real corpus and interval/count oracle. Dedicated receipts include
`tools-accepted-busy-close-reopen.json`, `tools-refresh-user-threshold-focus.json`
and name/summary fragment-refresh receipts. Their absence or partial state does
not imply success.

`Entry-CaptureImage` retains direct final-composition BMP/PNG pixels and capture
metadata, matching window/PID/HWND, DPI and physical dimensions to Controls
rather than accepting stale positive geometry. Review the original dialog PNGs
for multi-range markers, complete-row layout, clipping, readonly name/status
presentation and usable controls. A Controls assertion alone does not establish
visual quality, and a historical capture cannot validate a later producer.

Existing search-report, full C++, watcher and normal inventory CLI regressions
are separate receipts. Their counts must not be merged with the real-entry
case count or used to infer the missing second-process lifecycle result.

## Explicit limits

- Final acceptance must state the actual Windows architecture, build
  configuration, DPI, application language and final source/binary pair. This
  record does not extend historical structural-editing or wx GUI acceptance to
  a different producer or tools run.
- The scenario seeds `en_US` and contains multilingual subtitle/source names.
  It does not execute another UI language, system font-name locale, font catalog,
  theme, DPI or scaling transition. Other platforms are not covered.
- The two missing families avoid font installation. Resolved-font metadata and
  aliases, real missing glyphs, warning-yellow variants, system font-set changes
  and catalog notifications require their independent coverage.
- The owned SDK clipboard proves application copy formatting and fragment scope,
  not native cross-application clipboard behavior. AutomationService native IO
  proves this transport's F5/key/control behavior, not foreground physical
  keyboard, IME, OS pointer hover or cross-application focus.
- Visible tooltip content, persistence and closure, all resize/minimum/DPI
  combinations and general accessibility are not measured by this composition.
- Only saved ASS files/directories are scanned. The second process explicitly
  chooses its source; inventory source persistence across restart is not claimed.
  Persisted threshold/recursive controls after restart are not independently
  asserted. Incomplete timing drafts are excluded by the common invariant.
- Actual accepted-busy close and busy user-focus transitions are representative
  lifecycle checks, not exhaustive cancellation, shutdown, source-generation or
  catalog-generation race proofs. Real corpus size is not a performance claim.
- The source-unavailable cycle and append/restoration test one native watcher
  recovery chain. They do not cover every permission/backend failure, recursive
  blind window, root churn or external-reload matrix. The precise-watcher repair
  is supported by focused gates and the complete seventh real-entry attempt. The
  source-bound complete composition outcome is recorded in **Current validation
  result**; focused gates do not replace it.
- Shared inventory CLI/ABI/schema gates remain separate. AegisubGac does not
  expose normal-program `fontcollector inventory`; these frontend changes do
  not alter collector/audit/normalization contracts or establish whole-tool
  parity.
- Normal Save here does not resolve the separately retained Save As/HTTP-stall,
  Win32 1175 or unrelated file-provider investigations.
