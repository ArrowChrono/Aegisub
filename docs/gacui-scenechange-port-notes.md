# SceneChange keyframe port prerequisites

The prerequisite review required a cancellable VideoSession operation over the
existing AsyncVideoProvider, not the wx Project UI class. That boundary and manual
frontend generation are now integrated; current evidence and remaining automatic
loading gaps are in `docs/gacui-scenechange-ui.md`.
The two original shared defects below have been repaired in exp and imported
separately. Their root-cause descriptions are historical; the integration
checkpoint records current executed coverage. Generation itself is not ported.

## Existing cache deleted on cancelled regeneration

`Project::GenerateSceneChangeKeyframes` permits explicit regeneration of an
existing cache. The provider scans completely before saving, so scan cancellation
has not replaced that file. The cancellation catch nevertheless calls
`RemoveSceneChangeKeyframeCacheFile` on the formal cache and removes its manifest
record. Current in-memory keyframes can survive while reusable disk data is lost.

The manual-regeneration scenario was introduced by
`b03473d411312a5f24e41edcf8e21ce3f3a3c594` (`keyframe: add generate menu and
manifest`), reusing cleanup from
`4a34474160db95e55e1519c97fe6604550f3112d`.
Fix ownership of cleanup: only this operation's temporary output should be
removed on cancellation/failure; known-invalid cache deletion is a distinct path.
Do not claim every scan error reaches these catches: the wx progress runner
handles some exceptions itself, while cancellation is rethrown.

## Keyframe publication failure can be swallowed

`agi::keyframe::Save` writes through `agi::io::Save` but does not explicitly call
`Close`. Its destructor catches filesystem errors; flush/close/rename failure can
therefore return normally. If an old valid cache remains readable, SceneChange
can log generation success and load that old file as if publication succeeded.
With no old file, a later load usually fails instead, so not every write failure
produces project-level false success.

The explicit-close contract originates in
`f92abc863eb10db6e285ba42555533983f9f755b` (`Remove exception in destructor of
agi::io::Save`). The keyframe helper did not adopt it. Use explicit `Close` at
this helper's error-handling boundary; do not change all destructor semantics.
This fix and cache-cancellation ownership belong in the exp main checkout first,
with appropriate native failure/cancellation evidence and the complete C++ gate,
then should be ported to Gac as separate shared fixes.

## Gac operation requirements

- Freeze backend/token consistency before a generated result is written into a
  backend-specific cache path; UI preference changes can occur between probe,
  question and scan.
- Reuse cache naming and manifest contracts rather than creating a second Gac
  cache system. Extract wx-independent helpers only where needed.
- Keep provider retirement after borrowed work has finished. Cancel, Close,
  replacement and Shutdown must stay responsive.
- Prevent GUI raw-frame reads and capability/token probes from waiting behind a
  complete scan. `RawFrame` and those probes use the provider worker's Sync;
  already-armed color picking also reaches raw-frame readback. Disabling only a
  menu item is insufficient. Details and FrameGeometry currently read accepted
  immutable metadata directly in Lsmas, rather than queueing a worker Sync;
  other provider getter contracts require separate consideration.
- Parse staged output before publication; late UI adoption must check source and
  keyframe ownership so it cannot overwrite a user's manual replacement.
- Preserve current keyframes and prior cache on cancellation or publication
  failure; explicitly define the successful publication point.

Required future evidence includes a real supported backend, cache reuse,
regeneration cancellation with old cache preservation, publication failure,
source/manual-keyframe supersession, backend preference change and bounded
shutdown. A menu binding or successful compilation alone is insufficient.


## Shared repair integration checkpoint

The exp-main-checkout repairs were imported without conflicts as independent
commits:

- `d5e94535e` -> `4996e612e`: regeneration cancellation/failure no longer deletes
  the old formal cache or its manifest record; invalid-cache loading cleanup
  remains separate.
- `8f7f62f47` -> `85f1fec85`: keyframe Save explicitly closes at the publication
  boundary and cancels only its owned temporary output on failure. Async task
  errors take priority over runner errors; runner errors take priority over
  cancellation, preserving the Gac runner contract.

The current Gac worktree rebuilt `AegisubGac`, wx `Aegisub`,
`scenechange-provider-smoke` and the directly related Gac native targets in
RelWithDebInfo. Logs are `build-gacui/scenechange-import-final-build.log` and
`build-dir/scenechange-import-final-build.log`. The full `test-aegisub` execution
in `build-dir/scenechange-import-build.log` reports 2828 cases: 2792 passed and
36 conditional skips. Its trailing build error was an incorrectly named smoke
target, not a unit failure; the correctly named target was subsequently built
successfully in the final build log.

A fresh run of the actual provider reports nine passing behavioral checks in
`build-dir/artifacts/scenechange-import-provider-final/result.json`: real
2000-frame cuts, cancellation at nonzero progress with and without prior cache,
no partial publication, controlled locked-publication failure, retained old
cache, owned temporary cleanup, and a separate successful operation after
unlock. The producer is `build-dir/scenechange-import-provider-checks.ps1`.
The earlier `scenechange-import-provider` artifact records a missing adjacent
runtime failure and is not accepted evidence. The successful run reused the
exp fixture and hard-linked its existing native runtime DLLs into the build
output, without duplicating large media or rebuilding dependencies. No routine
executable/source/media hash inventory was produced.

The four fresh registered native gates (Audio, Media Commands, Workspace,
Video Session) pass in `build-gacui/scenechange-import-native-gates.log`.
Timeline, Timeline Links and Media Recent are additionally invoked through the
existing bounded private-desktop HTTP runner with production automation OFF;
registration under CTest is intentionally disabled in that configuration.
All three pass with normal exit. Their logs are
`build-gacui/scenechange-import-*-http.log`, with fresh artifacts:

- `build-gacui/artifacts/gacui-automation-timeline-http-42561649ae94422d889d5878610801e4`
- `build-gacui/artifacts/gacui-automation-timeline-links-http-d400eb1cabfc4c50b82d073f34496115`
- `build-gacui/artifacts/gacui-automation-media-recent-http-3e81ab9621d4445fb8a333f9a55b35e4`

The primary reviewer inspected all eleven original captures. Stock picker
fields/buttons, associated-files Yes/No, disabled Empty, complete Dummy labels,
numbered basenames and final history are visible. Popup-only captures do not
establish screen-wide placement; the stock message expands for long resolved
fixture paths, so this is not a cross-monitor size-fit claim. Each directory
contains `root-visual-review.json` alongside unmodified producer results.
These Gac scenes cover retained timeline/media behavior, not SceneChange
UI generation. The exp session's real wx cancellation/publication scenarios
are separate evidence and are not represented as Gac UI executions.

Final clang-tidy logs are `build-tidy/scenechange-import-final-*.log` for all
five changed C++ translation units. Analysis succeeds with no changed-line
modernize/performance finding. The initial PCH-based analysis could not read
unbuilt PCH files; final analysis uses a PCH-disabled dedicated compile database,
without changing either production build cache.

## Next owned-operation boundary

The backend/token contract has now been strengthened in exp by `dd56f7040`.
Independent review found the normal wx confirmation is modal and blocks its
ordinary Preferences route: this is shared-interface strengthening, not a
reproduced normal wx confirmation race. The old separate token/generation API
introduced by `0ba38337090cfc9669f2f2af96fe2a425a44c869` relied on host modality.
`PrepareSceneChangeKeyframes` now returns an optional request carrying the
selected backend API by value; both the cache token and actual scan use that
same snapshot. Existing requests ignore subsequent preference changes; new
requests observe them, without temporarily mutating global options.

The native runtime statically owns the loaded DLLs; requests do not borrow a
mutable function table, decoder handle or video context. This guarantees the
current runtime's function-pointer lifetime, not future runtime hot-unloading.
The receiving provider/video must still remain alive and be the intended source.
Preparation itself is worker Sync and must stay off menu-enablement callbacks.
The Gac media-seek provider wrapper forwards the new API as part of integration.

With this contract in place, reuse the SceneChange-specific cache naming
and advisory manifest helpers without moving wx prompts into Gac. A session
job must borrow the accepted provider under the existing retirement ordering,
carry operation identity, source generation and a dedicated keyframe-owner
revision, and request cancellation on replacement/Close/Shutdown. Manual
keyframe replacement must supersede late UI adoption even when its path is
unchanged. Parse owned staging before formal publication; only that staging
may be removed on cancellation/failure. Formal publication and later UI
adoption are distinct events. The manifest remains advisory unless its own
shared contract is deliberately repaired in exp.

Menu availability and progress must come from the session snapshot and XML,
not blocking provider probes. Guard raw-frame readback at the session boundary
and disarm existing color picking before a scan. In-flight native decode may
still delay cooperative cancellation; bounded shutdown must be measured, not
assumed. The generation entry remains disabled until these boundaries and
representative native E2E are complete.


## Prepared-request integration verification

The exp `dd56f7040` API strengthening is integrated as `5a69cbeeb`, together
with the Gac-only media-seek forwarding adapter. The original wx confirmation is not claimed as
a reproduced preference race. Independent source review covered ABI snapshot
value semantics, static DLL ownership, Async serialization/error priority and
all migrated callers; it did not substitute for the following executed gates.

RelWithDebInfo builds of `Aegisub`, `test-aegisub`,
`scenechange-provider-smoke`, `AegisubGac`, the directly related Gac native
targets and `gacui-media-seek-smoke` succeed. Logs are
`build-dir/scenechange-prepared-import-build.log`,
`build-gacui/scenechange-prepared-import-build.log` and
`build-gacui/scenechange-prepared-seek-build.log`. The complete C++ run reports
2829 cases: 2806 passes and 23 conditional skips. The reused Lsmas runtime
also allows thirteen previously skipped compressed-audio/timeline cases to
execute; no skip or assertion was relaxed.

The real prepared-switch run uses one Lsmas provider and both real scanner
DLLs: four complete 2000-frame scans, with the scanner's consumed API logged
independently of request tokens. Old SCXVID requests execute SCXVID after a
WWXD preference change; old WWXD requests execute WWXD after a SCXVID change;
fresh requests observe the current preference. Full vectors agree for each
backend. Artifacts are `build-dir/artifacts/scenechange-prepared-import`,
including output vectors, logs, result and private-desktop metadata. Producers
are `build-dir/scenechange-prepared-provider-inner.ps1` and
`build-dir/scenechange-prepared-private-command.ps1`. The copied supervisor
initially duplicated an already-present WaitForExit helper and failed before
launch; the final producer uses the existing finite wait. No scenario assertion
was relaxed or retried after failure.

The original generation/cancellation/locked-publication workflow also passes
all nine behavioral checks in
`build-dir/artifacts/scenechange-prepared-regression/result.json`, with desktop
evidence in `build-dir/scenechange-prepared-regression-desktop.json` and producer
`build-dir/scenechange-prepared-regression-inner.ps1`. Existing media/native
DLLs are reused; no routine media, executable or source hash inventory is needed.

Five fresh Gac native gates pass: media seek, Audio, Media Commands, Workspace
and Video Session (`build-gacui/scenechange-prepared-native-gates.log`). The
media-seek artifact retains the uncommitted forwarding-adapter diff used by
the build in
`build-gacui/artifacts/gacui-media-seek-29365d8b9bb645aab47525d1d61f4026/source-diff.patch`.
Three fresh HTTP scenes pass with normal exit; all eleven original captures
have primary review and separate `root-visual-review.json` records:

- `build-gacui/artifacts/gacui-automation-timeline-http-2b0adbcca19c425a8b68bebd537b518a`
- `build-gacui/artifacts/gacui-automation-timeline-links-http-e5190ca1f31d47d39cb4c50f03ed29dc`
- `build-gacui/artifacts/gacui-automation-media-recent-http-fa462b13714b467aa345a124c9a4ea32`

These cover retained media/timeline interactions, not Gac generation UI. The
generation entry stays disabled pending the owned-operation boundary above.

All seven changed C++ translation units complete clang-tidy successfully in
`build-tidy/scenechange-prepared-import-*.log`, with no changed-line
modernize/performance finding. The dedicated PCH-disabled compile database
and production caches retain their existing configurations. Production
`AEGISUB_GACUI_AUTOMATION_TRIAL` remains OFF.


## Owned-session implementation checkpoint

The cache-helper extraction and owned cancellable VideoSession boundary are
now implemented and verified separately in
`docs/gacui-scenechange-session.md`. The source/manual-owner guards, stop-aware
confirmation and staged publication requirements above have session-level
process integration coverage. At that checkpoint, frontend XML/stock-dialog
composition and real-scanner native UI E2E remained, and the menu stayed disabled.
The later manual and automatic frontend acceptance sections below supersede that
status; see the [current ledger](gacui-migration-ledger.md#audio-video-and-presentation).
The controlled scanner workflows alone are still not SceneChange GUI acceptance.


## Manual frontend acceptance checkpoint

The existing generation entry now opens stock confirmation and a passive XML
progress view driven by the owned session. Real WWXD/10000-frame native HTTP
evidence covers exact cuts, No, cache-file Open, three cancellation paths, locked
publication failure and explicit recovery while preserving owner/draft/cache.
Primary original-image review and fresh native/unit gates pass. See
`docs/gacui-scenechange-ui.md` for exact records and limits. This is manual
generation acceptance, not automatic ordinary-video-open cache adoption/prompting.

## Automatic frontend acceptance

Automatic source-open cache adoption and missing-cache prompting are accepted in
`docs/gacui-scenechange-auto.md`. The same owned session and passive XML progress
view serve both routes. Pending associated timelines apply after automatic
settlement, preserving linked/manual precedence and unrelated timing drafts.
The exp-first backend-preference external-keyframe ownership repair is imported
separately using the extracted cache classifier; no Gac backend-preference UI
or reload subscription is implied.
