# GacUI Video fast-jump navigation and Preferences

Video now provides native **Fast jump backwards** and **Fast jump forward** menu
items. They register the existing `video/frame/prev/large` and
`video/frame/next/large` command names, so the bundled Alt+Left / Alt+Right bindings
in Subtitle Grid and Video contexts reach the same GacUI dispatcher.

## Shared runtime chain

The original workspace media command registration (`bd8fb264c`) provided ordinary
frame navigation but not large jumps. The readonly Preferences migration
(`293d3617e`) consequently had no reachable GacUI fast-jump consumer. This closure
adds the missing entry, then connects Video → Fast jump step in frames to the
existing `Video/Slider/Fast Jump Step` option.

Both directions read the live shared option for every action. They restrict the
nonnegative step to the distance from the current requested frame to the relevant
source endpoint **before** calling `video_navigation_ops::ComputeRelativeFrameJump`.
This retains source-boundary semantics without signed addition overflow for
`INT_MAX`. The target goes through the existing `VideoWindow::Seek` callback and
`PlaybackController::Seek`, not a second decode or playback path.

A zero step or a target already at the endpoint does not issue another Seek.
Unloaded/opening/unready video and existing modal/busy blockers use the established
command gating. Large jumps remain available during playback; the existing
controller reanchors an in-range target and retains its range-end behavior.
Large jumps do not request single-frame audio audition. Ordinary one-frame
navigation keeps its existing one-frame displacement and optional audition.

The native NumericSpinner preserves the wx preference range **0..2147483647**,
unit increment and bundled default **10**. Invalid, negative, fractional,
out-of-range and overflowing text disables Apply and OK without silently clamping
or rewriting the invalid input. Apply and OK update the shared option immediately;
Cancel discards the form draft, while confirmed Restore persists the default.

## Runtime acceptance design

The dedicated `-FastJump` workflow drives actual Video/Audio menus, the native
Dummy Video and Jump To dialogs, Video/Grid shortcuts and the native Preferences
spinner. It uses a 317×239, 73-frame source at 29.97 fps for navigation, then a
1 fps source for coordinated playback. The subtitle owner has four nontrivial
ASS rows with comments, overrides, drawing blocks, mixed Unicode and explicit
line breaks, plus pending metadata, invalid margin/layer input and body selection.
Complete owner snapshots and an independent full event oracle remain required.
The first Apply, both menu directions and Video-focus hotkeys preserve the complete
pending owner. Before testing Grid-focus hotkeys, an explicit Discard action is
separately checked to retire only the pending metadata/timing; committed content,
caret and history remain unchanged. Clicking a Grid row follows the existing
selection/draft-retirement contract, so the Grid route is then tested against its
complete clean-owner baseline rather than falsely attributing that click effect
to fast-jump navigation. Subsequent preference and navigation operations retain
strict complete-owner comparisons, including script info and project references.


Media setup legitimately changes Dummy Video memory options. The existing fixture
configuration fence flushes those changes **before** the Apply comparison baseline;
the subsequent Apply must still change exactly one config key. No Dummy options
are excluded from the comparison. The first-frame baseline is established through
the actual Jump To dialog, rather than assuming ordinary video-open starts at zero.

Playing navigation is observed synchronously around the real native shortcut
manager: a fixture-only forwarding observer calls the original manager exactly
once and records its before/after frame, phase and handled result. It neither
executes an extra command nor changes the command target. This avoids comparing
two asynchronously sampled playback positions. The original manager is restored
before workspace teardown. The isolated silent audio sink still uses the real
AudioSession/provider/startup chain, allowing exact audition-ID/range assertions
without relying on an installed audio device.

## Reproduce

Run from the repository root, retaining each build directory’s configuration:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo `
  --target gacui-preferences-http-smoke AegisubGac gacui-media-commands-smoke --parallel 4
pwsh -NoLogo -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/fast-jump-special -Port 8945 -FastJump
pwsh -NoLogo -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/fast-jump-generic -Port 8941
pwsh -NoLogo -NoProfile -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/AegisubGac.exe `
  -ArtifactsRoot build-gacui/artifacts/fast-jump-entry -Port 8942
pwsh -NoLogo -NoProfile -File tests/smoke/run-gacui-runtime-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-media-commands-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/fast-jump-media -Suite media-commands -TimeoutSeconds 120
```

The dedicated and generic Preferences workers retain 110 seconds, supervisors
120 seconds and requests five seconds. Runs use an isolated profile and inactive
desktop, with no global input or real clipboard. Native F10 final-composition BMPs
are paired with complete named JSON states; final ASS and before/after config
artifacts remain reproducible in the build artifacts directory. No Visual Tools
work is included.


## Diagnostic boundaries

Retained diagnostic runs identified test setup/oracle issues: the compact seed
profile lacked a Video object and bundled large-jump bindings; an unloaded video
surface was not realized; the standalone ordinary Next button is hidden in the workspace, so its default Right shortcut is used; ordinary video-open follows the active subtitle rather
than guaranteeing frame zero; Dummy memory options required a setup Flush fence;
Grid clicking retires drafts under the existing selection contract; and owner
F10 initially reached both legacy Gac and native capture handlers. The final scene
uses realized targets, literal bundled hotkeys (also checked after Restore), an
actual Jump To zero baseline, a pre-comparison fence, explicit draft retirement
and exactly one native capture path. No timeout increase, assertion exclusion for
Dummy options, deleted case or replacement business-navigation implementation is
used to make those attempts pass.

The generic rerun also exposed an accidentally duplicated default assertion
outside its disk-reading helper; the helper’s literal default check remains in
place. The existing media smoke’s complete menu-order oracle now explicitly
includes both new entries; no old item, ordering check or required PASS record
was removed.

Playing-direction cases close audio first and exercise the video-clock path;
loaded-audio absence of large-jump audition and the ordinary one-frame audition
range are verified separately. Fixed-range-end playback logic is reused from the
existing controller, not claimed as newly exhaustive coverage. The scene checks
history availability/invariants rather than replaying the full Undo stack, and
never uses the user’s actual default profile.


## Accepted final-version verification

| Target/run | Actual result | Recorded duration | Original bound |
| --- | --- | --- | --- |
| `-FastJump` native workflow | 23 unique cases/assertions, normal exit | 33.855 s worker | 110 s worker / 120 s supervisor / 5 s requests |
| Complete generic Preferences | 13 behavior groups, normal exit | 87.680 s worker | 110 s worker / 120 s supervisor / 5 s requests |
| Real `AegisubGac` entry persistence | 27 assertions, two normal launches | 32.705 s worker | 310 s supervisor / 3 s requests |
| Existing native media-commands smoke | all 15 ordered PASS records and `STATUS passed`, zero exit | 17.790 s supervisor | 120 s process supervisor |
| Complete `test-aegisub` | 2866 tests / 287 suites: 2843 passed, 23 skipped, 0 failed | 37.089 s tests | existing target |

All accepted supervisors reported zero worker exit and no timeout. The HTTP runs
reported inactive isolated desktops, no global input and no real clipboard. The
native media supervisor reports an isolated desktop and no global input; its
clipboard field is absent, while the fixture itself requires the process-local
fake clipboard service. No timeout or assertion was relaxed.

The production `AegisubGac` target built successfully in `RelWithDebInfo` with
trial disabled. The separate validation build retains that configuration with
the HTTP trial enabled. All six modified C++ sources completed clang-tidy against
the independent compile database with no owned modernize/performance findings;
other existing dependency/readability/analyzer diagnostics remain in the logs.

Final case JSON, three native BMP captures, exact Apply config diff, complete
Restore before/after configs, final ASS, binary/source hashes and the accepted
run paths are indexed by
`build-gacui/artifacts/fast-jump-preferences-closure-manifest.json`. Diagnostic
attempts remain separate from the accepted roots. Main-agent visual review
confirmed the real Video preference spinner/footer and video workspace captures;
paired JSON proves exact frame/phase and document invariants rather than relying
on a uniform Dummy frame’s pixels to identify its index.
