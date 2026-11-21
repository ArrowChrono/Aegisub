# GacUI Grid palette and CPS preferences

## Current implementation and scope

Interface → Colors → Subtitle Grid exposes all 13 existing
`Colour/Subtitle Grid` RGB options through the existing native swatch and picker.
The original readonly rows were introduced by `293d3617e`; `6ee51ef3c` connected
only Inframe, and `4efd79565` added the complete palette and CPS drawing consumers.
The earlier dark-default revision gives the GacUI host dark Grid defaults, migrates
an untouched legacy palette once, and improves highlighted CPS text contrast locally in GacUI.
It does not add a theme switch. Visual Tools remain excluded.
The dark-default revision builds in RelWithDebInfo. Its four process-preferences
CTest groups pass, including all ten `--grid-colors` phases. The complete C++
target reports 2,867 passed and 22 skipped out of 2,889 tests. The Windows UIA
workflow passes with 41 operations. Changed C++ files have been checked with
clang-tidy; the two new modernize warnings were corrected. The runtime initializer
check uses `/Y-` because the separate tidy database has no generated MSVC PCH.

**The complete native palette workflow was not accepted in that run.** Actual native
captures verify the dark blank surface, row roles, custom Apply/Cancel/OK and CPS
contrast. GridColor and GridFrame then fail their existing viewport-preservation
gate after Restore: the grid page shrinks by 101 logical pixels. The unchanged
`Subtitle/Edit Box/Display Height = -1` reset notifies WorkspaceWindow and
`SetEditorPreferredHeight` overwrites the video-derived automatic allocation.
That reset/subscription/setter chain was introduced by `c3d95d80d`, outside this
palette revision; its assertions have not been weakened and its implementation
has not been changed here. CharacterCounter reaches 22 cases before a subsequent
Open-input state wait fails. Two earlier color-picker Controls requests also hit
the unchanged five-second timeout; their cause remains unknown. A later CDB
snapshot at a separate stale test-oracle failure showed an idle UI thread, not
the earlier timeout's cause.

Earlier evidence is retained under `build-gacui-preferences-validation/` in
`dark-grid-final-process.log`, `dark-grid-final/`, `dark-grid-GridFrame/`,
`dark-grid-CharacterCounter/` and `dark-grid-UiaWorkflow/`; earlier failures remain
in `dark-grid-baseline-native/`, `dark-grid-accepted/`, `dark-grid-verified/`,
`dark-grid-serial/` and `dark-grid-diagnostic/`. Full C++ output is
`build-dir/dark-grid-full-unit-build.log`. The accepted runs farther below are
historical evidence for their named earlier revisions, not a substitute for
those incomplete native gates. The current composition changes need their own
native verification. No Linux/macOS or alternate-DPI run was
performed for this Windows-host change.

| Setting | Shared key suffix | GacUI default RGB | Native consumer |
| --- | --- | --- | --- |
| Standard foreground | `Standard` | `241,241,241` | Ordinary row text and header labels |
| Standard background | `Background/Background` | `37,37,38` | Ordinary row body and empty grid surface |
| Selection foreground | `Selection` | `241,241,241` | Selected non-colliding row text |
| Selection background | `Background/Selection` | `37,79,120` | Selected non-comment row body |
| Collision foreground | `Collision` | `255,173,173` | Text of a row overlapping the committed active row |
| In frame background | `Background/Inframe` | `91,140,101` | Fixed alpha-64 displayed-frame composition |
| Comment background | `Background/Comment` | `50,50,62` | Unselected comment row body |
| Selected comment background | `Background/Selected Comment` | `69,64,95` | Selected comment row body |
| Header background | `Header` | `45,45,48` | Native column-header fill |
| Left Column | `Left Column` | `45,45,48` | First visible column strip |
| Active Line Border | `Active Border` | `105,183,240` | Active-row outline |
| Lines | `Lines` | `67,67,70` | Other row outlines, cell separators and header lines |
| CPS Error | `CPS Error` | `255,107,107` | Shared CPS warning/error gradient in the CPS cell |

`GridColorKeys()` supplies one key list for Preferences and Gac option
subscriptions. There is no separate configuration store or alternate renderer.
The XML row/header templates and native virtual-list styles consume the shared
options; the native arranger, scrolling, splitters, row focus and selection
machinery remain in place. When no Options model exists, standalone probes keep
the original native themed headers and rows rather than receiving palette
defaults from a second store.

## Defaults, migration and shared-profile ownership

The GacUI entry point supplies `GridColorDefaultsConfig()` through
`AppRuntimeInitOptions::config_defaults`. The runtime applies these host defaults
before loading the user's configuration, so saved colors take precedence and
the option model's Reset defaults are the dark values above. Other runtime
callers opt in explicitly; the built-in wx palette remains unchanged.

After loading the profile and before constructing the workspace,
`InitializeGridColorDefaults()` checks `App/GacUI Grid Colors Initialized`.
On its first run, it resets the palette only when **all 13 loaded colors exactly
match the complete old default palette**. If any color differs, the complete
loaded palette is preserved, including its otherwise-default slots. In either
case the initialization marker is set and persisted with the regular options.
A fresh profile already receives the dark host defaults. Once initialized, a
user may deliberately choose the old complete palette or a white background;
later launches do not migrate that choice again. Confirmed Preferences Restore
resets all 13 slots to the GacUI dark defaults.

This revision intentionally retains the existing shared `Colour/Subtitle Grid`
storage contract rather than introducing frontend-specific palette storage.
When GacUI and wx use the same user configuration, options persistence writes all
palette values. Consequently, a palette migrated,
restored or saved by GacUI is also loaded by wx on its next launch with that
profile. **Unchanged built-in wx defaults do not mean unchanged wx appearance
after sharing a GacUI-modified profile.** Isolated profiles avoid that interaction;
the current change does not silently create one.

## Drawing precedence and CPS

The row background is selected-comment, selection, comment or ordinary according
to those row flags. The first visible column has its own Left Column fill. Text
uses collision before selection before Standard; collision is computed from the
committed active dialogue, not pending timing edits. The active row uses Active
Border, while other outlines and separators use Lines.

Inframe retains the existing fixed alpha 64 and is suppressed for both selected
and comment rows. The C++ theme palette owns the opacity. Configured rows use it
to compute one background for both the XML row fill and CPS contrast. The native
fallback receives its tint with the same opacity already applied. The first
visible column retains its Left Column fill. Displayed-frame matching follows
the START and last-END frame boundaries for both CFR and VFR. The native
selection/focus/state template still receives the row state while palette
fills now determine the visible colors. Neither the original implicit native
dark fill nor the later white default is the current pixel oracle: the resolved
palette values and the existing alpha-64 rule determine the expected pixels.

The native column order follows the visible subset of **Line, Layer, Start, End,
CPS, Style, Actor, Effect, Left, Right, Vert, Text**. Header minimums and content
are measured using the actual grid font and render target.
CPS calculation, formatting and cell colors reuse the C++ presentation helpers
also consumed by the wx Grid: rendered-text counting, whitespace/punctuation
policy, display-duration projection and integer/one-decimal formatting do not
get a second Gac implementation. CPS is calculated from the complete source text
before the display projection clips long text to 4096 UTF-8 bytes. A
nonpositive/too-short duration or invalid CPS
produces an empty cell without error highlighting.

The existing shared warning/error thresholds determine the CPS gradient. Above
the warning threshold, CPS Error is blended into the resolved row background
(including an applicable Inframe tint). GacUI then chooses black or white text
with the greater contrast ratio against that final background, using linear-sRGB
relative luminance. This local adjustment applies only to highlighted CPS cells;
ordinary CPS text keeps the resolved row foreground. The shared presentation
helper and wx's existing text-blending behavior are unchanged. Thresholds,
counting and formatting are not changed by this defaults/contrast revision.

## Transaction and preservation boundary

All 13 swatches share the existing RGB picker with Alpha disabled. Picker Cancel
leaves the pending palette intact; Preferences Cancel discards unapplied choices.
Apply and OK write only changed shared keys. Confirmed Restore immediately resets
all 13 palette defaults through the existing Preferences reset/reopen flow;
Restore No preserves the pending palette.

Option subscriptions refresh the grid's snapshot of palette colors, Inframe
enablement and CPS thresholds. Existing and newly realized rows use that
snapshot when applying selection, row data and the current frame. Palette
changes also refresh the native headers. Palette Apply does not reload the
subtitle document, reconstruct its rows, change selection or active row, commit
pending input, or rewrite script/history/source. Invalid metadata and timing
drafts, UTF-16 caret selection, custom column widths and the viewport belong to
the preserved owner state, not to the Preferences transaction.

## Full-theme switching assessment

No light/dark or system-theme switch is added. The native entry still registers
only `DarkSkin`, and a Grid palette override is not an application theme.
Live switching would additionally need a defined invalidation/rebinding contract
for existing controls, custom drawing and cached theme-derived templates; for
example, the wrapping-label resource captures a label template from the current
theme at construction. Updating Grid option subscriptions alone does not cover
those owners or prove that already-open windows and dialogs change coherently.

If theme selection is added later, a restart-applied choice is the smaller first
scope: select the skin before constructing the UI, define its palette defaults,
and preserve user overrides. That work must first decide how theme defaults and
custom palettes are owned when GacUI and wx share a profile; this revision's
shared-store decision does not settle per-theme or per-frontend storage. Live
switching should follow only with explicit lifecycle and invalidation coverage.

## Reproduce the current revision

Run from the repository root, preserving the existing RelWithDebInfo build
configuration, runtime dependencies, isolated profiles/desktops and original
bounded deadlines. Use the configured Visual Studio CMake executable when CMake
is not on PATH. These commands exercise the current behavior; the historical
acceptance table below does not report their results for this revision:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo `
  --target gacui-preferences-http-smoke gacui-preferences-options-e2e AegisubGac --parallel 4
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo `
  -R '^gacui_preferences_grid_colors_process_e2e$' --output-on-failure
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

The process scenario covers fresh defaults, complete legacy migration, restart,
preserved custom palettes, deliberate legacy selection after initialization and
Restore. Native GridColor captures remain necessary for final drawing and CPS
contrast; persistence-only assertions do not establish visual acceptance.

## Historical full-palette verification (`4efd79565`)

This section records the earlier full-palette implementation,
which still used the shared white default and shared black-blended CPS text.
Its builds, timings, counts and artifacts are retained for traceability, not as
proof that the current dark-default/migration/contrast revision has passed.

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
initializer cleanup, so the final2-native and full-C++ evidence below remained
applicable to that historical acceptance.

| Required evidence | Historical final-version result | Artifact directory/file |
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

The runs above establish acceptance only for the earlier full-palette revision;
the Inframe-only runs below belong to an older scope still. Neither establishes
acceptance for the current dark-default/migration/contrast revision. Diagnostic
failures remain separate from accepted artifacts. No timeout or behavior
assertion was relaxed to obtain those historical passes.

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
