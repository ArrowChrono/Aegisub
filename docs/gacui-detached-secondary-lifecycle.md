# Detached secondary and aggregate Resources lifecycle acceptance

## Scope and ownership

This separately authorized batch follows `cb5e6414e`. It closes two acceptance
gaps in the existing ordinary-text FILE-06 implementation, without introducing
new readers, secondary modes or input destinations:

1. Actual primary/independent-secondary presentation through dock, detach,
   seek/timecode replacement, hide/show, native detached close and re-detachment.
2. Deterministic destruction while an aggregate owns a prepared Secondary source
   and its explicit video resource is still executing.

The product already rebinds both surfaces in `WorkspaceWindow::ChangeVideoHost`;
detached `WM_CLOSE` reattaches the cached window. Aggregate destruction retires
its generation and pending source before media shutdown cancels and joins the
resource worker. No production implementation change was needed.

## Test and observation changes

The new `gacui_entry_detached_secondary_http_smoke` uses one isolated profile,
one application process and six exact cases. It retains a dirty, folded 64-row
primary ASS, pending timing, full metadata/history/selection/native bookmark and
Subtitle MRU while independently reading a secondary ASS. Three main-HWND drops
load video/timecodes A, the secondary destination, then timecodes B. There is no
detached-HWND drop registration or hidden replay.

The timing discriminator is frame **39**: A gives **1950 ms**, after the secondary
events end; B gives **1560 ms**, when a square and multilingual subtitle are
visible. Exact timecode arrays, timing revision, current paired source/open/frame
stamps, actual host PID/HWND/window identity and both pane allocations are checked.
Native captures independently show the expected absent/present glyphs. Rehosting
does not require a new source or universally increasing upload revision; current
draw acknowledgement and exact host/source/frame agreement remain mandatory.

Two formerly dock-scoped helpers now obtain the actual **main** HWND/client/DPI
through the existing native session API. `Grid-Target` inherited the video-client
assumption from `11e82ac281`; `Grid-NativeBodies` acquired it in `9d5ab8622c`.
After detachment that client belongs to the video host, not the main editor.
One shared main-client rule preserves strict unique `DocumentViewer`, literal
lossless text and allocation checks, using exact scaled-edge arithmetic without
offsets or tolerances.

Test-only workflow observation adds secondary global and ancestor-clipped bounds.
The original primary ancestor-intersection algorithm is shared locally, without
changing its result. Both actual allocations must be fully inside their native
host and unclipped by ancestors. Host invisibility separately requires
`secondary.current_frame_drawn=false`. Glyph appearance is inspected in actual
captures; pane containment is not relabelled as universal glyph-ink-fit proof.

The workspace witness is
`WorkspacePendingSecondaryResourcesTeardownCancelsWorkerAndRejectsLateWork`.
An injected factory constructs a real local Y4M provider and posts progress before
entering a cooperative gate. Before destruction the test requires reader idle,
actual factory entry, video opening, aggregate busy/incomplete and no published
secondary source. Workspace reset must supply cancellation and join one worker
before the original absolute 20-second deadline, with no timeout and released
factory captures. The gate never waits for a GUI callback to release it.

Full serialized primary contents, revisions/history/selection, draft/caret,
MRU, source bytes and absence of prompts/errors are retained. After controller
destruction, queued work and timer callbacks cannot change a subsequent literal
model edit or its exact serialized contents/revisions/selection. Native drop
registration is removed while the borrowed owner remains alive, then the owned
window is destroyed. Private pending-document weak-pointer expiry is **not**
directly observable and is not claimed by the factory-owner assertion.

## Bounded execution, failures and final results

Before execution the limits were fixed at **three native CTest executions and
three workspace CTest executions**. Native worker/supervisor/CTest limits stayed
**600/610/625 seconds**; workspace worker/CTest stayed **120/135 seconds**.
Each allowance used **two executions**. Neither unused third execution ran.

| Execution | Actual result |
| --- | --- |
| Workspace 1 | PASS, 33.03 s; 61 exact PASS receipts, including the new Resources witness |
| Workspace 2, final strengthened source | PASS, 30.50 s; the same 61 exact PASS receipts and supervisor exit zero |
| Native 1 | FAIL, 19.33 s; all six lifecycle actions/host receipts reached, but terminal prompt completion failed |
| Native 2, final source | PASS, 20.66 s; six completed cases, one application exit zero and supervisor PASS |

The first native failure is a **test terminal-postcondition mismatch**. After
the verified No7 dirty decision, `Recent-Decision` reused `Entry-NativePrompt`,
whose default postcondition requires a surviving restored main owner. Its
`Check-Process` rejected the intended application exit. The original failure,
stack, modal/UIA proof, Controls, captures and CTest exit 8 remain unchanged.
The debugger receipt is `target_exited`: **no dump was captured**, and the failed
run is not retroactively classified as passed or as proving exit code zero.

The shared helper now has explicit opt-in `-ExitsProcess`, incompatible with
`-FollowedByPrompt`. All pre-click native/UIA/message/button checks remain. Its
five-second terminal boundary requires actual exit zero and retirement of the
dialog, main owner and all process top-level windows, without a racy alive-process
check. Default surviving-owner behavior is retained. The sixth completion receipt
is now emitted only after terminal proof, source/settings and UIA completion,
not prematurely when the pre-close redetached capture is taken.

Workspace 2 strengthened exact post-edit snapshot/revision/selection invariants
before and after late queue/timer work; the first green result remains retained.
It was not rerun after the subsequent PowerShell-only terminal correction.

Other retained failures include the initial offline read-only `$Host` variable
collision and the first workspace link failure, `LNK1116`/error112 from exhausted
disk capacity. Only verified regenerable incremental-link caches and that failed
link's partial test PDB were removed; the cleanup manifest, link log and all
test evidence remain. A nonincremental rebuild succeeded without altering project
configuration. The pre-observation application EXE/PDB pair was preserved for
the earlier intake batch's matching CDB evidence before rebuilding the trial app.

## Requirement evidence

| Requirement | Evidence |
| --- | --- |
| Independent secondary intake retains the full dirty primary and pending timing | `gacui_entry_detached_secondary_http_smoke`: `EntryDetachedSecondaryDockedIntakePreservesDirtyPrimary` |
| Both actual surfaces move to the owned detached host and remain fully contained | Same CTest: `EntryDetachedSecondaryBothSurfacesMoveToOwnedDetachedHost` |
| Same frame changes timing from 1950 to 1560 ms and redraws the independent source | Same CTest: `EntryDetachedSecondarySeekAndTimecodesRedrawIndependentSource` |
| Hidden readiness is false; showing preserves sources and current paired presentation | Same CTest: `EntryDetachedSecondaryHideShowRetainsSourcesAndRedraws` |
| Native detached close reattaches both surfaces without replacing the project | Same CTest: `EntryDetachedSecondaryNativeCloseReattachesBothSurfaces` |
| Cached re-detachment, actual dirty-discard exit, source/backup policy and settings compose | Same CTest: `EntryDetachedSecondaryCachedRedetachAndNormalDirtyExit` |
| Live pending-secondary Resources teardown cancels/joins and isolates late work | `gacui_workspace_smoke`: `WorkspacePendingSecondaryResourcesTeardownCancelsWorkerAndRejectsLateWork` |

Final native evidence contains six paired lifecycle receipts, three settled jobs,
three native drops, one Secondary choice, five unchanged sources, exact primary
backup bytes and no secondary backup. The UIA client records one request, normal
zero exit, drained output, no abort or timeout. Typed terminal proof records actual
application exit zero and complete owned-window retirement. Settings are read
after normal exit; no restart-persistence claim is added.

## Reproduction, attribution and limits

```powershell
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo `
  -R '^gacui_(workspace_smoke|entry_detached_secondary_http_smoke)$' `
  --no-tests=error --output-on-failure
```

- Protocol, all build/static/runtime failures, source freezes, offline reproduction
  scripts and final receipts: `build-gacui/artifacts/detached-secondary-lifecycle/`.
- JUnit: `build-gacui-preferences-validation/artifacts/detached-lifecycle-component-1.xml`,
  `detached-lifecycle-combined-1.xml` and `detached-lifecycle-native-2.xml`.
  The combined report remains failed; its final workspace result is independently
  green and is not replaced by the native-only rerun.
- `final-native-receipt.json` and `final-component-receipt.json` index exact raw
  directories. Complete native result/supervisor/Controls/captures and component
  before/after ASS artifacts remain in their original build output directories.
- Eighteen test-first and actual-source/API-stub geometry checks, twelve
  test-first and actual-source mocked prompt checks, and 43 final synthetic-report
  checks are **offline evidence**, not native attempts. Earlier 27/35 report
  corpora and the initial failure are retained. Seventeen selected scripts parse
  without errors; independent source/evidence review found no blocking issue.
- Trial app and workspace target built in RelWithDebInfo. Final workspace and
  main/observation TUs passed clang-tidy with `clang-analyzer-*` disabled, retaining
  nonblocking style diagnostics and introducing no modernize/performance warning.
  This is not a full analyzer-clean claim. No new full-C++-suite result is claimed
  for this test-only batch. Key app/test binary anchors and frozen source patches
  bind the final runs; no overlapping production source changed during acceptance.

Actual native coverage is Windows, Automation trial, isolated profile/inactive
desktop, OpenGL and observed 120 DPI. Other platforms/DPI, physical Explorer
gestures, default-profile behavior, restart continuation of this exact workflow,
sanitizer/leak certification and cancellation before the factory gate remain
outside this evidence. Bitmap/embedded-secondary, watchers/follow modes, sole-media
CLI, multiple documents and recursive directories remain separate product scopes.
