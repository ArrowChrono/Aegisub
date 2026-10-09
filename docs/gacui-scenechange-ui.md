# GacUI manual SceneChange generation

## User-visible port

The existing Video Generate Scene Change Keyframes entry is bound to the
session operation. It is disabled without an eligible loaded provider, while
opening or while another operation/dialog is active. Normal generation stops
transport, disarms existing color picking and ends pan dragging. Busy generation
refuses seek/context/raw export and new color-pick entry rather than synchronously
waiting behind a scan.

The stock Yes/No message uses wx's exact no-cache/regeneration wording. No
retains existing keyframes/cache and never creates scanner progress. Yes opens
a passive XML `ez:Layout` view; there is no BackgroundTask wrapper, extra worker,
join or synchronous progress loop in the view. It projects session progress and
requests cancellation through the owning job.

The message and bar occupy full-width rows. A separate nested button layout
centers one 96-logical-pixel Cancel button, without altering the outer table's
column widths. Indeterminate state uses Working... rather than fake progress.
Cancel, Escape and the native caption close request cancellation; only settled
completion closes the modal and restores its owner. Failure closes progress
before showing the stock Error generating keyframes message once per job.
Long error text wraps at 72 Unicode codepoints for display; no UTF-8 continuation
sequence is split and no detail is discarded. The session error remains original.

Stock message nested-loop replies recheck owner lifetime, UI job and accepted
source identity. Source open/close/shutdown invalidates the UI job and closes
progress before session retirement. The progress object is not destroyed from
its own cancel callback. Static review traced ShowModal/WM_CLOSE owner restoration
and disposed-flag cleanup in the bundled Gac implementation; execution and
original-image review remain the acceptance authority.

## Real-scanner workflow and reproduction

Use the existing 640x360, 25fps lossless four-scene fixture repeated five times:
10000 frames with independently specified cuts 0,500,...9500. Reuse a generated
fixture/runtime rather than copying the media or rebuilding dependencies. The
recipe is in `tests/gui-automation/scenechange-cache-native.md`; no routine
executable/media/source hash inventory is needed. Both native SceneChange and
Lsmas runtime DLLs must be available beside the fixture host.

The optional CTest `gacui_scenechange_http_smoke` is registered when automation,
SceneChange and an explicit `AEGISUB_SCENECHANGE_SMOKE_VIDEO` are configured.
A direct invocation can pass an existing fixture without changing that cache
setting. Commands run from the repository root with configured CMake tools:

```powershell
cmake -S . -B build-gacui -DAEGISUB_GACUI_AUTOMATION_TRIAL=ON -DCMAKE_CXX_CLANG_TIDY=""
cmake --build build-gacui --config RelWithDebInfo --target test-gacui-export-http --parallel
# Set $fixture to an existing representative video path.
pwsh -NoProfile -File tests/smoke/run-gacui-windows-automation-smoke.ps1 -Executable build-gacui/RelWithDebInfo/test-gacui-export-http.exe -ArtifactsRoot build-gacui/artifacts -Transport http -Scenario scenechange -CaptureDialogs -Port 8921 -SceneChangeVideo $fixture
```

Automation must be ON while regenerating the fixture target after resource-graph
changes. Otherwise Visual Studio can retain a stale project outside the current
CMake graph; newly linked constructors do not prove their registration objects
were forwarded. Restore production automation OFF and rebuild AegisubGac after
verification. Do not treat an old fixture project or screenshot as current proof.

The owned private-desktop producer performs actual menu/filepicker interactions,
real WWXD scans and real cache I/O. It checks unsupported no-video/Dummy menus,
stock confirmation, complete generated cuts, cache-file Open, three nonzero-
progress cancellation routes, readable-but-unreplaceable cache publication,
stock error acknowledgement and a separate successful operation after unlocking.
No and cache-file Open leave the actual scanner log count unchanged. Six actual
scan entries must all report the API consumed as wwxd-provider, not a token echoed
by the fixture. Cancellation/failure preserve exact old cache contents, accepted
keys/audio markers and staged 4250..5000 timing; owner revision remains three.

The scene has a 130-second total bound, each operation a 40-second completion
bound, each request five seconds and a finite 155-second supervisor worker wait.
There is no failed-action retry or assertion relaxation. HTTP client mouse input
does not invoke non-client caption actions; the close-box route uses the existing
owned Windows helper's WM_SYSCOMMAND/SC_CLOSE, checking title, HWND, PID, visible/
enabled status and inactive-desktop membership, with a five-second native wait.
It does not switch the input desktop, send global input or publish the clipboard.

## Acceptance evidence

Final accepted native scene:
`build-gacui/artifacts/gacui-automation-scenechange-http-3a409123db16456e945c7eb4983a84fb`.
It passes with normal exit in about 16.761 seconds. Its critical-results file
records the full twenty-cut vector, six consumed-backend events, outcomes
Generated/Cancelled/Cancelled/Cancelled/Cancelled/Failed/Generated, positive
progress before all cancellation routes, unchanged owner revision/draft and
zero staging residue. Native caption ownership evidence is retained separately.
The primary reviewer inspected all six original images and accepted the final
full-width bar, centered narrow Cancel and bounded full-text error presentation.
Source diff/new producer sources are retained without hash inventories.

Build and related-gate logs:
- `build-gacui/scenechange-ui-reviewed-trial-build.log`: current fixture plus
  five affected native targets built in RelWithDebInfo.
- `build-gacui/scenechange-ui-reviewed-scene.log`: representative real-scanner
  HTTP invocation.
- `build-gacui/scenechange-ui-reviewed-related-gates.log`: eight of eight pass
  (Color Picker, Audio, Media Commands, Workspace, Video Session, Timeline,
  Timeline Links and Media Recent).
- `build-dir/scenechange-ui-reviewed-unit.log`: complete C++ run, 2829 cases,
  2806 passes and 23 conditional skips; no assertion/skip was relaxed.
- `build-gacui/scenechange-ui-production-configure.log` and
  `build-gacui/scenechange-ui-production-build.log`: automation restored OFF
  and production AegisubGac rebuilt successfully.

Fresh related HTTP artifacts also pass with normal exit and primary review of
all eleven originals:
- `build-gacui/artifacts/gacui-automation-timeline-http-13bb6a26b49b48dbb31a7866e810567b`
- `build-gacui/artifacts/gacui-automation-timeline-links-http-6dd972bbd0ea495c814a74bcea74cd3b`
- `build-gacui/artifacts/gacui-automation-media-recent-http-77e9f29ae42d4c5fa70b715cb5addb71`

Each reviewed directory has a separate root-visual-review record alongside the
unmodified producer results. Popup compositions do not establish full-screen
placement; linked-files confirmation expands for long resolved fixture paths.
No active lock/unlock or all-DPI/monitor matrix is claimed.

All six changed C++ translation units complete clang-tidy successfully, with no
new changed-line modernize/performance finding. Final window/progress logs use
`build-tidy/scenechange-ui-accepted-src-ui-gacui-video_window.log` and
`build-tidy/scenechange-ui-reviewed-progress.log`; the other final logs use
`scenechange-ui-src-ui-gacui-{video_window_dummy,workspace_media_commands,workspace_layout}.log`
and `scenechange-ui-final-tests-smoke-gacui_export_windows_automation_smoke.log`.
The dedicated database has the current automation graph and refreshed generated
progress headers; production/cache dependencies are not reconfigured to bypass
missing features. Earlier records include a stale
fixture resource-registration failure, missing draft-discard exit handling and
an ineffective client click on the native caption. They remain failures, not
accepted evidence. Passing behavioral runs whose Cancel width/outer-column
geometry failed primary visual review are also not the final visual candidate.

## Deliberate remaining gaps

This slice ports manual generation. Automatic cache adoption/no-cache prompting
on ordinary video open is not implemented. Existing-cache No declines regeneration;
loading a generated cache uses the existing keyframe Open action. Do not represent
that route as automatic reuse. The session's reuse-cache API has separate process
coverage in `docs/gacui-scenechange-session.md`.

Normal modal command gating prevents source/host changes through ordinary menus
while progress is open. Session tests cover manual/source supersession and shutdown,
but this UI scene does not execute host rebind or owner destruction during a nested
stock confirmation/error loop. Other-platform/feature-off builds, every backend/
media format, active lock/unlock, all DPI and cross-monitor placement are not
claimed. Follow-up automatic loading must respect linked/manual keyframe ownership
and prompt ordering before expanding the current port.
