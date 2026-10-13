# Gac hotkey preferences workflow

The Hotkeys page now edits the same shared map used by the editor and media command dispatcher. Search follows wx: case-insensitive substrings of command names and chord strings. Context headers remain visible. New adds a binding in the selected context; Edit enables native chord capture; Delete removes one selected binding. Existing host command labels and candidates are reused, while unknown commands remain editable as literal names. The host-label column is not a replacement for wx's entire help-text catalog.

## Configuration lifecycle

The open window owns a pending snapshot. Apply and OK replace only that snapshot's owned contexts in the current map, including rows hidden by the search filter. Contexts added externally after the snapshot remain intact; concurrent edits inside an owned context are replaced by its draft. Duplicate bindings, unsupported commands and legacy contexts are retained. Cancel discards changes made since the last Apply. Reopening and a fresh process use the applied configuration through the shared loader.

Empty placeholders are omitted. A nonempty command with an empty chord remains in memory; the existing shared writer omits empty chords on disk. A valid empty profile with completed migrations stays empty rather than acquiring defaults. Pending migrations use the existing shared migration rules and typed options markers. The legacy modifier-object format and its backup remain compatible.

Restore first confirms. No preserves both drafts and active configuration. Yes parses the compiled defaults through the shared Hotkey constructor, adds the existing Gac host defaults, persists immediately, then closes and reopens the preferences window. Cancel afterward retains those restored defaults. This preserves the existing separate options/hotkey persistence contract and does not introduce a transaction across both files.

## Native input

Capture uses the host key-name converter and shared chord formatter. It accepts Tab locally and blocks the associated character phase only while the capture field has focus. The preferences window temporarily withholds its Alt-action service for that field. Ordinary search and command fields retain their text-editing behavior. Pure-modifier filtering in normal runtime dispatch is unchanged.

The pinned Gac graphics host used to offer Alt input to its menu manager before the shared shortcut manager. The first shared Gac adapter, introduced in c17d9fbe0, therefore could not execute combinations such as the default Alt-O when native Alt handling consumed the event. A strict build-local patch now offers Alt combinations to the shortcut manager once, observes owner disposal around the callback, and falls through to the original menu handling when no command executes. Modal and owned-popup guards remain authoritative. The pinned vendor files are unchanged.

## Acceptance

The final application and directly affected fixtures were built for x64 RelWithDebInfo with Gac and Skia audio enabled. The frozen source and binary hashes are in `build-gacui/artifacts/hotkeys-commit-source.json`. The final continuous native-input workflow passed all 34 checkpoints in 31.8607 seconds, with six distinct processes exiting normally. Its supervisor used a 200-second total deadline and five-second request/assertion deadlines, on an isolated inactive desktop with no global input or real clipboard access.

Final workflow artifacts are under `build-gacui/artifacts/hotkeys-commit-validation/gacui-preferences-http-dee882dee4024227972ad44bf1973562/`. They include `result.json`, `supervisor.json`, phase-specific configuration and process records, and `hotkeys-process-edited/preferences-1.bmp`. Earlier successful runs and failed diagnostic attempts remain available separately. The screenshot was inspected at original resolution.

| Requirement | Evidence |
| --- | --- |
| Search, row editing and literal unsupported commands | `HotkeysSearchUsesCommandAndChordAndFilteredNewRemainsVisible`, `HotkeysWorkspaceLabelsAndUnknownFallbackRetainAllBindings`, `HotkeysDeleteOneDuplicateAndOkCommitPreserveAllOtherRowsAndDraft` |
| Native chord capture | Checkpoints cover bare/Shift letters, Tab/Shift-Tab, Control/Shift/Alt, Alt-letter, Escape, combined modifiers plus function key, navigation, numeric keypad, and Back/Forward mouse buttons |
| Apply, Cancel, reopen and persisted compatibility | `HotkeysApplyMergesOwnedContextsPreservesForeignUnknownDuplicatesAndComplexDraft`, `HotkeysCancelDiscardsAllCapturedPendingChangesAndPreservesLegacyBytes`, `HotkeysApplyThenFurtherEditCancelReopenAndActualBodyShortcutRetainAppliedMap`, `HotkeysFreshProcessRestartUsesSharedLoaderAndPersistedCompleteMap` |
| Actual editor, grid, audio, video and modal routing | `HotkeysEditedOwnerBindingIsBlockedBehindModalPreferences`, `HotkeysEditedGridAltFunctionBindingDuplicatesExactSelectedEvent`, `HotkeysEditedAudioAltFunctionBindingChangesExactViewportOnly`, `HotkeysEditedVideoAltNavigationBindingRequestsAndDrawsExactlyNextFrame`, plus the body shortcut checkpoint |
| Restore and native menu fallback | `HotkeysRestoreNoPreservesCompleteMap`, `HotkeysRestoreYesImmediatelyPersistsCompiledAndHostDefaultsAndReopens`, `HotkeysCancelAfterRestoreKeepsDefaultsAndActualDefaultShortcutOpensPreferences`, `HotkeysUnboundAltMenuAndPopupNavigationRemainNative` |
| Authoritative empty configurations and migration | `HotkeysValidEmptyCompletedMigrationProfileRemainsEmptyAcrossOpenCancel`, `HotkeysValidEmptyCompletedMigrationProfileSurvivesFreshRestart`, `HotkeysPendingMigrationsUseSharedLoaderWithoutOverlayingDefaults`, `HotkeysMigratedEmptyProfileIsStableAcrossFreshRestart` |

The final native `hotkey` and `document-ops` gates passed in `build-gacui/artifacts/hotkeys-accepted-related/`. The complete 15-case native `media-commands` gate passed in `build-gacui/artifacts/hotkeys-media-final-close/gacui-media-commands-07ae41bf0b3641d7b90c7350c7e2a863/`, with normal worker exit and a 120-second deadline. Its independent source hash is in `hotkeys-accepted-media-source.json`.

Seven inherited preference/file workflows also passed, with normal exits and unchanged finite deadlines:

| Workflow | Checkpoints | Artifact root |
| --- | ---: | --- |
| General preferences | 13 | `build-gacui/artifacts/hotkeys-regression-preferences/` |
| Default styles | 23 | `build-gacui/artifacts/hotkeys-regression-defaultstyles/` |
| SRT open/edit/save/reopen | 29 | `build-gacui/artifacts/hotkeys-regression-srt/` |
| External file changes | 43 | `build-gacui/artifacts/hotkeys-regression-externalchanges/` |
| Autosave every change | 18 | `build-gacui/artifacts/hotkeys-regression-autosaveeverychange/` |
| Timed autosave | 12 | `build-gacui/artifacts/hotkeys-regression-autosave/` |
| Backup | 14 | `build-gacui/artifacts/hotkeys-regression-backup/` |

Those seven runs precede the final two hotkey-row comparisons being changed from integer casts to standard signed/unsigned comparison helpers for static analysis. The final frozen build revalidated the complete hotkey workflow and all three directly related native gates. No other production behavior changed between these versions.

The existing Gac-disabled `build-dir` configuration was preserved for the complete C++ suite: 2866 tests, zero failures, 2843 passed and 23 skipped, with normal build/test exit. Fresh XML and the bounded process record are `build-dir/artifacts/hotkeys-full-cpp.xml` and `hotkeys-full-cpp-process.json`. All seven modified C++ files were checked with clang-tidy against the separate `build-tidy` database. The missing generated grid header was generated before repeating the fixture check. New modernize/performance warnings were corrected; remaining warnings in the editor callback and font-catalog fixture are inherited.

## Independent stale-menu test correction

The old native media test expected the Automation root menu to be disabled when the global script factory was unavailable. The later local Lua integration in c08da79bb changed that behavior: an empty host still exposes Automation Manager and Reload All Scripts, with a disabled no-macros placeholder. The test now waits for bounded asynchronous initialization, inspects the actual dynamic popup controls in visual order, checks the exact three labels and enabled states, clicks the disabled item, and completes the existing bounded popup-close protocol before subsequent owner keys. All original 15 cases and their precise result protocol remain intact. This test-only correction is committed separately.

The scenarios cover representative keys and contexts on Windows, not every IME, OEM keyboard or operating-system variation. The earlier unrelated queued-click publication report remains unresolved. This implementation's layout-construction failure was diagnosed with a bounded dump and corrected; its secondary cleanup observation is not claimed as an independent fix.

## Reproduction

Run from the repository root using the existing build configuration:

```powershell
cmake --build build-gacui --config RelWithDebInfo --target AegisubGac gacui-preferences-http-smoke gacui-hotkey-smoke gacui-media-commands-smoke gacui-document-ops-smoke --parallel 2
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 -Executable build-gacui/RelWithDebInfo/gacui-preferences-http-smoke.exe -ArtifactsRoot build-gacui/artifacts/hotkeys-repeat -Hotkeys -CaptureDialogs
```

Use the repository's configured CMake executable if it is not on PATH. The runner creates a new run directory, retains failed artifacts, and enforces its total deadline. This increment does not add a Commands Bar editor or another ordinary subtitle format.
