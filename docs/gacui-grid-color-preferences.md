# GacUI Grid in-frame background preferences

Interface → Colors → Subtitle Grid now edits the shared
`Colour/Subtitle Grid/Background/Inframe` RGB setting through the native color
swatch and existing picker. Selection is pending until Preferences Apply or OK;
picker Cancel and Preferences Cancel retain the existing configured color.
Confirmed Restore immediately resets the bundled RGB 255,253,234 default.

The existing C++ option-change subscription refreshes the already-realized grid
rows; their template remains responsible for the fixed alpha-64 tint and the
existing selected-row and comment suppression. No second grid-color store,
renderer path or row-reconstruction mechanism is introduced. The readonly field originated in `293d3617e`; the existing displayed-frame
consumer and refresh subscription were introduced in `4ce040970`. The missing
Preferences binding prevented that existing path from consuming native Apply.
This change does not port the other Grid colors or Visual Tools.

## Reproduce

Run from the repository root using a matching Automation-trial verification
build, preserving private profiles, desktop isolation and original deadlines:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/grid-inframe-color -Port 8943 -GridColor
```

The scene uses the existing dummy video form, real frame seek and 160 mixed
subtitle events. It checks independent default/chosen RGB literals, native row
identity, alpha 64, selected/comment suppression, actual final-composition pixel
RGB deltas and exact restored pixels. Complex invalid metadata drafts, UTF-16
caret, complete events/styles/history/selection/IDs/source/columns and viewport
remain fenced. Freshly realized rows and the final saved ASS are also checked.

## Verification

The final focused `Run-GridColor` scene passed in 22.049 seconds with normal
exit and four native final-composition captures paired with full states. The
pixel artifact records the independent default/chosen alpha-64 RGB expectations
and the real observed sample before and after Apply. Restore also verifies exact
default sample RGB, not merely that the configured value changed.

The picker keeps recent colors and window position in shared Tool settings.
After proving pending Preferences Cancel preserves complete raw config bytes,
the existing native Config fence Flushes that real picker state. Repeating the
same choice permits a strict Apply oracle: exactly the Grid in-frame key may
change, and Tool values must remain identical. No picker keys are excluded.

Diagnostic failures are retained separately, not counted as acceptance. The
initial seed exposed an existing case-insensitive `$hotkeys` local collision
with the Hotkeys switch introduced in `003276d90`; the Grid seed now uses a
separate local name. Another attempt reached the real picker/default-pixel checks
but its Config fence was occluded by unrelated generic fixture numeric practice
controls. Only Grid-color mode omits that practice panel; the complete generic
Preferences scenario still covers it. No application-color defect, relaxed
assertion or increased timeout is claimed for these fixture issues. The main-directory settings remain unchanged. With user approval, the old
entry-trial C/C++ flags were aligned to the main Windows Unicode configuration;
its RelWithDebInfo and other cache choices were retained. This is a configure
repair, not a claim that its stale executable was rebuilt or tested. The separate
verification directory remains the tested build and is described in
[Margin spin step preferences](gacui-margin-spin-preferences.md).

## Final combined regression

On the final two-feature version, the complete bounded runs passed:

- `MarginSpin`: 22 named assertions, 23.133 seconds, normal exit.
- `GridFrame`: the complete existing CFR/VFR/frame-boundary, suppression,
  composition and preservation scene, 35.737 seconds, normal exit.
- Generic Preferences: all 13 groups, 101.053 seconds under the unchanged
  110-second worker bound. Its generic numeric practice panel remains active.
- Real main-entry persistence: 27 assertions, 39.267 seconds, two normal
  processes and its original fresh-process/CLI checks.
- Full C++ target: 2866 tests from 287 suites, 2843 passed, 23 skipped and
  zero failed. The production and matching trial-validation targets built.
- All three Grid-changed C++ sources completed clang-tidy with zero exit;
  existing included/unchanged findings and readability-brace findings remain,
  with no new owned modernize/performance/compiler findings.

The two feature specialties prove immediate same-process runtime consumption.
The separate main-entry suite proves its own listed persistence behaviors; it
is not represented as a Grid-color-specific cross-process pixel test. Native
captures, full state/config/request records, final ASS and versioned executable
hashes are retained in the acceptance manifest.
