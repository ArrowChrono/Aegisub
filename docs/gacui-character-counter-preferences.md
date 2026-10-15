# Character Counter Preferences

## Scope and implementation

This topic implements Interface Character Counter controls `preview106` through
`preview109` on Gac baseline `979793cccf23d01be2491f5fbe9bd92ec39849ec`.
The three integer controls retain the wx range `0..1000`; the character limit
uses `0` to disable warnings. Warning and error thresholds remain independent,
including warning values greater than error values.

The existing `EditorWindow::RefreshCharacterCount` consumer still uses
`agi::MaxLineLength` with the existing rendered ASS and ignore-flag semantics.
It now applies the configured syntax-error background when the longest line is
strictly greater than a positive character limit. A transparent background
restores the normal theme when the count recovers or the limit is disabled.
Limit and error-color subscriptions refresh only this label. They never reload
body text, move its caret, clear undo, or commit timing/metadata drafts.

CPS formatting and heat colors reuse the existing grid consumers and option
subscriptions. No counting algorithm, cache, grid display policy, or ASS editor
syntax/IME behavior is replaced. Preferences uses the existing
Load/ReadForm/Apply/Cancel/Restore transaction machinery; only changed values
are written.

## Reproduction

Run all commands from the repository root. Use an independent Windows C++20
RelWithDebInfo build with both hosts enabled, `WITH_TEST=ON`, `WITH_SMOKE=ON`,
`AEGISUB_BUILD_GACUI_HOST=ON`, `AEGISUB_GACUI_AUTOMATION_TRIAL=ON`, and
`WITH_GACUI_SKIA_AUDIO=ON`. Reuse installed dependencies read-only; do not reuse
another checkout's generated build tree. This session uses Ninja with the integration
flags `/Zi /O2 /Ob1 /DNDEBUG`, `/debug /INCREMENTAL`, and the existing
Unicode/Windows 10 macros; there are no reusable MSBuild nodes.

Acquire `Local\AegisubGacPreferencesBuild` before compilation/linking and
`Local\AegisubGacPreferencesNativeE2E` before native E2E. Bound the lock wait
separately from each test's own timeout. The native runner uses an inactive
owned desktop, private profile and artifact directory, HTTP AutomationService,
no global input and no real clipboard.

```powershell
cmake --build build-counter --config RelWithDebInfo `
  --target gacui-preferences-http-smoke AegisubGac gtest-run --parallel 4
cmake --build build-counter --config RelWithDebInfo --target test-aegisub --parallel 4
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-counter/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-counter/artifacts/character -Port 8960 -CharacterCounter
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-counter/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-counter/artifacts/generic -Port 8961
pwsh -NoProfile -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-counter/AegisubGac.exe `
  -ArtifactsRoot build-counter/artifacts/entry -Port 8962
```

The dedicated scenario retains the original 110-second worker, 120-second
supervisor, and 5-second request/state deadlines across both process launches.
It generates 180 ASS events covering eight independent text/duration patterns,
retains 24 named case snapshots and 16 exact final-renderer BMP/pixel-evidence
sets, and compares final ASS events to the independent complete corpus.
Both exits also compare every nonempty ASS record against an independent full
file oracle, including script information, styles and format/section records.
Only BOM, newline representation and genuinely empty lines are normalized.
The empty Project Garbage section is expected from the existing ASS writer,
not inferred from the saved output. Each launch retains `expected-final.ass`.

The pixel oracle is fixed to the pinned DarkSkin normal label text `#F1F1F1`
(`DarkSkin.cpp` label template and `darkColors.TextNormal`). CPS row foreground,
heat backgrounds, glyphs, blank invalid-duration cells and all eight corpus
patterns are checked independently against final-composition BMP pixels.

## Shared file integration hunks

- `editor_window.cpp` and `.h`: counter background lifetime, limit/error-color
  subscriptions and the existing count label consumer.
- `preferences_options.cpp` and `.h`: exactly the four new live values in the
  existing read/reset/write/equality transaction.
- `preferences_dialog.cpp` and `resources/preferences.xml`: only controls
  106..109, their bindings, validation, spinner setup and automation targets.
- `gacui_preferences_http_smoke.cpp`: counter snapshots, numeric descriptors,
  six spinner-arrow targets and only the new mode's capture/fixture fences.
- `run-gacui-preferences-http-smoke.ps1`: the new independent mode, exact result
  matrix validation, and generic inventory/default/scope updates for these four
  newly enabled values. Existing scenario counts and interfaces are preserved.
- `gacui_character_counter_preferences_http_scenario.ps1`: this topic's complete
  independent HTTP/native workflow.

No other session's checkout is modified. No commits are merged into
`exp-probe-gac` and no worktree is removed before integration acceptance.

## Requirement evidence matrix

The dedicated HTTP/native scenario uses these exact report-safe case names.
Each captured case checks actual label/grid text, native row identity where
applicable, independent RGB/glyph oracles and the fresh final-renderer pixels.
The final run results and artifact locations below determine acceptance; case
presence in source is not a passing result.

| Requirement | Evidence |
| --- | --- |
| ASS overrides, hard line breaks, CJK, supplementary-plane graphemes, whitespace/punctuation, noninteger CPS and invalid duration | `CharacterCounterNativeCorpusIntegerAndThresholdBoundaries` |
| Real numeric controls retain `0..1000`, reject `-1/1001`, stop arrows at endpoints; Cancel preserves disk and owner | `CharacterCounterNativeControlsAndNumericBounds`, `CharacterCounterCancelPreservesCompleteConfigAndOwner` |
| Limit equality is clear, excess warns, zero disables, increased limit recovers without reloading the body | `CharacterCounterLimitEqualIsClear`, `CharacterCounterLimitExceededHasNativeWarning`, `CharacterCounterLimitZeroDisablesAndClearsWarning`, `CharacterCounterLimitIncreaseRecoversWithoutBodyReload` |
| Decimal formatting refreshes existing cells; strict warning/error boundaries and fractional heat colors; reversed thresholds are allowed | `CharacterCounterDecimalRefreshesExistingNativeRows`, `CharacterCounterWarningEqualityAndFractionalGradient`, `CharacterCounterErrorEqualityUsesFullNativeError`, `CharacterCounterReversedThresholdsRemainAllowed` |
| Ignore flags affect both consumers and preserve rendered Unicode/ASS semantics; freshly scrolled rows inherit settings | `CharacterCounterWhitespaceFlagRefreshesBothConsumers`, `CharacterCounterPunctuationFlagRefreshesBothConsumers`, `CharacterCounterBothFlagsCountRenderedUnicodeNotOverrides`, `CharacterCounterNewScrolledRowsUseCurrentOptions` |
| Real native Undo/Redo roundtrip, complex uncommitted timing/metadata draft, multiselection, UTF16 caret, document IDs and full observed owner state survive Preferences | `CharacterCounterComplexMultiselectionDraftAndCaret`; strict owner-snapshot comparisons after Apply, OK, Restore and Cancel; full 180-event native Undo/Redo oracles retained before first exit |
| Only four requested keys change after final Apply/OK; Restore No preserves pending form; Restore Yes is immediately live and persists despite Cancel | `CharacterCounterOKCommitsWithoutDraftLoss`, `CharacterCounterOnlyOwnedConfigKeysChange`, `CharacterCounterRestoreNoRetainsPendingForm`, `CharacterCounterRestoreYesPersistsDefaultsAndScope`, `CharacterCounterRestoreThenCancelKeepsLiveDefaults` |
| Nondefault values load after a real process restart; two normal exits and complete final ASS match the retained independent oracle | `CharacterCounterFirstExitPreservesCompleteASS`, `CharacterCounterRestartLoadsPersistedOptionsAndNativeConsumers`, `CharacterCounterFinalASSAndTwoNormalExits` |

## Verification record (2026-10-16)

The final source was built with the configuration above. The complete initial
build finished 909/909; the final narrow integer-comparison and fixture-target
changes finished 9/9. Both requested application/fixture targets and `gtest-run`
completed with exit code 0. `build-counter/build-full.log` preserves the full
build and `build-counter/build.log` records the final incremental build.

| Validation on the final build | Actual result |
| --- | --- |
| Complete `test-aegisub` target | Exit 0; 2728 tests from 272 suites; 2682 passed, 46 skipped, zero failed; 38.668 seconds in the test executable |
| Dedicated Character Counter HTTP/native scenario, port 8960 | Worker and supervisor passed; all 24 exact cases, 24 assertions, 16 final-composition captures, two real fixture launches and two normal exits; supervisor 58.677 seconds, no timeout |
| Generic Preferences HTTP/native regression, port 8961 | Worker and supervisor passed; 13 assertions and normal exit; supervisor 87.097 seconds, no timeout |
| Real `AegisubGac.exe` entry/persistence regression, port 8962 | Worker and supervisor passed; 31 assertions and normal exit; supervisor 68.688 seconds, no timeout; original 310-second supervisor and 3-second request deadline retained |
| Full configured clang-tidy before/after comparison for four changed C++ files | All eight analyzer processes exit 0; zero compiler errors and zero new `modernize-*` / `performance-*` diagnostics |

The 46 skipped tests are not counted as passing. They concern the disabled
drawing Skia backend and unavailable optional native/media runtimes (including
xy-VSFilter, LsmasNative, AviSynth and libplacebo); their exact names and reasons
remain in `build-counter/test-aegisub.log`.

Clang-tidy is not warning-free. Diagnostic totals before/after are respectively
801/801 (`editor_window.cpp`), 278/279 (`preferences_dialog.cpp`), 250/255
(`preferences_options.cpp`) and 483/487 (the smoke fixture). The net increase of
10 is seven braces and three pointer-to-bool readability diagnostics; four
existing cognitive-complexity warnings also have changed score messages. No
checks were disabled or narrowed. Full logs, exported fixes and the normalized
multiset comparison are retained under `build-counter/tidy/`; the earlier
baseline invocation with incorrect quoted-header search order is retained in
`build-counter/tidy/pre-target-binding/` and is not counted as passing.

`build-counter/artifacts/acceptance-summary.json` records the final results,
remaining limitations, retained failed attempts and a small set of key binary
and result-file SHA-256 fingerprints. Its source is
`build-counter/summarize-acceptance.py`; it rejects stale results predating the
final build and requires both passing scenario and supervisor records.

Final artifact roots, relative to the repository:

```text
build-counter/artifacts/character/gacui-preferences-http-a052f9c4b5f84e73a90ee732f6573220
build-counter/artifacts/generic/gacui-preferences-http-697426506ccb4b65808f2e7ef6e5b620
build-counter/artifacts/entry/gacui-entry-persistence-695f6e3da2154e6886d359661e6ff09f-profile Ω space
```

The dedicated root retains `result.json`, `supervisor.json`, all named case
snapshots, original BMPs, per-capture pixel evidence and unchanged PNG previews.
The primary reviewer inspected the warning, recovery, decimal-CPS and count-5
frames; an additional visual pass covered the remaining capture states. No
counter clipping, modal obstruction or CPS-column misalignment was observed at
1700x1300. `visual-review.json` records the actual inspection scope, not a claim
about off-screen rows or narrower windows.

Both `first-launch/` and `second-launch/` retain `final.ass` and the independently
generated `expected-final.ass`: all 192 nonempty records match, including all
180 events and the complete section/header/style records under the declared
BOM/newline/empty-line normalization. The final private config persists the
nondefault values `2`, `12`, `16`, `true`; restart consumes those values rather
than compiled defaults. Native Undo and Redo retain separate full-corpus
snapshot artifacts.

Earlier failed attempts remain under the same artifact parent and are not
counted as passing. They exposed fixture/oracle setup errors (resize argument
order, asynchronous initial grid realization, fixed-theme label color,
zero-duration collision foreground, PowerShell boxed numeric keys, missing
toolbar target and restart-session cleanup ownership). In particular, the run
ending `54eedc0292ee4adaa33e2fa518a8d4df` completed 24 cases but failed worker
cleanup; its passing scenario JSON does not override its failed supervisor.
The final passing run above includes successful cleanup and supervisor exit.
No assertion, case or timeout was relaxed to obtain it.

Real IME composition was not separately exercised. This change does not alter
the body editor/IME implementation; pending draft, caret, Unicode, selection,
undo and redo behavior have the runtime evidence described above. Integration
merge/push and post-integration acceptance remain outside this worktree's
verification. The worktree and original artifacts are retained.
