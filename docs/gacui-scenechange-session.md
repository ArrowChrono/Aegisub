# GacUI owned SceneChange session operation

This checkpoint records the session/cache boundary before frontend integration.
The manual generation menu, XML progress and color-pick teardown are now covered
by [the manual frontend](gacui-scenechange-ui.md); automatic open prompting and
adoption are subsequently covered by [the automatic frontend](gacui-scenechange-auto.md).
The session-only evidence below is not presented as UI acceptance, nor is its
old next-frontend plan the current backlog. See the
[migration ledger](gacui-migration-ledger.md#audio-video-and-presentation).

## Shared cache boundary

`scenechange::cache` extracts the existing wx-independent naming, manifest and
retention helpers from Project. Both hosts can use the same backend-token
filename, `.kf.txt` format, manifest array/object compatibility and retention
options. Manifest writes remain advisory, and known-invalid loading cleanup
is distinct from cancellation/failure cleanup. This is extraction, not a repair
of the existing shared manifest-publication contract. The only mechanical
modernizations use emplace_back and scoped_lock to avoid moved-body warnings.

## Session operation

The public `GenerateSceneChangeKeyframes(reuse_cache)` API schedules borrowed
provider work on the existing owned session worker. Availability is probed
while opening, off the event thread. Each operation prepares a fresh backend
request; confirmation and scanning use that same value snapshot. A cache hit
with reuse enabled can be adopted without scanning. A missing/invalid cache,
or explicit regeneration, asks the host through an asynchronous confirmation
callback. No callback means no unconfirmed scan. The reply wait is stop-aware;
late and duplicate replies cannot revive cancelled work.

Progress is coalesced into a mailbox and delivered through the UI lifetime.
Replacement, Close, Shutdown, manual keyframe load/close and a superseding job
request cancellation. Borrowed scene work is skipped or completed before the
worker destroys the matching retired provider. Source generation, provider
identity and a dedicated keyframe-owner revision guard UI adoption; reloading
the same keyframe path still supersedes old work.

Generation writes an operation-owned staging file, then parses it before formal
publication. Cancellation races a single atomic Working-to-Publishing transition.
If cancellation wins, staging cannot replace the old cache. Once publishing
begins, cancellation cannot roll back an atomic formal replacement; subsequent
manual/source changes can still reject UI adoption. Failed publication preserves
the old formal file and removes only operation staging. No post-publication
rollback or power-loss durability guarantee is added.

Cache reuse has no formal publication. Cancellation before its queued UI
completion wins, prevents adoption and reports Cancelled. True task failure
still reports Failed; it is not masked by a later cancellation. Raw-frame Sync
readback is refused while the operation is pending. Immutable Details metadata
remains available. In-flight native decoding may delay cooperative cancellation;
this session contract does not make native calls forcibly interruptible.

## Executed verification

The final frozen candidate builds `AegisubGac` and the four directly related
native targets plus the HTTP fixture in RelWithDebInfo, recorded in
`build-gacui/scenechange-session-accepted-build.log`. wx `Aegisub` and
`scenechange-provider-smoke` build, and the complete C++ gate reports 2829
cases, 2806 passes and 23 conditional skips in
`build-dir/scenechange-session-final-shared-build.log`.

The final four registered native targets pass in
`build-gacui/scenechange-session-accepted-native-gates.log`: Audio, Media
Commands, Workspace and Video Session. Accepted session artifacts are
`build-gacui/artifacts/gacui-video-session-c45827f7437d4be19d2afb60647abc03`.
The native producer reports all seventeen existing/new workflow groups and
normal success; it retains the uncommitted source diff and both new cache-helper
sources used by the build. Reproduce using the existing configured CMake/CTest:

```powershell
cmake --build build-gacui --config RelWithDebInfo --target gacui-video-session-smoke --parallel
ctest --test-dir build-gacui -C RelWithDebInfo --output-on-failure -R '^gacui_video_session_smoke$'
```

The four new workflows cover cached adoption and queued-completion cancellation,
fresh/frozen backend requests, 4096-update progress coalescing, pending-scan
Details/raw refusal, manual same-path reload/close, locked publication and owned
staging cleanup, unanswered-confirmation cancel/replacement/Close/Shutdown and
late replies, source replacement during scan and cooperative scanning shutdown.
These remain bounded by the existing native process runner.

Final clang-tidy succeeds for all four changed C++ units, with no owned new
modernize/performance finding: cache/project logs use
`build-tidy/scenechange-session-final-*.log`; session and feature-enabled smoke
use `build-tidy/scenechange-session-accepted-*.log`. The dedicated compile
database was refreshed after test feature wiring; an analysis that excluded
guarded scenarios is not treated as coverage for them.

Three fresh HTTP regressions also pass with normal exit, and the primary
reviewer inspected all eleven original captures, with separate review records:

- `build-gacui/artifacts/gacui-automation-timeline-http-0df11302c8274a7583d5ccbac9216213`
- `build-gacui/artifacts/gacui-automation-timeline-links-http-64bb5044788749a89ac7dcc23a6d55c7`
- `build-gacui/artifacts/gacui-automation-media-recent-http-3399fe774e044e2dbabc947cd8f0b50c`

Logs are `build-gacui/scenechange-session-accepted-*-http.log`. Stock picker and
confirmation controls, Recent labels/order and the still-disabled generation
entry are visible without new clipping. Popup-only images do not prove full
screen placement; long fixture paths expand the stock associated-files message.
No all-DPI/monitor matrix or active lock/unlock test is claimed. Automation uses
owned inactive desktops, no desktop switch/global input/real clipboard, and
production automation remains OFF. No new worktree or dependency rebuild was
needed, and no routine file hash inventory was added. The new SceneChange workflows use a controlled
provider seam, real Async/session dispatch and real cache/file I/O. They are
component/process integration, not real scanner DLL or generation-UI E2E.
The previous real dual-backend provider evidence remains separately recorded
in `docs/gacui-scenechange-port-notes.md`.

The feature-enabled native producer requires four new complex workflow reports
in addition to the thirteen existing VideoSession/media reports. The flag comes
from configured WITH_SCENECHANGE, not the producer's actual output. Feature-off
source paths retain the existing reports; a feature-off build is not claimed.

A read-only review found and helped resolve missing readable scripted source
fixtures and queued-cache cancellation reporting. The feature-enabled baseline
fails the queued-completion cancellation assertion before its correction. The
initial feature-inactive smoke and the later stale expected-report failure are
retained but are not accepted SceneChange coverage. No assertion, timeout or
failed behavior was relaxed.

## Next frontend slice

This is the historical plan at the session-only checkpoint. The manual and
automatic frontend topics linked above supersede its missing-frontend status;
its requirements and evidence boundary are preserved below.

Keep the prepared request frozen through the stock confirmation and expose
snapshot-driven command availability/progress through XML. Disarm existing
color picking before a job; refuse busy raw exports without blocking. Stop
transport before generation, bind cancellation to the owned job rather than
the synchronous generic BackgroundTask service, and handle dialog lifetime on
Close/replacement/Shutdown. Then exercise a real supported backend and cache
reuse, regeneration cancellation preserving old cache, publication failure,
source/manual supersession and bounded teardown through native HTTP/Windows
automation, with original-image review, before opening the menu.
