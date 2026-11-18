# GacUI audio seconds preferences

Preferences exposes the existing whole-second audio body markers through
`Audio/Display/Draw/Seconds` (`previewValue041`) and
`Colour/Audio Display/Seconds Line` (`previewValue123`). Both the Direct2D
fallback and the Skia audio surface consume the options. The color remains
editable when drawing is disabled and does not depend on the Skia capability.

## Rendering behavior

Seconds are absolute whole-second boundaries in the half-open visible interval
`[start, end)`, not the ruler's adaptive tick positions. A non-integral viewport
start does not move them to viewport-relative seconds. Projection uses the
actual horizontal device-pixel width, collapses coincident columns, and bounds
work and storage by that width even for dense input.

Each second is a one-device-pixel dotted vertical line confined to the audio
body. Its RGB is independent of waveform, spectrum, timing-boundary, keyframe,
cursor and karaoke colors. Existing timing, keyframe and cursor markers retain
priority at coincident columns. The Direct2D fallback reuses its current paint
pass and stroke style; Skia reuses its existing dotted marker representation.
Neither path introduces another renderer or changes timing, seek or playback
authority.

Apply redraws the current consumer without closing Preferences. OK applies and
closes. Cancel discards unapplied toggle and color edits. Confirmed Restore
writes defaults immediately, so a subsequent Cancel retains those defaults.
The native RGB picker preserves the stored alpha field while the audio marker
uses opaque RGB, matching the existing marker-color convention.

## Gac final composition

The Gac-internal OpenGL-to-Direct2D composition surface, shared by its audio and
video views, computes each physical edge with the original multiplication and
division order, `static_cast<int>(edge * dpi / 96.0)`. Effective right/bottom
edges retain a minimum one-pixel extent. The same integer edges determine both
the off-screen allocation and the DIP destination/vertical-flip center; this
removes the second fractional rescale. Source bitmaps remain at 96 DPI and use
LINEAR interpolation. Existing parent transforms, composition clips, lifetime
and audio timeline mapping are unchanged; no wx/exp shared implementation is
modified.

The native parent-window BMP assertions measure fully covered body texels and
adjacent columns at the actual Windows display scale. Fractional composition
clip-edge coverage is recorded separately, not treated as an exact-color body
oracle. Audio/video smoke targets also render independent same-device Direct2D
targets at specified synthetic DPI (including 120/144, audio 143.9 arithmetic
order and video 48-DPI minimum-span cases). Those synthetic targets are not
claims of actual Windows desktops at those display settings. Source-frame RGBA
and final parent-target pixels are retained separately; a video provider's zero
raw alpha does not replace the required opaque parent alpha.
## Reproduce native acceptance

Use a configured Windows C++20 RelWithDebInfo Gac build with Skia audio and
automation trial enabled. From the repository root:

```powershell
cmake --build build-gac-seconds --config RelWithDebInfo `
  --target AegisubGac gacui-preferences-http-smoke `
    gacui-skia-audio-window-smoke gacui-waveform-smoke `
    gacui-skia-audio-smoke gacui-video-smoke --parallel 3 -- /nr:false
ctest --test-dir build-gac-seconds -C RelWithDebInfo `
  -R '^gacui_audio_seconds_(native|skia)_preferences_http_smoke$' `
  --output-on-failure --no-tests=error
```

The registered tests use ports 8965 and 8966. They share the same compiled
fixture; the native variant explicitly selects the real Direct2D consumer.
On a shared host, acquire both `Local\AegisubGacPreferencesBuild` and
`Local\AegisubGacPreferencesNativeE2E` atomically with host-MTA `WaitAll`
before either compilation or native UI execution. Use a finite 1200-second
acquisition deadline and release both in `finally`; never hold one while
waiting for the other or use an isolated sandbox mutex namespace. The worker,
supervisor and CTest deadlines are 190, 200 and 210 seconds respectively.
Cold startup waits for the owned fixture's first state, Automation initialization
and command readiness within the worker deadline. Interaction state waits and
HTTP requests have a five-second limit. `preferences-startup.jsonl` records
launch and readiness milestones for each renderer. `desktop-isolation.tsv`
records the earlier private desktop check.

The scenario generates sixty seconds of real stereo integer PCM at 48 kHz,
loads three representative ASS events and keyframes, and retains multiselection,
Unicode draft fields, invalid numeric text, body selection, provider/player
identities, history and viewport observations. Playing transactions require
forward sample progress on the same playback identity without a new start.
Picker preparation persists its actual recent-color state before the strict
two-option transaction comparison; no Tool option is silently excluded.

Before every viewport-fixture click, fresh state and native Controls observations
verify all four buttons' real availability, client containment, pairwise
separation, and separation from every visible same-layer fixture command.
The clicked rectangle and caption must uniquely match the actual native Button.
`AudioSecondsFixtureGeometry*.json` retains those observations and the verified
click target.

The scenario defines these independently named behavior cases:

| Requirement | Evidence |
| --- | --- |
| Dense projection and half-open geometry | `AudioSecondsDenseProjectionAndHalfOpenGeometry` |
| Absolute seconds with a non-integral viewport start | `AudioSecondsDefaultWholeSecondBodyDotsAtOffset` |
| Cancel retains drawing and persistent bytes | `AudioSecondsCancelKeepsNativeDotsAndPersistentBytes` |
| Disable only seconds | `AudioSecondsApplyOffRemovesOnlyBodySeconds` |
| Enable and apply literal custom RGB | `AudioSecondsApplyOnUsesCustomRgbNativeDots` |
| Cancel the actual native RGB picker | `AudioSecondsPickerCancelLeavesNoPendingRgb` |
| OK commits the independent color | `AudioSecondsOkCommitsIndependentRgbToNativeDraw` |
| Restore No retains the pending toggle and color | `AudioSecondsRestoreNoKeepsPendingToggleAndRgb` |
| Restore Yes persists defaults through later Cancel | `AudioSecondsRestoreYesThenCancelRetainsNativeDefaults` |
| Included start, excluded end and timing-marker priority | `AudioSecondsEndpointsKeepTimingBoundaryPriority` |
| Short and boundary-free viewports | `AudioSecondsShortAndBoundaryFreeViewports` |
| Zoom remains independent of adaptive ruler ticks | `AudioSecondsZoomUsesAbsoluteWholeSecondsNotRulerTicks` |
| Playing Apply preserves state and identities | `AudioSecondsPlayingToggleAndRgbApplyPreservePositionAndIdentities` |
| Resize retains device-pixel dotted strokes | `AudioSecondsResizeKeepsOneDevicePixelDottedBody` |

Captured parent-window BMPs are measured independently of the renderer's marker
list: exact RGB columns, repeated painted and gap runs, no adjacent second-color
columns, no second-color leakage into the ruler, and retained solid timing
boundaries at collisions. Each capture has a matching state JSON and pixel
measurement JSON, in addition to the raw HTTP requests and responses.

The existing native viewport clamp does not permit multiple whole seconds per
physical pixel at ordinary Windows display scales. Dense projection therefore
has separately labeled shared-helper coverage, not a claim of native dense
raster acceptance. The clamp is unchanged.

## Validation status

The recorded runs use base `158cc67964b9b5bb728c924f55a3fb961b62f854` and
the existing Windows C++20 RelWithDebInfo cache: Gac and wx hosts, automation
trial, tests and Gac Skia audio enabled; the separate
`WITH_SKIA_AUDIO_DISPLAY` capability remains disabled. Artifacts are retained
**uncompressed outside the worktree**. Paths below are relative to that external
artifact root; concrete host paths and executable fingerprints belong only in
the ignored external handoff manifests.

Integration acceptance must bind the actual integrated executable. An execution
setup error later relinked the local production and HTTP executables without
changing production source. Consequently the earlier seconds, generic and
entry runs below remain valid for their recorded executable identities, not
certification of a later local or integrated binary. They are not silently
reclassified as current-binary passes.

| Run | Actual result | Retained evidence |
| --- | --- | --- |
| Direct2D seconds | 14 unique cases / 14 assertions, normal exit, 12 parent BMPs, 45.84 seconds | `n/gacui-preferences-http-9e53183b3171499eb8218a65d3c3630a/result.json` |
| Skia seconds | 14 unique cases / 14 assertions, normal exit, 12 parent BMPs, 46.40 seconds | `s/gacui-preferences-http-e3c5bee7eeda4c49b107894036da41fc/result.json` |
| Generic Preferences | 13 assertions, normal exit, 85.44 seconds | `g/gacui-preferences-http-b2572c64cc2e48369b6f3bb9cb759b9c/result.json` |
| Actual application entry persistence | 31 assertions, normal exit, 52.112 seconds | `e/gacui-entry-persistence-939d31873e5249b1b55563570f563013-profile Ω space/result.json` |
| Complete canonical `test-aegisub` | 2728 total / 2695 passed / 33 skipped / zero failures; command exit zero | `unit-20261016-142819.result.json` and original stdout |
| Related direct consumers before final Window-fixture corrections | Skia audio, waveform seven cases, video default and compatibility eleven cases each pass; Window target fails | `related-20261016-143811.junit.xml` |
| Final corrected Window fixture | All seven original cases and strict report pass; command exit zero, no timeout, 5.97 seconds | `skia-window-20261016-151748.result.json` and JUnit |

### Actual parent-window raster evidence

Both seconds scenarios use the actual 120-DPI (125%) Windows desktop. The raw
BMPs were inspected in addition to the strict pixel measurements.
`final-parent-raster-evidence.json` records reproducible samples:

| Parent capture | Column / first painted row | Exact RGB | Adjacent RGB | Painted / gap rows |
| --- | --- | --- | --- | --- |
| Direct2D offset | 151 / 163 | 0,100,255 | 15,20,25 and 19,23,29 | 32 / 32 |
| Direct2D resize | 102 / 163 | 17,91,203 | 17,22,28 on both sides | 32 / 32 |
| Skia offset | 624 / 164 | 0,100,255 | 12,37,12 on both sides | 25 / 39 |
| Skia resize | 279 / 164 | 17,91,203 | 0,0,0 on both sides | 25 / 39 |

Skia image edges are `[12,131,1593,327]` before resize and
`[12,131,1793,327]` after resize. The original composition clips remain
`[12.5,131.25,1593.75,327.5]` and `[12.5,131.25,1793.75,327.5]`.
The ruler contains zero exact seconds-color pixels. Clip-edge samples remain
explicit observations with unknown color verdict, not exact-color passes or
substitutes for the fully covered body assertions. Native and Skia retain their
existing distinct origin-rounding contracts; audio timeline mapping is not
changed to align them.

### Direct-consumer fixture corrections

The waveform fixture opens an existing absolute WAV path that agrees with its
independent ASS-relative project reference. Autoload behavior, the strict
unexpected-interaction sink and the complete ownership/thread/error assertion
remain enabled. Video requests a real parent render after its synthetic target,
verifies both parent and GL render counts advance, then keeps the original
decoded-frame checks. Popup and playback diagnostics use independent sidecars;
the strict PASS/STATUS report contract is unchanged.

Before the Window fixture's first native Audio click, the existing ten-second
`Until` waits for `IsAutomationInitialized() && !editor.CommandsBlocked()`.
This lets the normal startup modal work finish before queuing the single click;
it does not disable autoload, add a retry or change the outer deadline.

The playback fixture now controls `Audio/Lock Scroll on Cursor`, the actual
consumer's playback-follow option, rather than changing the independent
active-line `Audio/Auto/Scroll` option. An instrumented pre-fix run preserved
all five original predicates and measured exactly one false predicate:
`viewport_end_ms > 750`. Cursor/current time was 750 ms, playback/source
identities remained 2/1, span remained 300 ms, but the viewport stayed 0..300
with cursor lock disabled. Only after that exact diagnostic condition was
confirmed were the two fixture option assignments corrected. The post-fix run
measures 465..765 with the same cursor, span and identities, and all predicates
true; the original disabled-follow phase also passes. See
`scroll-stage1-gate.json` and the retained `panel-playback-scroll.json` sidecars.
No production behavior or expected-value tolerance changed.

The final Window target passes all original cases:

- `SkiaAudioWindowDefaultPcmWaveformReachesParentD2D`
- `SkiaAudioWindowNativeModeSwitchRendersSpectrumAndReusesSource`
- `SkiaAudioWindowReplacementFailureCancelAndCloseRevokeGpuIdentity`
- `SkiaAudioWindowResizeAndFractionalDpiUsePhysicalViewport`
- `SkiaAudioWindowOwnedInputStagesDraftAndPreservesSharedHistory`
- `SkiaAudioWindowPlaybackMovesCursorWithoutRestartingAnalysis`
- `SkiaAudioWindowContentFailureIsVisibleAndExplicitRequestRecovers`

### Analysis and retained history

The nine original target-specific FileAPI translation units complete
clang-tidy with exit zero. Two own-source raw-literal diagnostics were corrected
without changing JSON values; the affected three-unit rerun passes. The final
Window translation unit also passes after the startup and playback fixture
corrections: exit zero in 52.72 seconds, zero own-source modernize/performance
diagnostics. Its 69 dependency/header diagnostics remain in the log. See
`tidy/database-source.json`, `tidy/cleanup` and `tidy/scroll-fix`; no cloned
generic host flags or warning suppressions were used.

The earlier worktree artifacts are under external `history`; subsequent
startup/playback runs are under `history-startup-scroll`. Move manifests retain
counts, byte totals and selected result fingerprints. Historical internal
absolute paths remain untouched in those ignored raw artifacts; use each
manifest's prefix mapping to locate them. The initial wrong-executable entry
attempt, accidental build-instead-of-test execution, earlier native failures,
and old unapplied composition proposal remain comparison evidence only. They
do not replace final integrated-binary acceptance or change the preserved
LINEAR design.
