# SceneChange keyframe port prerequisites

The Gac generation menu remains disabled. It must use a cancellable VideoSession
operation over the existing AsyncVideoProvider, not the wx Project UI class.
Before that port, two independently reviewed exp defects need resolution.
The following findings are source/history evidence, not executed fault injection.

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
- Prevent GUI Details, raw-frame reads and other synchronous provider calls from
  waiting behind a complete scan. Do not merely expose a Cancel button while the
  event thread remains blocked elsewhere.
- Parse staged output before publication; late UI adoption must check source and
  keyframe ownership so it cannot overwrite a user's manual replacement.
- Preserve current keyframes and prior cache on cancellation or publication
  failure; explicitly define the successful publication point.

Required future evidence includes a real supported backend, cache reuse,
regeneration cancellation with old cache preservation, publication failure,
source/manual-keyframe supersession, backend preference change and bounded
shutdown. A menu binding or successful compilation alone is insufficient.
