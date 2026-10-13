# GacUI Commands Bar

Preferences → Interface → Commands Bar edits the ordered command button list. Each row shows Display Name, Command and the available host command label. The Description column uses an explicit help map when supplied, otherwise the existing host label; the full wx StrHelp catalog is not available in this host. New starts an editable separator row; Separator inserts a separator without entering edit mode. Edit enables the display name and command fields. Delete removes the selected row. Up and Down move the selected row; the corresponding button is disabled at the first or last boundary. The command choice list uses the real workspace command inventory.

Entries use `command/name|Custom display name`; an empty display name uses the command label. Empty entries are separators. Unknown commands remain in the stored and editable list and are skipped when rendering the runtime row. Repeated commands create separate buttons. The runtime row wraps as the editor narrows.

Apply persists pending changes and updates the runtime row. OK applies and closes. Cancel discards pending changes. Restore Defaults uses the existing confirmation: No retains pending values; Yes immediately restores disabled visibility and the single empty default entry, persists them, and reopens Preferences. A later Cancel does not undo Restore.

The inactive desktop HTTP workflow uses real native button clicks and textbox input, a five second request deadline, and a 200 second supervisor deadline:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/commands-bar -CommandsBar
```

The independent legacy startup partition retains the complete workflow and selects a focused real loader probe:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/commands-bar-legacy -CommandsBar -CommandsBarLegacy
```

Each run writes parseable `result.json`, `supervisor.json`, request records, exact state snapshots and process archives into a fresh artifact directory. A passing result requires a normal fixture exit. Runtime checks observe the actual document, audio viewport, drawn video frame and Automation Manager modal window; the fixture does not inject command execution.

## Configuration compatibility

Both typed string lists and legacy delimiter-separated strings use the same shared decoder. The user configuration loader converts only the legacy Commands Bar string into the compiled ListString option before assigning it. The compiled default is retained for Restore; other option type checks are unchanged. A later configuration flush writes the migrated list. The loader also reads an empty Commands Bar user array as the known ListString type, so deleting all entries survives a fresh process instead of falling back to the single empty default. Unknown commands and repeated entries remain in their original order.

The runtime consumes at most 64 normalized entries, including separator and unknown entries. Extra entries remain editable and persisted; a log warning records truncation when the complete configuration changes. Repeated or trailing separators are normalized only for display. Custom display names remain literal; default labels remove accelerator markers. Buttons query the existing editor, media and Automation command state and execute through the existing dispatcher. Configuration-driven rebuilds are deferred until the current event returns and old buttons are disabled while a rebuild is queued.

## Verification status

The final RelWithDebInfo host and fixture were built and verified with the existing build configurations. The complete Commands Bar workflow passed all 17 behavioral checks and exited normally under its 200 second supervisor. Its report, state snapshots, native input records and genuine Direct2D renderer captures are under `build-gacui/artifacts/commands-bar-final-report`. Screenshot paths in `result.json` include their process archive directory and resolve directly to the captured images.

The wrapping check resizes the logical client from 1280 to 1100 pixels, above the existing workspace minimum of 1000. It requires six buttons in at least three rows, verifies containment and pairwise separation, and verifies that the row overlaps neither the body nor the subtitle grid. Restoring 1280 requires the row to shrink and the editor/grid separation to remain valid. The editor requests the measured flow height in addition to any original-text area; changes return unused height through the existing splitter allocation.

| Verification | Actual result | Artifact root |
| --- | --- | --- |
| Commands Bar native workflow | 17 checks passed; normal exit | `build-gacui/artifacts/commands-bar-final-report` |
| Native Hotkey / document / media gates | 6 / 14 / 15 checks passed; normal exits | `build-gacui/artifacts/commands-bar-final-native-*` |
| Existing consumer workflows | General 13, Default Styles 23, Hotkeys 34, SRT 29, External Changes 43, AutosaveEveryChange 18, Autosave 12, Backup 14; all normal exits | `build-gacui/artifacts/commands-bar-final-regression-*` |
| Options persistence E2E | Three fresh processes passed; headless consumer evidence | `build-gacui/artifacts/commands-bar-final-options-e2e` |
| Full C++ suite on the GacUI branch | 2866 tests: 2843 passed, 23 skipped, zero failed; bounded process exit 0 | `build-dir/artifacts/commands-bar-final-cpp-correct` |
| Full C++ suite on exp | 2810 tests: 2808 passed, 2 skipped, zero failed; canonical `test-aegisub` target exited 0 | `build-dir/artifacts/commands-bar-core-final` in the exp checkout |
| Static analysis | Nine final C++ source checks; no errors or new modernize/performance warnings on changed lines; existing warnings remain | `build-gacui/artifacts/commands-bar-verification/clang-tidy.json` |

Earlier failed runs were retained separately. They exposed real legacy-string and empty-list loader fallbacks, the missing wrapped-row height allocation, and fixture input/capture/resize setup defects. The accepted report uses unchanged business-state assertions, single native actions, finite deadlines and the actual GacUI renderer. No new unit tests were added.
