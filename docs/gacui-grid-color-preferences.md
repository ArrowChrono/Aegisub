# GacUI Grid palette and CPS preferences

## Current implementation and scope

Interface → Colors → Subtitle Grid exposes all 13 existing
`Colour/Subtitle Grid` RGB options through the existing native swatch and picker.
The original readonly rows were introduced by `293d3617e`; `6ee51ef3c` connected
only Inframe. This continuation adds the missing native drawing consumers before
extending Preferences Apply. The earlier Inframe-only acceptance is retained
below as historical evidence, not evidence for this expanded implementation.
**All seven final-version E2E groups, the standalone native Grid scene and the
complete C++ rerun have passed.** Visual Tools remain excluded.

| Setting | Shared key suffix | Native consumer |
| --- | --- | --- |
| Standard foreground | `Standard` | Ordinary row text and header labels |
| Standard background | `Background/Background` | Ordinary row body and empty grid surface |
| Selection foreground | `Selection` | Selected non-colliding row text |
| Selection background | `Background/Selection` | Selected non-comment row body |
| Collision foreground | `Collision` | Text of a row overlapping the committed active row |
| In frame background | `Background/Inframe` | Existing alpha-64 displayed-frame overlay |
| Comment background | `Background/Comment` | Unselected comment row body |
| Selected comment background | `Background/Selected Comment` | Selected comment row body |
| Header background | `Header` | Native column-header fill |
| Left Column | `Left Column` | Line-number strip |
| Active Line Border | `Active Border` | Active-row outline |
| Lines | `Lines` | Other row outlines, cell separators and header lines |
| CPS Error | `CPS Error` | Shared CPS warning/error gradient in the CPS cell |

`GridColorKeys()` supplies one key list for Preferences and Gac option
subscriptions. There is no separate configuration store or alternate renderer.
The XML row/header templates and native virtual-list styles consume the shared
options; the native arranger, scrolling, splitters, row focus and selection
machinery remain in place. When no Options model exists, standalone probes keep
the original native themed headers and rows rather than receiving palette
defaults from a second store.

## Drawing precedence and CPS

The row background is selected-comment, selection, comment or ordinary according
to those row flags. The line-number strip has its own Left Column fill. Text
uses collision before selection before Standard; collision is computed from the
committed active dialogue, not pending timing edits. The active row uses Active
Border, while other outlines and separators use Lines.

Inframe retains the existing fixed alpha 64 and is suppressed for both selected
and comment rows. It is now blended over the configured ordinary background,
not over the former implicit dark native fill, and starts after the line-number
strip. Displayed-frame/START/last-END/CFR/VFR semantics are unchanged. The native
selection/focus/state template is still forwarded even though explicit palette
fills now determine the visible colors. The old dark-theme pixel oracle is
historical; the current default ordinary background is white.

The native column order is **Line, Layer, Start, End, Style, Actor, CPS, Text**.
The new CPS column is 65 logical pixels wide; existing column widths are retained.
Header labels use ellipsis so larger Grid fonts cannot inflate their minimum
widths and silently change configured columns.
CPS calculation, formatting and cell colors reuse the C++ presentation helpers
also consumed by the wx Grid: rendered-text counting, whitespace/punctuation
policy, display-duration projection and integer/one-decimal formatting do not
get a second Gac implementation. CPS is calculated from the complete source text
before the display projection clips long text to 4096 UTF-8 bytes. A
nonpositive/too-short duration or invalid CPS
produces an empty cell without error highlighting.

The existing shared warning/error thresholds determine the CPS gradient. Above
the warning threshold, CPS Error is blended into the resolved row background
(including an applicable Inframe tint), while the cell's resolved text color is
blended toward black by the same factor. At full strength, the cell has the error
fill and black text. This work adds the CPS drawing consumer and CPS Error
picker, not new threshold or decimal-format Preferences controls.

## Transaction and preservation boundary

All 13 swatches share the existing RGB picker with Alpha disabled. Picker Cancel
leaves the pending palette intact; Preferences Cancel discards unapplied choices.
Apply and OK write only changed shared keys. Confirmed Restore immediately resets
all 13 palette defaults through the existing Preferences reset/reopen flow;
Restore No preserves the pending palette.

Option subscriptions refresh the existing native header and realized row styles;
newly realized rows receive the same palette. Palette Apply does not reload the
subtitle document, reconstruct its rows, change selection or active row, commit
pending input, or rewrite script/history/source. Invalid metadata and timing
drafts, UTF-16 caret selection, custom column widths and the viewport belong to
the preserved owner state, not to the Preferences transaction.

## Reproduce the current continuation

Run from the repository root, preserving the existing RelWithDebInfo build
configuration, runtime dependencies, isolated profiles/desktops and original
bounded deadlines. Use the configured Visual Studio CMake executable when CMake
is not on PATH. These commands reproduce the behavior; the acceptance table
below identifies the actual final-run artifact directories:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo `
  --target gacui-preferences-http-smoke AegisubGac --parallel 4
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/grid-palette-special -Port 8943 -GridColor
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/grid-palette-frame -Port 8944 -GridFrame
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/grid-palette-generic -Port 8941
pwsh -NoProfile -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/AegisubGac.exe `
  -ArtifactsRoot build-gacui/artifacts/grid-palette-entry -Port 8942
```

## Final verification

The final `-GridColor` scene passed all 18 named cases covering default/chosen RGB,
picker and Preferences cancellation, all-slot Apply, exact unrelated-store
preservation, OK, Restore No/Yes, fresh row realization, CPS partial/full/invalid
cells, native final-composition pixels, unchanged owner state and final ASS.
Its supervisor verified 18 unique report-safe IDs, 18 assertions, normal exit,
and the unchanged 120-second process / 5-second request limits. Native captures
and paired states remain required; a configuration dump alone is not acceptance.

The generic Preferences inventory now expects the 13 editable swatches. Restore
checks their independent default literals and permits only those exact palette
keys, while the readonly color sentinel is moved to the still-unported Syntax
Normal option. The existing GridFrame scene passed with its frame-boundary and preservation
checks retained, using explicit palette/collision expectations rather than
sampling the old dark theme as its own oracle.

The specialty's real composition samples cover header, ordinary/selection/comment
fills, the left strip, active/horizontal row outlines, native vertical separators,
ordinary/selected/collision glyphs and CPS backgrounds/blackened glyphs. The
long-row case `GridColorCpsUsesCompleteLongRowBeforeProjectionTruncation` uses
exactly 5000 `x` characters over 200 seconds: the independent expected CPS is 25,
not the incorrect 20 from a 4096-byte projection. Bounded native scrolling
fully realizes that row, checks its CPS text and final-composition pixels, and
checks the restored palette again. Complete ASS events retain the 5000 characters.

The seven final3 E2E results below follow the header-ellipsis correction, the
fixture-only designated-initializer rebuild, and the bounded entry-scroll
synchronization fix. Artifact directories are relative to
`build-gacui/artifacts/`; each explicitly named accepted child contains
`result.json`, `supervisor.json`, request records and native evidence. The failed
first final3 entry attempt is retained separately and is not the accepted child.
Production binaries and shared C++ behavior did not change during the fixture
initializer cleanup, so the final2-native and full-C++ evidence below remain
applicable.

| Required evidence | Final-version result | Artifact directory/file |
| --- | --- | --- |
| Production / validation builds | Both RelWithDebInfo builds exit zero: `AegisubGac` trial OFF and validation trial ON | `grid-palette-final-production-build.log`, `grid-palette-final-validation-build.log` |
| Final Preferences fixture rebuild | RelWithDebInfo fixture rebuild exits zero after the designated-initializer-only correction | `grid-palette-fixture-designated-build.log` |
| Affected wx consumer build | `Aegisub` RelWithDebInfo target exits zero after sharing CPS colors | `grid-palette-wx-build.log` |
| GridColor native specialty | **18/18 passed**, 76.8649695 seconds, normal zero exit | `grid-palette-final3-gridcolor/gacui-preferences-http-ca8930475b4d4183a66440d4b16ab6d5` |
| GridFont | Complete scene passed, 24.2500802 seconds, normal zero exit | `grid-palette-final3-gridfont/gacui-preferences-http-338fcd9ba6bc42479fc4b3c090a0018c` |
| GridFrame | Complete scene passed, 37.9524782 seconds, normal zero exit | `grid-palette-final3-gridframe/gacui-preferences-http-54e73d6ccb7c42d0a084f50b21f18bec` |
| GridDisplay | Complete scene passed, 18.3871341 seconds, normal zero exit | `grid-palette-final3-griddisplay/gacui-preferences-http-f15eb1f0598a4cb7aee2c19a09a23513` |
| GridFocus | Complete scene passed, 39.3584898 seconds, normal zero exit | `grid-palette-final3-gridfocus/gacui-preferences-http-8296dc06165d4e3a93f81fcadde5201c` |
| Complete generic Preferences | **13/13 groups passed**, 91.8636885 seconds, normal zero exit | `grid-palette-final3-generic/gacui-preferences-http-a9accf3184324be6bbbd42aee3bc203a` |
| Real AegisubGac main-entry E2E | **31/31 assertions passed**, 56.375 seconds; both native processes exit zero | `grid-palette-final3-entry/gacui-entry-persistence-feab03e25e184747ab285033702d0280-profile Ω space` |
| Standalone native Grid | **20 PASS groups and `STATUS passed`**, 3.2753 seconds, normal zero exit under the unchanged 60-second deadline | `grid-palette-final2-native/gacui-grid-83f0e58ed731468baa8e58b746387a61` |
| Full C++ target | **2866 tests / 287 suites, 2843 passed, 23 skipped, zero failures**; final XML time 40.139 seconds, complete build-and-run target 50.6885213 seconds | Repository-relative `build-dir/tests-runtime/grid-palette-full-results.xml` |
| Changed-source clang-tidy | All **nine** changed C++ files exit zero; the complete base-to-HEAD changed-hunk audit reports no new owned modernize/performance findings (`owned-findings=[]`) after correcting the fixture aggregate initializer. Inherited/include warnings are not claimed absent | `grid-palette-analysis/final-results.json`, `grid-palette-analysis/owned-findings.json` |
| Consolidated artifact manifest and executable hashes | Integration output and reproducible generator; individual parsed result files above are the acceptance sources | `grid-palette-closure-manifest.json`, generated by `write-grid-palette-manifest.py` |

All six Preferences supervisors report no timeout, worker exit zero, the
unchanged 120-second process deadline and 5-second request deadline; generic
Preferences also stays within its existing 110-second worker bound. The entry
supervisor retains its separate 310-second process / 3-second request limits.
Its `failures` array contains **13 expected CLI-negative cases, each exit 2**;
these are successful negative-path assertions, not suite failures. Its two
normal native launches both exit zero.

The original final3 specialty `preferences-2.bmp` and real-entry
`grid-background-pending.png` / `grid-background-fresh-picker.png` were visually
reviewed inside the corresponding accepted children listed above. Review
confirmed the Standard-background swatch, fresh-process RGB 31/67/109, CPS 25
cell, row boundaries and preserved draft/selection. This complements rather than
replaces the independent numeric, glyph, pixel and complete-document assertions.

The GridColor artifact includes paired BMP/state evidence and independent
expected/actual pixel JSON, including the long-row case. The true-main-entry
31-assertion result is reported separately: it does not stand in for the
specialty's complete cell-pixel matrix, nor does same-process palette rendering
stand in for the entry suite's persistence and fresh-process checks.

### Diagnostics and corrections before final acceptance

Earlier attempts are diagnostic failures, not acceptance. Integration corrected
SDK `Ptr` compilation, fixture viewport/occlusion assumptions, a real native
column-width refresh omission and a CPS truncation defect found by independent
review. The long-row assertion specifically detects that truncation. The native
OK target and bounded scroll direction were also corrected so the scenario uses
the actual control and fully visible row rather than an occluded sample. No
process/request deadline or behavior assertion was relaxed to obtain the pass.

The full GridFont rerun then exposed a real header-layout regression: at the
larger font, label minimum sizes expanded the 65/60/65-pixel Line/Layer/CPS
columns to 68/84/72. Enabling header-label ellipsis preserves the configured
widths; the original strict column-width assertion was retained. Both hosts were
rebuilt and all seven E2E groups above reran after this correction. The earlier
77.9143438-second GridColor and 38.6501324-second GridFrame results belong to the
intermediate version and are not the final acceptance numbers.

A complete base-to-HEAD hunk audit then found one newly introduced modernization
finding in the fixture's `LabelGeometry` aggregate initializer. Replacing it with
a designated initializer changed neither production behavior nor assertions. The
fixture was rebuilt, all nine C++ sources completed clang-tidy with exit zero and
no new owned modernize/performance findings, and all seven E2E groups were rerun
as final3.

The first final3 entry attempt failed after the hotkey-pending phase. Its
`Entry-Field` helper, introduced in `6134f79ce73b`, issued asynchronous wheel
bursts and then used stale Controls geometry: request 92 clicked the former
Standard-background position at y=608 after the form had moved upward by 144
pixels, hitting Inframe instead. The strict persisted Standard RGB assertion
correctly rejected that result. The retained failed child is
`grid-palette-final3-entry/gacui-entry-persistence-ae81e9b98ccb4b39b6549dec7c236192-profile Ω space`.
The helper now waits for each wheel operation to complete and reads stable native
layout within the original five-second bound before clicking. No deadline or
assertion was weakened. The accepted `feab03e25e184747ab285033702d0280` child in
the table is the complete successful rerun, not a relabeling of that failure.

The historical runs below do not establish current-version acceptance; the
final runs above do. Diagnostic failures remain separate from accepted artifacts.
No timeout or behavior assertion was relaxed to obtain a pass.

## Historical Inframe-only closure (`6ee51ef3c`)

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

### Historical reproduce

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

### Historical verification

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

### Historical final combined regression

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
