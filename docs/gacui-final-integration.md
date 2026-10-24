# Final daily, command and language composition

## Status and entry

**Final acceptance did not pass. Both authorized entry calls were consumed on
2026-10-25, and GUI/native execution stopped.** B and C have separate successful
acceptance records, but neither those records nor A's earlier workflow certify
this composition. The failing Final wiring remains uncommitted working-tree
material, not an accepted test or product release gate. ACCEPT-05 stays open.

The tested product base is `fa5f8d2d1`, containing C (`d905d29fc`) and the three
B increments (`feb5207b3`, `bdae7714b`, `fa5f8d2d1`), plus the frozen Final
observations and scripts. The integration preserves Language before Options
and the toolbar action in its final separated View group. The tested Windows
x64 RelWithDebInfo executable has SHA-256 prefix `C34DF968C665A141`; the companion
PDB has prefix `810D4D664BBD9AC1`. Both calls used these same binaries.

The independent CTest entry is `gacui_entry_final_integration_http_smoke`. It uses
`AegisubGac` through the existing entry runner with
`-MergedDailyCloseExitWorkflow -IntegratedCommands`. The modifier is invalid
without the merged workflow. Worker/supervisor/CTest deadlines remain
**300/310/325 seconds**, shared by all phases and both process lifetimes, with a
final whole-run deadline check after proof and result serialization.

The intended nine-stage [A workflow](gacui-merged-daily-close-exit.md) remains
intact. Four additional markers produce the following thirteen-stage plan.
**Neither Final call completed its first marker; the table is planned coverage,
not a list of passed assertions.**

| Requirement | Evidence |
| --- | --- |
| Without media, configured toolbar shortcut hides and restores the same owner; actual View menu follows Show/Hide naming | `EntryIntegratedNoMediaToolbarShortcutRestoresOwnerAndMenu` |
| Selected Actor/Effect candidates and metadata commit | `EntryDailyMetadataChoicesStageAndCommitOneSelectedTransaction` |
| Unicode metadata and coalesced Undo/Redo | `EntryDailyFreeMetadataUnicodeUndoRedoPreservesUnselectedRows` |
| Actual drawn keyframe/non-keyframe and focus round trip | `EntryDailySeekFocusRoundTripAndDisplayedKeyframeHintPreserveEditor` |
| Complete independently checked applied-range PCM export | `EntryDailySeparatedSelectionExportsOwnedExactAppliedPcmRange` |
| Pending timing survives configured wx aspect preset aliases, exact mode/ratio/radio identity and drawn frame 26; Default restored | `EntryIntegratedPendingTimingAspectAliasesRestoreOwnerAndDrawnFrame` |
| Pending timing/history survive Drag and Clip shortcuts and the existing None button; no preview or Cross alias is introduced | `EntryIntegratedPendingTimingDragClipAndNonePreserveEditor` |
| Actual View → Language → Chinese selection → Cancel preserves complete drafts, configuration bytes and active English runtime locale | `EntryIntegratedLanguageCancelPreservesDraftConfigAndRuntimeLocale` |
| Preferences pending Close/Exit guard and Cancel | `EntryMergedDailyPendingPreferencesDisablesCloseExitAndCancels` |
| Actual dirty File Close Cancel and continued editing | `EntryMergedDailyDirtyCloseCancelPreservesHistoryAndContinuesEditing` |
| Save checkpoint and complete ASS/media | `EntryDailySavePreservesMetadataMediaAndCompleteSubtitleContent` |
| Actual File Close, same-profile saved-file restart, maximized/current media/drawn frame; restored toolbar/Default aspect/None and English locale | `EntryDailyNormalCloseRestartsSameProfileMaximizedAndSavedDocument` |
| Continued metadata edit, Save and actual File Exit | `EntryDailyRestartContinuesMetadataEditingAndNormalSaveClose` |

## Ownership and scope

No command is executed through the observation channel. Added observations read
the existing toolbar mount, command/menu states, video aspect owner and actual
visual-tool buttons. None is an existing icon button, not an invented caption or
`video/tool/cross` mapping; input requires its real window, bounds, every ancestor
and native-client containment. The initial toolbar setting is restored before
the daily editing phases; aspect and tool selection return to their initial
state before language and Close/Exit work.

The final helper directly reuses the language scenario's target, dialog answer,
draft preservation and locale assertions. Runner loading defines the language
helpers first, then loads the daily scenario to restore `Entry-Scenario`; no
language scenario or separate profile seed is executed. Available language IDs
come from the shared independent catalog initializer, never from observed choices
used as their own expected values.

The final test deliberately covers **language Cancel only**. It does not replace
C's independent confirmation/Chinese/English restart matrix. Likewise the B
custom-aspect dialog, detached owner and pending-preview transition checks retain
their separate focused scope. No new preview gesture or advanced tool is added.
The final restart observes the ordinary initial None state after explicitly
restoring it before Save; it does not claim visual-tool persistence as a feature.

Artifacts are written to
`build-gacui-preferences-validation/artifacts/entry-final-integration/` when that
build directory is selected. `integrated-proof.json` supplements the A artifacts
with ordered actual input identities and restart runtime state. Each execution
must bind the final source, binary and configuration; completion requires the
actual thirteen markers, two normal process exits and strict proof validation.

General input, native ownership and evidence rules remain in the existing
[automation boundaries](../.github/Memories/gacui-automation-boundaries.md).

## Actual executions and retained failures

| Entry | Actual result | Attribution and boundary |
| --- | --- | --- |
| Final1 | CTest failed in 5.71 s; worker 3,930 ms; zero markers | New `Integrated-ToolbarMenu` sent `!KeyPress:Escape`. Actual SDK key names require `Esc`; request 13 returned `Syntax Error!`, correctly rejected by the exact `Queued` check. Only this literal was corrected, independently reviewed, and checked against the pinned/built SDK parser and all seven configured chords before Final2. |
| Final2 | CTest failed in 25.60 s; worker 23,964 ms; zero markers | `Ctrl+Alt+T` was queued but toolbar visibility did not change within the existing 20-second state wait. The new fixture chose seven `Ctrl-Alt-*` bindings, whereas existing `EditorWindow::OnKey` deliberately returns before command lookup for Ctrl+Alt to preserve native AltGr input. This contract originates in `dd245b37ac`; it is not a B/C regression. |

Final2's saved profile contains the requested toolbar binding. The command
remained present and enabled, its option and actual mount remained visible,
and the project-input owner was idle. Changing Default to GacUI context cannot
fix a rejection before either context is scanned. The SDK lexical check before
Final2 established valid key names, not application-level shortcut eligibility;
that incomplete fixture review did not establish the latter contract.

Both defects were introduced by the new, uncommitted Final helper; there is no
committed introducing revision for them. No product guard, timeout, assertion,
failure record or GUI allowance was relaxed. Neither failure establishes normal
application exit or the downstream PCM, document, language, restart and Close/Exit
composition. The exact owned native PIDs, workers and port 8932 were absent after
cleanup; the original results omit `cleanup_error`, rather than reporting it as
explicit null. The successful early View-popup observation does not supply A2's
missing Actor/Effect/File popup-native proof retroactively.

Raw runs remain under `build-gacui-preferences-validation/artifacts/entry-final-integration/`:

- `gacui-entry-persistence-20a3d5253f8148bdb125506a34e8e81c-profile Ω space`
- `gacui-entry-persistence-a7736d52849944e290bdcc913f9e1a9d-profile Ω space`

The first directory preserves the shared failed-run EXE/PDB and the before/after
key-name correction evidence. Source snapshots, exact bindings, CTest logs/XML,
budgets and cleanup readback remain under the build directory's
`artifacts/four-lines-20261024/`.

## Completed non-GUI gates

- The integrated `AegisubGac` target built successfully in 183,956 ms, within the
  900-second bound, using serial compilation and the existing Gac/automation/Skia
  audio configuration. Owned-job cleanup completed separately in 1,334 ms.
- The existing wx-enabled `test-aegisub` configuration ran without filters or
  sharding: 2,976 cases, **2,954 passed, 22 skipped, zero failed/errors/disabled**.
  Test execution was 37.305 s; the complete build-and-test target took 91,750 ms.
  Skips cover unavailable AviSynth and xy-VSFilter, a Unix-only name case, and the
  inverse Skia-disabled case. These are not GUI acceptance passes.
- Default clang-tidy completed the final `main.cpp` observer consumer and
  `workspace_layout.cpp`, with no new changed-line modernize/performance warning.
  The first analysis retained a setup failure: the independent compile database's
  stale generated Workspace header preceded the current VS header. A layout-only
  rerun corrected include precedence without editing the database, generated
  files or product source. All raw warnings and the failed invocation remain.
- The 41 report/native-map/FileMenu consumers and six PowerShell parse checks
  remain offline evidence. The nine later key-contract checks are also static;
  they do not replace the failed runtime composition.

## Smallest follow-up, not executed

Keep the product's AltGr/native-input boundary. In the fixture only, choose
supported configured chords after checking every existing seeded context for
collisions, and check both SDK syntax and the actual application dispatcher.
Then perform one separately authorized bounded invocation of the same complete
thirteen-stage composition. No third Final call, additional CDB run, or transfer
from another line's allowance is authorized or performed by this batch. Until
that succeeds, retain the unaccepted wiring and the open ACCEPT-05 status.
