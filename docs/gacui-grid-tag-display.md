# GRID-03 direct override-tag display commands

## Semantic and state boundary (selected before implementation)

The wx commands in `src/command/grid.cpp` define fixed, radio-style choices:
`grid/tags/show` = 0, `grid/tags/simplify` = 1, `grid/tags/hide` = 2.
They are not aliases for advancing a cycle. Gac already consumes the same
`Subtitle/Grid/Hide Overrides` option and the shared
`presentation::FormatSubtitleGridText` formatter. The existing
`grid/tag/cycle_hiding` advances 0 -> 1 -> 2 -> 0 and retains its activity message.
Direct commands only select the fixed preference, matching wx; repeated selection
is idempotent and does not manufacture an activity message or document edit.

Show retains the complete original string. Simplify inserts the entire configured
`Subtitle/Grid/Hide Overrides Char` string for each opening brace block; Hide
inserts nothing. Adjacent blocks are independent. An unmatched opening brace
consumes the remainder, including one replacement in Simplify. This preserves
the existing shared formatter rather than introducing an ASS parser or changing
malformed-input behavior. The replacement may be Unicode, multicharacter or empty.
The preference affects grid presentation only, never the body editor or ASS text.

There is one persisted profile option, not a document mode or independent radio
state. All three command checked predicates read it; the XML View menu forwards
the editor's checked state and displays the existing radio marker style.
Changes from the cycle, direct commands or another option consumer refresh both
grid presentation and command consumers. Show Tags uses the unused View mnemonic
T; the preexisting Subtitles only S route is unchanged.

The commands are available without a loaded subtitle and are not grid-focus-only.
They require the configuration owner and respect the existing modal/interaction
`CommandsBlocked` boundary. Pending timing/body/metadata input does not transfer
ownership: switching display must not apply, discard, reload or normalize it.
Selection, active identity, caret, fold state, source metadata, revision, modified
state, Undo/Redo and navigation history remain owned by their existing layers.
Save/Load/New do not reset this profile preference; a normal process exit and
same-profile restart retain it. It is not serialized into ASS.

## Ownership and lineage

`8c2b56bc5` added Gac's three-mode grid rendering and native toolbar cycle, but
did not register the three wx direct-command names or View menu leaves. GRID-03
was explicitly partial in the migration ledger. This delivery closes that Gac
integration gap, not a defect in the shared formatter or wx command algorithm.
The editor owns dispatch/guards/checked predicates; Workspace XML owns captions,
ordering and radio marks; the media menu facade forwards editor state without a
workspace-fallback query (which would create recursive delegation).

## Verification protocol

Focused workspace assertions were authored before the implementation and retained
under `build-gacui/artifacts/grid03/workspace-tests-before-implementation.cpp`.
They cover fixed targets, repeat selection, external option-to-radio refresh,
no-document commands, actual grid cells/provider text and timing-draft/history
preservation alongside the existing native toolbar cycle. The missing registration
was established by source audit, not represented as an executed red compiler run.

The combined native workflow uses actual menu/keyboard input, independent
expected display literals, complete multilingual ASS, nonfirst active row and
multiple selection, pending timing input, Save and same-profile fresh process.
It must check actual realized text and native menu geometry before input, retain
all failed attempts and use a nonresettable scenario deadline. The declared
initial native budget is at most three attempts, not three successes.

Execution results and explicit platform limits follow below after actual runs.

## Requirement checks and combined native result

| Requirement | Evidence |
| --- | --- |
| No-document fixed targets and exclusive actual menu radio state | `EntryTagDirectModesWithoutDocumentHaveExclusiveNativeRadioState` |
| Complete 64-row source, persistent folded groups and independent multilingual display literals | `EntryTagCompleteMultilingualFoldedSourceUsesLiteralSimplification` |
| Repeated direct selection, cycle composition, actual body hotkey, non-BMP caret, multiple selection and unchanged source/history | `EntryTagDirectRepeatCycleAndBodyHotkeyPreserveSelectionCaretAndHistory` |
| End-before-start invalid input and ordered-valid timing drafts remain pending through all direct modes and cycle | `EntryTagTimingDraftRemainsOwnedAcrossAllDirectModesAndCycle` |
| Explicit timing commit, Undo, mode change with Redo retained, Redo and full ASS Save | `EntryTagDisplayPreservesRedoAndComposesWithExplicitTimingUndoRedoSave` |
| Normal close persists the exact mode/replacement; a second owned process reopens clean history and continues direct/cycle operations | `EntryTagSameProfileRestartRetainsModeAndReplacementAndContinuesComposition` |

The final native attempt is `native-2.xml`: all six ordered cases pass in 41.42
seconds (worker elapsed 39,803 ms), with four exact command routes and two
distinct owned processes exiting normally with integer zero exit codes.
All 15 pre-input popup readiness samples pass the existing exact owner/geometry
checks at 120 DPI; no tolerance, coordinate offset or capture retry was added.
The retained run ID is `1afe41b249744d538bda196814acbc3a` under
`build-gacui-preferences-validation/artifacts/entry-tag-display`.
Main-agent visual inspection checked the real View radio marks, the pending-timing
composition and the fresh-process continuation captures.

The existing `gacui_workspace_smoke`, `gacui_media_commands_smoke` and
`gacui_editor_smoke` all pass (`directed-1.xml`, 62.51 seconds total).
The enhanced existing `WorkspaceNativeTagModesPreserveHistoryAndDraft` scene
also checks fixed target transitions, repeat selection and external option updates
against both editor checked state and actual native menu Selected.
`WorkspaceWxMainToolbarInventoryAndDisabledNativeInput` includes all three direct
commands without a loaded document. No new C++ unit test was needed for the
unchanged shared formatter.

The full `test-aegisub` target exits zero and executes 2,947 tests: 2,925 pass,
22 are explicitly skipped and none fail (`full-unit-2.log`). This target runs
gtest itself; it was not followed by another success-count-resetting unit run.

The existing combined `gacui_entry_selection_navigation_http_smoke` also passes
once in 71.70 seconds (`selection-regression.xml`), revalidating the shared
menu observer's original consumer. `production-build.log` separately builds
the final non-trial `AegisubGac` in the existing `build-gacui` configuration;
it does not relink or replace the accepted trial executable.
## Retained failures and corrections

Every attempt remains under `build-gacui/artifacts/grid03` and the entry runner's
`entry-tag-display` artifact directories. No failure was deleted, excluded or
counted as a pass. The initial three-attempt native budget was declared before
execution; only two actual attempts were used and no additional run followed
the passing attempt of that scenario.

| Receipt | Actual result and interpretation |
| --- | --- |
| `integrated-build-1.log`, `full-unit-1.log`, `sandbox-build-cancellation.txt` | Restricted-sandbox MSBuild stalled at startup and was explicitly cancelled. These are not passing builds or product-test failures. Native scoped builds and the full unit target subsequently exited zero outside that restriction. |
| `integrated-build-2.log`, `integrated-build-3.log` | Application and all three focused regression targets built successfully. The final build includes the completed observer and exact 94-leaf/21-mark menu inventories. |
| `native-1.xml`, run `60abbc5007a34c0daf41a19cc1f5dfd5` | Failed in 6.06 seconds before the first case: the new no-document menu step used the existing owner-proof helper before binding its original window/grid/HWND identity. This was a scenario lifecycle defect, not evidence of a product menu ownership failure. |
| Scenario identity correction | Bind identity immediately after each process's first no-document observation; do not overwrite it on file load. Retire the old cache only after the first normal exit. Valid-draft waiting additionally checks exact text, and the body hotkey has an explicit focus/UTF-16-selection positive control. Owner assertions and deadlines were not relaxed. |
| `native-2.xml` | All six cases pass after the directed scenario correction; cumulative failed-run count remains one. |
| `tidy-workspace_layout.log`, `tidy-gacui_media_commands_smoke.log` | Initial analysis encountered stale/missing generated Workspace headers in the separate analysis build. Resource regeneration in that build and final analyses resolve those compiler errors. The failed logs remain retained. |
| `tidy-*.log`, `tidy-owned-diagnostics.json` | Final analyses parse all five changed C++ translation units with zero compiler errors. Existing full-TU/header warnings remain; one changed test line has a nonblocking implicit-bool style warning. No changed owned line introduces a modernize or performance warning. |
| Independent review | Before native input, review detected a duplicate View S mnemonic in the initial uncommitted XML. Show Tags now uses T, keeping the existing Subtitles only S route. This was corrected within the atomic delivery, not recorded as a separate historical product defect. |

## Reproduction and explicit limits

Use the existing trial-enabled configuration without overwriting user build options:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo --target AegisubGac gacui-workspace-smoke gacui-media-commands-smoke gacui-editor-smoke --parallel
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo -R '^gacui_entry_tag_display_http_smoke$' --output-on-failure
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo -R '^gacui_(workspace|media_commands|editor)_smoke$' --output-on-failure
```

Native acceptance covers Windows x64 / RelWithDebInfo / 125% scaling, English UI,
multilingual ASS and actual AutomationService input/rendered Direct2D composition.
Only Show's body hotkey is dynamically exercised; Hide/Simplify use real menu
input, with common routing inspected statically. Modal/interaction refusal and
configuration-unavailable guards were reviewed on the shared dispatch path, not
claimed as new dynamic scenario passes. Other operating systems, DPI values,
Chinese UI, physical keyboard input and real IME are not certified here.
The receipt index `build-gacui/artifacts/grid03/acceptance.json` binds the final
source, configurations, selected executable/result fingerprints and all runs.
The accepted trial executable was built before the documentation/atomic commit;
its embedded version identifies that working-tree build, not a post-commit relink.
