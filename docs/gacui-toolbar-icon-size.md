# Gac video toolbar icon-size consumer closure

## Scope and ownership

The `App/Toolbar Icon Size` preference now reaches the mounted Gac video,
Visual Tools, Geometry Linking, Motion Track, Vector and Measure icons, not
only the main editor toolbar. The mounted inventories are 5/12/1/1/9/9
(37 icons). `Show Toolbar` retains its existing main-toolbar-only semantics.

The shared bitmap application keeps the requested logical icon extent and
four logical pixels of inset on each side. Size zero hides the image while
retaining an 8-by-8 button. Resource selection still uses the existing native
bitmap pack and system-DPI policy. Dynamic Move/Pos resource replacement uses
the same registered consumer rather than resetting to 16.

VideoWindow borrows controls/images from its mounted panel, owns the option
connection and resource descriptors, and disconnects before teardown. Existing
tool ordering, grouping and bottom-aligned Move/Normalize placement remain.

## Root cause and introducing history

This was a progressively missing Gac integration consumer, not a regression
from an earlier working video-toolbar setting:

- `b33181baf7f7148d0b5be901ea8e1d665e7c1a0d` introduced video transport icons at fixed 16.
- `aa171e4960c76ed9efbe9ef6d5df30aa77024419` added the main toolbar preference consumer without a video consumer.
- `14b89af851cdfb6872eeafecb19794c6c7c947cd`, `94bd7babd9c5795dee03498dcc1df49f0b75cea8`, `f094a1aa1cad17a43202988bbb29f34434824a73` and `dd5435c33375c7afe8d56feb802df0c46c23fab6` extended the fixed-size pattern to later tool groups.

Real live-32 validation also exposed a layout ownership defect. Individual
icons were correctly 32-by-32, but Move/Pos escaped the actual tool-column
ancestor allocation. `WorkspaceLayout::ClampSizes()` consumed only constant
video minima while `GetRequestedVideoPaneSize()` already consumed the full
content minimum. The fix unifies those consumers and observes content minimum
changes; it does not change tool placement or enlarge the test fixture to
make the failure disappear. Vertical separator width minima no longer stretch
small requested buttons.

The constant-only clamp originated in `e15066a5f6f` (resizable panes).
`27e545f684e` added complete-content sizing to the explicit video-size path
without updating the splitter clamp; `9d5ab8622c1` retained that split while
adding secondary-subtitle height. This is a Gac layout integration defect.

## Executed video-toolbar evidence

Base: `dd5435c33375c7afe8d56feb802df0c46c23fab6`, with uncommitted task patch.
Patch and binary identities are retained under `artifacts/toolbar-icon-size/`.
The shipping target is `AegisubGac`; the GUI fixture target is
`gacui-preferences-http-smoke`. Both use RelWithDebInfo; the fixture enables
Gac AutomationService and runs on an inactive private desktop.

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo --target gacui-preferences-http-smoke --parallel 4
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-preferences-http-smoke.exe -ArtifactsRoot artifacts/toolbar-icon-size/final-video-run -VideoToolbar
```

`final-video-run`: **28/28 cases, 28 assertions, normal exit, exit 0**.
`green-run-6` independently passed the same 28 cases before the counterfactual.
Actual environment: Windows x64, en_US, system DPI 120 (125%).

| Requested logical icon | Actual logical button | Actual image | Native bitmap resource |
|---|---|---|---|
| 0 | 8 x 8 | hidden | 16 x 16 |
| 13 | 21 x 21 | 13 x 13 | 16 x 16 |
| 16 | 24 x 24 | 16 x 16 | 24 x 24 |
| 20 | 28 x 28 | 20 x 20 | 32 x 32 |
| 32 | 40 x 40 | 32 x 32 | 48 x 48 |

Assertions independently decode named bitmap resources and compare actual
native pixels; they also check exact logical extents, visible ancestor
containment and each button's actual native video host/client. No geometry
tolerance is used. Fractional-DPI device extents may round differently by
position without changing logical sizes.

The sequence covers initial 16; live 13/20/32/0/16; Vector and both actual
Measure modes after each change; Scale Normalize; dynamic Move/Pos; detached
32, live detached 20/32 and redocking; then normal shutdown and fresh-process
reload with the same profile at 32. Hidden mounted resources are checked but
not claimed to be simultaneously visible. Fixture actions select some tools;
this is not an exhaustive real-input routing test for every tool button.

### Test-value evidence

A buildable targeted counterfactual removes only VideoWindow's icon-size
option subscription while keeping candidate initialization/layout and the
same assertions. Its patch SHA-256 is
`0867d2b3a370c791eaceca3d9c4fa74f01665044a06c1204894c538817205cd9`.

| Contract | Counterfactual result | Restored result |
|---|---|---|
| Live preference reaches mounted video consumers | Initial-16 passed; first live-13 failed the independent native-resource oracle, exit 1 | Full 28/28 passed, exit 0 |

Evidence: `targeted-counterfactual.patch`, `counterfactual-run`,
`counterfactual-build.log`, `final-harness-build.log`, `final-video-run`.
The restored source was rewritten and actually recompiled before the final
run; an earlier stale-binary run is explicitly excluded below.

### Retained failed and invalid attempts

- `red-run`: fixture Load/action overlap, setup failure; not behavioral red.
- `red-run-2`: baseline initial-16 button height was 26 rather than 24; real geometry red, not an isolated live-consumer proof.
- `green-run`: copied-source timestamp left stale baseline objects; invalid candidate evidence.
- `green-harness-build-2.log`: candidate composition-owner cast failed compilation; fixed with a checked bounds-composition cast.
- `green-run-3`: three cases passed, then a test incorrectly demanded all nine Measure icons simultaneously; corrected to actual Segment/Perspective masks.
- `green-run-4`: three cases passed, then fixture JSON target placement produced invalid JSON; repaired in the target-owning object.
- `green-run-5`: nine cases passed, then real live-32 ancestor clipping; fixed at WorkspaceLayout's complete-minimum consumer.
- `final-main-run`: the old toolbar suite reached 14 cases, then its resize check treated adaptive text-column width as immutable; recorded separately below.

No failure was discarded, no production geometry assertion was loosened, and
no global timeout was increased to hide the clipping defect.

## Build and analysis

- Final shipping build: `AegisubGac`, exit 0 (`final-shipping-build.log`).
- Full C++ target: `test-aegisub`, 3044 tests / 294 suites; 3032 passed,
  12 skipped, 0 failed, exit 0 (`final-full-cpp-build.log`). Skips are eleven
  unsupported Skia drawing cases and one Unix suffix case.
- clang-tidy ran for changed C++ files and the fixture. No new
  modernize-/performance- warning was found in changed code. Existing vendor,
  header and readability warnings remain; this is not a zero-warning claim.
- Workspace tidy initially consumed stale generated XML classes. A standalone
  Ninja generation attempt lacked the MSVC standard-library environment; the
  existing CMake codegen workflow was rerun with the current built generator,
  then workspace clang-tidy completed with exit 0. Logs remain in the same
  evidence directory.

## Boundaries

This closes the tested Windows video-toolbar size consumer and the recorded
constrained-space cases, not all toolbar or renderer behavior on all platforms.
The final matrix includes docked/detached 48/64 Vector, Measure Segment and
Measure Perspective, plus docked narrow-client resize and restore. Other actual
DPI environments, per-monitor DPI migration, extreme integer sizes and mode or
window-size combinations beyond this matrix remain unverified. `Show Toolbar`
continues to control only the main editor toolbar. Skia visual tools remain out
of scope.

Motion host playback/clock composition, Motion-specific fresh-process settings
and representative nontranslation serialization precision have separate passing
evidence in [Motion acceptance](gacui-motion-acceptance.md); Preferences reload
alone does not prove Motion settings reload. Motion analysis and Apply do not
consume audio. Complete ASS semantics, font/raster precision and allocation-failure
injection remain unverified. Measure wx Best Fit Draw/Combined performance remains
explicitly deferred, root cause unknown; these results do not close that exception.

## Main-toolbar regression and test-only repairs

The final existing main-toolbar suite passed **26/26 cases, 26 assertions**,
including its consumer-focus supplement and normal same-profile restarts:
`final-main-run-4/gacui-preferences-http-160a3e0162fb4eb7a6d4063e46968970`.
The worker exited 0 with normal_exit=true; actual system DPI was 120.

Three stale test boundaries were corrected without changing product reset,
column-layout behavior or the general owner-invariance assertion:

- The original toolbar oracle (`aa171e4960`) treated every grid column as
  immutable during deliberate window resizing. `3044645c3a` later made the
  last text column adaptive. The resize-only oracle now requires the first
  seven columns unchanged and the last column to change by exactly the actual
  viewport-width delta; restoring width requires the complete original owner.
- `final-main-run-2` reached 24/26, then rejected the legal editor-palette
  reset. `678a749aa8` already supplied the explicit `-EditorPalette` reset
  scope; three old toolbar reset comparisons now opt into that same scope.
  The Normal sentinel changed from RGB 17/34/51 to default 220/220/220, while
  toolbar form and disk values were already correct.
- `final-main-run-3` reached 15/26, exposing an early wide-resize observation:
  viewport width was restored before a fresh grid-column publication. The
  existing bounded wait now requires a newer publication, exact baseline
  viewport width and all eight baseline columns. No timeout was enlarged.

The final run observed narrow viewport/text widths 1052/622 and restored
1312/882 with publications 5/6. Both reset answers and the post-reset fresh
process passed. All four main-suite runs and the earlier video attempts are
retained; failures are not erased by the final green result.


## Large-size follow-up (2026-11-12)

The expanded native scenario contains 44 cases, retaining the original 28 and
adding docked/detached 48/64 logical-size Vector and both Measure-mode
combinations. The first run failed at
`VideoToolbarLive48AllSixResources` after 21 completed passing cases; 22 later
cases were not reached. This is not a 44-case pass or a detached/64 acceptance.
The build target, PowerShell parser and whitespace checks succeeded; the actual
native runner exited 1.

At actual system DPI 120, five docked video buttons occupied native y=1293..1363
while their own native client ended at y=1244. Four successive snapshots already
reported the requested size 48, including the final closed Preferences state.
The failure is retained, not retried until containment succeeds or classified as
an old-size readiness delay. Evidence is under
`artifacts/toolbar-boundaries/large-detached-run-1`; the compact summary and
source/binary binding are `large-detached-summary.json`, `tested-identities.json`,
`tested-tracked.patch` and `tested-video-toolbar-scenario.ps1` in the parent.

The pre-fix content-minimum subscription only updated split allocations through
`WorkspaceLayout::ClampSizes()`. When that minimum exceeds available height,
the row grew outside the native host; toolbar minimum changes did not trigger
`WorkspaceWindow::RefreshVideoSize()`, whose existing notification is a viewport
size request. Host sizing also caps the outer window to the monitor work area,
so merely requesting a larger native client does not establish that all content
will fit. The shared scroll owner now resolves constrained-space behavior without
propagating complete rail height into the outer allocation; final evidence follows.

The new large-icon consumer is still uncommitted. The viewport-only host-sizing
notification originated in `27e545f684`; that is an existing architectural
boundary exposed by the new consumer, not a committed large-icon regression.
The previous 28-case result remains evidence only for its recorded 0/13/16/20/32
range. The constrained-space implementation places the original main, Vector
and Measure columns inside one standard `GuiScrollContainer`, retaining column
order, separators and Move/Normalize bottom placement. Transport remains
outside the scroll. Outer minimum includes actual scrollbar/template chrome;
full rail height belongs only to scroll content.

Two production candidate defects were detected by native tests and corrected:

- `scroll-run-1`: `ExtendToFullHeight=true` aligned content to both viewport
  edges. `QueryFullSize()` reads actual bounds, not cached minimum, so view/full
  were both 371 while Geometry extended below the viewport. The layout owner
  now extends only when complete content fits the actual viewport.
- `playback-final` first attempt: a 27-high tiny viewport fit one 24-high
  button, but one native wheel detent moved 60, repeatedly skipping the target.
  The minimum now includes a complete button plus two actual `SmallMove`
  units, corresponding to one native detent. `SmallMoveChanged` is subscribed
  and disconnected with the layout's other subscriptions; standard scroll
  range and movement are not overridden.

Two new test assumptions were corrected without relaxing containment:
`scroll-run-2` requested 1100x960 below the fixture's own mounted test-control
minimum and observed 1174x995; narrow cases now request 1200 and the recorded
actual baseline height, then restore the exact original client size.
`scroll-run-3` passed 34 cases before detecting that scroll position was
published one layout pass before cached content bounds. Wheel readiness now
requires the exact content origin `viewport origin - position`; full native
client and ancestor containment remain immediate assertions afterward.
`GetGlobalBounds()` reads `cachedBounds`, not requested bounds. Reveal uses one
native detent, not a coarse three-detent jump. All failed attempts are retained
under `artifacts/toolbar-boundaries`.
The final playback regression (`playback-final-2`) passed all nine named cases,
including `PlaybackDetachedVideoRetainsSessionRoutesNativeInputAndDocksOnClose`
with actual tiny-host wheel reveal and `MotionAnalyzeRetiresAcknowledgedPlaybackClockBeforeJobCompletion`.
The process exited 0 on its isolated desktop within the unchanged 60-second
supervisor budget. `main-toolbar-final` separately passed 26/26 and normal exit.

`scroll-run-4` passed 35/44 before the independent resource oracle rejected the
hidden Move resource after entering Measure. The implementation deliberately
removes the editing controller in None/Measure/MotionTrack and refreshes that
hidden resource accordingly. The fixture previously checked only a raw move
marker; its corrected expected resource also accounts for tool mode and actual
frame visibility, without reading selected state or removing hidden-icon checks.

`scroll-run-5` passed 37/44, then preserved the owner invariant failure when
returning from Measure to Drag: baseline state 404 had `video.drawn=false`,
whereas state 412 after Preferences had `video.drawn=true`. The entire video
owner difference was that acknowledgement; ASS, revision 74, selection and
media identity did not change. Returning-to-Drag readiness now includes the
actual drawn acknowledgement before capturing the next operation baseline;
the owner assertion still includes `drawn`. The request audit shadowing fix
was independently observed: all 906 run-5 request records reported `http`.


## Final constrained-space closure (2026-11-12)

`scroll-run-6` passed **44/44** with `normal_exit=true`, worker exit 0 and no
supervisor timeout (124.151 seconds of the unchanged 200-second budget).
All 1,161 request audit records reported `http`. Evidence and source/binary
binding are under `artifacts/toolbar-boundaries/scroll-run-6`; the compact
receipt is `scroll-run-6-summary.json` in the parent. The previous failed
attempts remain historical evidence, not the current acceptance state.

- `VideoToolbarLive48AllSixResources` and
  `VideoToolbarLive64AllSixResources` verified all six groups/37 mounted image
  resources. Both sizes completed docked Vector, Measure Segment and Measure
  Perspective cases with actual native wheel reveal and strict native-client,
  viewport and ancestor containment.
- Docked resize requested and observed exactly 1200x995 logical client, then
  restored 1360x995 at both sizes. Restore reveal reached all 17 currently
  visible targets, using 7 and 12 native wheel operations respectively. The
  video/image-scroll/transport owners and committed document state remained
  unchanged; rail scroll was the only permitted movement.
- `VideoToolbarDetachedVectorReveals48HiddenIcons` and its 64 counterpart
  reached all 25 visible targets; Measure Segment reached 19 and Perspective
  24 at each size. These were real overflow cases: content/view heights were
  816/388 at 48 and 1040/372 at 64. A single shared standard scroll owned all
  three columns, preserving column order and bottom-group semantics.
- `VideoToolbarRedocked32RetainsMountedGeometry` and
  `VideoToolbarFreshProcessReloads32` executed after the large-size matrix;
  persisted size was reloaded in the fresh process rather than inferred from
  the earlier live session.

Final production shipping build (`AegisubGac`) and affected fixture builds
exited 0. The full C++ run reported 3,067 tests in 298 suites: 3,055 passed,
0 failed, 12 skipped (11 Skia backend cases and one Unix library-name case).
Changed layout/playback/preferences translation-unit clang-tidy checks exited
0 with no target modernize-/performance- diagnostics; existing warnings remain.
Logs and compact receipts are retained under `artifacts/toolbar-boundaries`.
The final 26-case main-toolbar regression and nine-case playback regression
remain separate runs; their production layout matches this run, while the
VideoToolbar-only oracle was subsequently repaired before this final binary.

Validation was Windows RelWithDebInfo, OpenGL, actual system DPI 120 (125%) on
an isolated inactive native desktop. No other DPI/platform/backend or physical
audio-device acceptance is implied. No staging or commit was performed.
