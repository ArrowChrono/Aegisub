# EDIT-10 selection navigation

> Evidence availability: some historical artifact paths in this document are no longer present at their original locations. See the [validation artifact index](gacui-validation-artifact-index.md) for the checked paths and archive locations.


## State boundary selected before implementation

Selection history belongs to the live `SubtitleDocument`, not content Undo/Redo,
ASS serialization, the Shift-range `anchor_row`, or a persisted profile. Reuse
`selection_navigation_history::History` (128-entry bound) and
`selection_anchor::Anchor`; targets are stable `AssDialogue::Id` values, never
borrowed dialogue pointers or row offsets.

Ordinary active-identity transitions, including structural edits, folding,
search/visual/automation selection and content Undo/Redo, record the departing
identity with the new identity becoming current. Reorders that retain identity
and selected-set-only
changes do not record a visit. Single-dialogue content commits record the edited
live
identity without clearing Forward, matching the existing controller. Back and
Forward skip dead/current identities, select only the resolved target, reset the
text/range selection through the normal selection owner, temporarily reveal hidden
targets without rewriting persistent fold markers,
and do not recursively append navigation entries. New navigation branches clear
Forward. Availability checks do not consume history. No-op commands do not
manufacture revisions or content Undo entries.

The explicit anchor is a one-shot pin: unset -> pin current active identity;
set and live elsewhere -> ordinary navigation to that identity then clear;
set on current -> clear without selection mutation; set but deleted -> report
missing and clear, never jump to a replacement row. Its last-known row refreshes
while live, and Undo restoring the same identity can make it available again.
Pin and clear do not alter content history or the Shift-range anchor.

New, successful Load/Adopt and close/restart clear history and pin. Failed or
cancelled load retains both. Save/Save As retains in-session navigation but does
not serialize it. Content Undo/Redo does not restore or consume a pin.

The editor guards navigation during loading, modal/interaction ownership and
incomplete body input. Selection-changing commands require no pending timing
draft: they are disabled rather than silently committing or discarding it.
Pin/clear without moving can remain available with a timing draft, provided
input is complete and no other owner blocks commands. Exact `grid/line/next`
and `grid/line/prev` move in visible grid order without creation (matching wx NextVisibleLine); existing
`grid/line/next/create` is unchanged.

## Acceptance

Model checks must be authored before implementation. Combined native acceptance
must exercise real menu commands, multilingual content, multi-selection, branch
invalidation, pin/reorder/delete/Undo, hidden rows, draft refusal, save and same
profile restart. Use a bounded scenario deadline and retain every failing run;
no retry-to-green policy. Outcomes, source/binary configuration binding and
uncovered platforms are appended after actual execution.

## Ownership and source lineage

This closes missing Gac integration, not a demonstrated defect in the shared
selection algorithm. The host-local selection model originates in
`4d97e00c3` (gacui: Add a read-only subtitle grid). Independent shared history
was added by `121ce5e35` (command: add grid/selection/back and
grid/selection/forward), and the shared explicit anchor by `1fe5d27c5`
(feat(grid): add selection anchor navigation). Gac previously owned only range
selection and content-history bookmarks; neither can implement these independent
navigation states. The port adds the consumers at that owner without modifying
GacUI dependencies or the existing wx/shared implementations.

Source audit also distinguishes wx GUI NextVisibleLine from its headless source
fallback. Exact previous/next use visible grid adjacency; history and pin returns
resolve source identities and may reveal a hidden target. Command keys are not
restricted to grid focus, matching shared body-editor shortcut consumers.

`SyncSelectionNavigation` runs before content publication and bookmark updates,
including when content history has not yet been constructed. It retains only an
integer previous active identity across destructive operations; no deleted
borrowed pointer survives a structural edit. Content changes and Undo/Redo retain
the independent pin; a missing pin is only consumed by the explicit command or
a document replacement. The editor owns draft and interaction guards, while the
document owns identity resolution and normal selection/fold application.

## Requirement checks

The focused model checks were authored before the corresponding implementation;
the original source is retained in `build-gacui/artifacts/edit10`.

| Requirement | Evidence |
| --- | --- |
| Branch invalidation, singleton target, range/text reset and independent content Undo/Redo | `DocumentSelectionNavigationBranchesPreserveIndependentContentHistory` |
| Pin identity through move/delete/Undo/Redo; same-position clear and missing clear | `DocumentSelectionAnchorTracksIdentityAcrossReorderDeleteUndoRedo` |
| Reveal folded history target and skip deleted/current IDs | `DocumentSelectionNavigationRevealsFoldedTargetsAndSkipsDeadIds` |
| Save As retention; cancelled load retention; successful Load/Adopt/New reset and no file persistence | `DocumentSelectionNavigationSessionStateSurvivesSaveNotReplacement` |
| Exact visible routes, comment rows, no creation at edges, empty file, visual/automation selection | `DocumentSelectionNavigationExactVisibleRoutesAndEmptyGuards` |

The native scenario is registered as
`gacui_entry_selection_navigation_http_smoke`, with immutable 600-second worker,
610-second supervisor and 625-second CTest deadlines. It uses actual native menu
leaves and a reachable history chord from the End editor, with a positive control
before the draft-refusal check. It retains the complete sixty-four-row fixture,
Unicode and foreign metadata, sorts/reorders, deletes a pinned identity, restores
it with content Undo, returns through a collapsed group, commits timing explicitly,
saves, and reopens in a second owned process with the same profile. Restart clears
session navigation while retaining the composed subtitle results.

## Retained failures and directed corrections

All attempts remain retained under `build-gacui/artifacts/edit10` and the native
runner's `build-gacui-preferences-validation/artifacts/entry-selection-navigation`
directories. The initial native budget was declared before execution: at most three
integrated attempts, each with a fresh artifact directory and no scenario retry.
No failure was deleted, excluded or counted as a pass.

| Receipt | Actual result and interpretation |
| --- | --- |
| `full-unit-build.log` | Restricted-sandbox MSBuild stalled before compilation and was explicitly cancelled; not a passing build or a product test failure. |
| `full-unit-build-native.log` | Native `test-aegisub` target exited zero and ran the full C++ suite: 2,947 tests, 2,925 passed, 22 explicit skips, no failures. This target runs gtest itself; there was no second success-count-resetting unit run. |
| `model-tests-before-implementation.cpp` and authoring snapshots | Focused checks were written before implementation. The missing API was established by source inspection, not claimed as an executed red compiler test. |
| `integrated-build-1.log` | Failed with MSVC C3493/C2326: constructor parameter `document` shadowed the member in new `[this]` lambdas. The final lambdas use `this->document`. |
| `integrated-build-2.log` | All requested application/document/editor/workspace/media targets built after the diagnosed capture correction. |
| `directed-1.log`, `directed-1.xml` | Four regressions executed: editor and workspace passed; document process reported all five new checks and STATUS passed but supervisor rejected its omitted exact expected names; media rejected the stale 86-leaf inventory against actual 91. Final registration lists all five names in order, retains old menu checks and explicitly requires all five new routes. |
| `native-1.log`, `native-1.xml`, run `0a073dd43a5441fe9354018ff6ac8587` | Four cases passed, then the first unavailable-anchor caption grew the actual same-owned popup to 492x1263 at 120 DPI while Controls still reported 391x1010 (formerly 489x1263). The clear command had not been clicked. This was a dynamic-caption/layout-publication boundary, not a selection-identity failure. |
| Menu owner/readiness correction | A changed caption now propagates its actual containing menu composition's minimum; native sizing remains owned by GacUI rendering. The observer exposes the real menu host/client/root/minimum without inferring ready. The scenario checks exact same-window Controls/native/client/minimum containment before publishing an input target. It neither retries capture nor relaxes its exact DPI assertion. All readiness samples are retained. Independent review caught and corrected a caption-descendant versus item-ancestor predicate mistake before native2. |
| `native-2.log`, `native-2.xml`, run `30e54fcf88584271abfe2af297c5af04` | Five cases passed and all 14 menu readiness samples passed, including unavailable-anchor clear. The hidden-return oracle then incorrectly expected persistent fold markers to expand. Actual `EnsureVisible` only temporarily expands the view; persisted group 101 stayed collapsed, effectively expanded, and content revision was unchanged. The helper now separately asserts optional effective state, with its old default unchanged; ASS and disk checks were not relaxed. |
| Static review corrections | The first authored draft-refusal chord was Ctrl+Alt+Left, which is intercepted for AltGr. Before any execution it was replaced by Ctrl+Shift+F11 plus a same-End-editor-focus positive control. Static source/retained Controls checks were not represented as native passes. |
| `tidy-*.log` | Initial editor/document analyses failed on missing generated bitmap/grid-row headers in the separate analysis build. A later incomplete analysis invocation was interrupted to release source editing, not counted as a pass. Final complete analyses parse all eight relevant translation units with zero compiler errors; full-TU/header style warnings remain visible. Changed owned lines introduce no modernize/performance warnings. |

The owner-sizing defect arose in this task's initial uncommitted integration; it
was corrected before the single atomic delivery commit. No separate speculative
fixup commit or shared wx algorithm modification was required. The fold mismatch
was a test-oracle error against the existing shared transient-expansion contract,
not a reason to change that contract or manufacture a fold Undo entry.

## Integrated acceptance

`integrated-build-3.log` builds the final trial-enabled application and all four
related regression targets. `production-final-build.log` separately builds the
final non-trial application without changing the accepted trial executable.
`directed-2.xml` reports all four document/editor/workspace/media regressions
passing in 68.61 seconds. The existing
`gacui_entry_folding_workflow_http_smoke` passes in 72.00 seconds with the unchanged
default expectation semantics and the new explicit effective-state option.

Native3 (`native-3.xml`, run `311c8da14b034f3bae640721be1037a2`) passed eight of
nine cases, including the complete first-session composition and normal Save.
Its new-process observation already had the correct clean reopened state, but
`Grid-Observe` rejected it against the scene's previous process identity cache.
The scene now retires that cache only after the first normal exit, before the
intentional second `Entry-Start`, matching existing scenarios. Per-process
identity checks and mailbox handoff invariants remain unchanged.

After the initial three-attempt budget was exhausted, a separate **one-run
directed diagnostic budget** was recorded before execution, based on that
independently verified lifetime error and a complete retained-snapshot restart
oracle audit. The cumulative failure count was not reset. The fourth actual run
(`native-directed-4.xml`, run `1d91ef948d8d4af3833bc9c26773f286`) passes all nine
ordered cases in 75.18 seconds, with six real menu routes and two distinct owned
processes exiting normally with integer code zero. All 18 pre-target menu
readiness samples pass their exact geometry/identity checks. No additional run
was performed after that pass.

| Requirement | Evidence |
| --- | --- |
| Full multilingual source, empty independent state | `EntrySelectionInitialCompleteMultilingualAssAndIndependentEmptyState` |
| Range selection, Back/Forward, branching, one-shot return, no content edit | `EntrySelectionRangeBackForwardBranchAndOneShotAnchorDoNotEditContent` |
| Visible no-create previous/next and reachable history-key positive control | `EntrySelectionExactNextPreviousAreNoncreatingVisibleNavigation` |
| Stable pin across sorting and content Undo/Redo | `EntrySelectionPinnedIdentityTracksSortAndContentUndoRedo` |
| Unavailable deletion target, Undo revival, safe missing clear | `EntrySelectionDeletedPinUnavailableRevivesOnUndoAndMissingClearNeverRetargets` |
| Hidden source target is revealed without changing persistent fold markers | `EntrySelectionHiddenPinnedTargetRevealsThroughItsActualSelectionOwner` |
| Timing-draft refusal; pin/clear retain the draft until explicit commit | `EntrySelectionTimingDraftBlocksNavigationButPinClearPreserveDraftUntilExplicitCommit` |
| Save retains session navigation but does not serialize it | `EntrySelectionSaveRetainsSessionHistoryAndPinWithoutSerializingNavigation` |
| Same-profile fresh process clears navigation/pin and continues saved composition | `EntrySelectionSameProfileRestartClearsHistoryAndPinAndContinuesSavedComposition` |

The final receipt index is `build-gacui/artifacts/edit10/acceptance.json`.
It records the source baseline/final commit, actual build configurations, all
native attempts and directed regressions, two spawn fingerprints matching the
unchanged accepted executable, and a small set of key result fingerprints.
The executable was built from the final implementation before the documentation
and atomic commit; its embedded version metadata still identifies the baseline
working-tree build, not a post-commit relink. No historical binary is represented
as current-source acceptance. Main-agent visual inspection checked the hidden
pin-return result and the same-profile restart continuation captures.

To reproduce with an already configured trial-enabled build:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo --target AegisubGac gacui-document-ops-smoke gacui-editor-smoke gacui-workspace-smoke gacui-media-commands-smoke --parallel
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo -R '^gacui_entry_selection_navigation_http_smoke$' --output-on-failure
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo -R '^gacui_(document_ops|editor|workspace|media_commands)_smoke$' --output-on-failure
```

## Explicit limits

Accepted native configuration is Windows x64 / RelWithDebInfo / 125% scaling,
English UI and multilingual ASS content, via AutomationService input and actual
Direct2D final-composition captures. Other DPI values, other operating systems,
Chinese UI, real IME, physical OS input and arbitrary popup families are not
certified by this workflow. The layout fix is located at the observed owner and
the observed scenario no longer reproduces its stale allocation; finite passing
runs are not proof that every native layout race is absent. No unrelated media,
clipboard or deferred editor consumer is claimed by EDIT-10 completion.
