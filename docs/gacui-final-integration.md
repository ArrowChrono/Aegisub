# Final daily, command and language composition

> Evidence availability: some historical artifact paths in this document are no longer present at their original locations. See the [validation artifact index](gacui-validation-artifact-index.md) for the checked paths and archive locations.

## Status and entry

**The separately authorized single Final follow-up passed on 2026-10-25.**
All thirteen ordered stages completed in one shared profile/document workflow
with two normal process lifetimes. This closes ACCEPT-05 for the tested Windows
x64 RelWithDebInfo, entry-automation/Skia-audio, 120-DPI configuration. It is
independent evidence for the actual integrated version, not an inference from
B/C standalone passes or a retroactive repair of A2's popup-native proof.
The original two failed calls remain failed; the additional allowance was used
exactly once and no further GUI/native/CDB run was performed.

The tested product base is `fa5f8d2d1`, containing C (`d905d29fc`) and the three
B increments (`feb5207b3`, `bdae7714b`, `fa5f8d2d1`), plus the frozen Final
observations and scripts. The integration preserves Language before Options
and the toolbar action in its final separated View group. The tested Windows
x64 RelWithDebInfo executable has SHA-256 prefix `C34DF968C665A141`; the companion
PDB has prefix `810D4D664BBD9AC1`. All three calls used these same binaries.
The successful follow-up used HEAD `8702d559b` plus the frozen Final delta,
whose compiled files are unchanged from the integrated build. The only change
after Final2 was seven fixture shortcut strings and their seven matching IO
strings; the final helper SHA-256 prefix is `84466EB07FECC312`.

The independent CTest entry is `gacui_entry_final_integration_http_smoke`. It uses
`AegisubGac` through the existing entry runner with
`-MergedDailyCloseExitWorkflow -IntegratedCommands`. The modifier is invalid
without the merged workflow. Worker/supervisor/CTest deadlines remain
**300/310/325 seconds**, shared by all phases and both process lifetimes, with a
final whole-run deadline check after proof and result serialization.

The nine-stage [A workflow](gacui-merged-daily-close-exit.md) remains intact.
Four additional markers produce the following thirteen stages, all passed by
the separately authorized follow-up. Neither original failed call completed
its first marker.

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
| Separately authorized single follow-up | **PASS**, CTest 39.70 s; worker 38,036 ms; supervisor 39,154 ms; all thirteen markers | Only the fixture chords changed, after complete seed, SDK and application-consumer review. PIDs 103312 and 21464 exited normally with code 0 using the same profile and executable. |

Final2's saved profile contains the requested toolbar binding. The command
remained present and enabled, its option and actual mount remained visible,
and the project-input owner was idle. Changing Default to GacUI context cannot
fix a rejection before either context is scanned. The SDK lexical check before
Final2 established valid key names, not application-level shortcut eligibility;
that incomplete fixture review did not establish the latter contract.

Both defects were introduced while the new Final helper was uncommitted; there
is no committed introducing revision for them. No product guard, timeout, assertion,
failure record or GUI allowance was relaxed. Neither failure establishes normal
application exit or the downstream PCM, document, language, restart and Close/Exit
composition. The exact owned native PIDs, workers and port 8932 were absent after
cleanup; the original results omit `cleanup_error`, rather than reporting it as
explicit null. The successful early View-popup observation does not supply A2's
missing Actor/Effect/File popup-native proof retroactively.

Raw runs remain under `build-gacui-preferences-validation/artifacts/entry-final-integration/`:

- `gacui-entry-persistence-20a3d5253f8148bdb125506a34e8e81c-profile Ω space`
- `gacui-entry-persistence-a7736d52849944e290bdcc913f9e1a9d-profile Ω space`
- Successful follow-up: `gacui-entry-persistence-33c61332b5e641eeaab3d1ac25f3182b-profile Ω space`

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
  remain offline evidence. The nine earlier key-contract checks were also
  static; neither they nor the later preflight replace actual runtime evidence.

## Follow-up input correction and actual readback

The product's AltGr/native-input boundary remains unchanged. The fixture uses
`Ctrl-F1/F2/F3/F5/F6/F7/F8` for toolbar, four aspect presets, Drag and Clip;
F4 is excluded because combo controls reserve it, and Ctrl-F6 is distinct from
daily's bare F6. No default user shortcut or product dispatcher changed.

The offline preparation executes only the real seed prefix, never application
startup. Its complete migrated map has 58 bindings; the old replay equals all
58 tuples in the Final2 profile, and the new map changes only the seven intended
bindings. The effective/default/host inventory covers fifteen contexts and
105 candidate/context resolutions with no collision. SDK syntax, modifier flags,
Alt/Tab handling, text/timing/control preservation, shared lookup and GacUI
fallback were reviewed together. Other scenarios' separate-profile key uses are
recorded rather than misreported as zero occurrences across the repository.

The actual follow-up then established:

- 300 complete strict UTF-8 JSON Controls responses and 120 exact `Queued` IO
  responses, with nine new integrated action receipts matched to real input.
- Eleven popup-target receipts cross-checked against the same Grid native map
  and raw Controls: actual popup HWND differs from main, with current PID/owner,
  client/DPI, target and complete ancestor containment. Actor and Effect IO target
  their distinct opaque popup IDs. Each File-menu input follows a new observation
  after capture, rather than reusing the pre-capture geometry.
- Complete PCM bytes for `[882,68355)` at 44,100 Hz, mono 16-bit: all 134,946
  bytes match both the source range and an independent sample formula. Pending
  timing at 1.77 s is not used as the applied export boundary.
- Byte-identical saved/restarted ASS, retained media, maximized restoration,
  actual drawn frame 26 and continued editing. Aspect aliases share the original
  radio owner; pure Drag/Clip/None selection leaves document/history/draft intact.
- Actual Chinese selection followed by Language Cancel preserves configuration
  bytes and English runtime state; restart restores toolbar visible, Default
  aspect, None and English. This remains Cancel-only language composition, not
  a replacement for C's separate Chinese/English confirmation/restart matrix.
- Both normal exit receipts, followed by zero surviving owned native processes,
  workers or port-8932 listeners. Primary review inspected the original language,
  Close-Cancel continuation and maximized-restart images.

The same raw directory contains independent verification and cleanup records.
Shortcut preflight remains under
`artifacts/final-integration-offline-20261024/final3-shortcut-contract/` in the
build directory. Original failures, the earlier missing native proof and all
uncovered platform/physical-input/alpha/held-loader-race limits remain intact.
