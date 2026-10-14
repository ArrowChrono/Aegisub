# GacUI advanced provider and cache preferences

This increment completes the remaining Advanced Audio/Video settings consumed
by the current Gac host's FFmpegSource, LsmasNative and SceneChange paths.

| Page | Setting | Values / range | Activation |
| --- | --- | --- | --- |
| Audio | Cache type | None, RAM, Hard Disk | Next audio open, when the provider needs caching |
| Audio | HDD cache path | Literal, relative path, or logical token; native folder picker | Next hard-disk cached audio open |
| Audio | FFmpegSource indexing error handling | ignore, clear, stop, abort | Next FFmpegSource indexing operation |
| Audio | FFmpegSource index all audio tracks | Boolean | Next FFmpegSource indexing operation |
| Audio | FFmpegSource downmix | Boolean | Next FFmpegSource audio open |
| Audio | LsmasNative downmix | Boolean | Next LsmasNative audio open |
| Video | Frame cache memory (MB) | Integer, 0 through 2147483647 | Next cache-eligible video open |
| Video | FFmpegSource log verbosity | quiet, panic, fatal, error, warning, info, verbose, debug | Next FFmpegSource open |
| Video | FFmpegSource decoding threads | Integer, -1 through 2147483647 | Next FFmpegSource video open |
| Video | FFmpegSource unsafe seeking | Boolean | Next FFmpegSource video open |
| Video | LsmasNative decoding threads | Integer, 0 through 2147483647 | Next LsmasNative video open |
| Video | SceneChange backend | auto, scxvid, wwxd | Next keyframe generation |

Apply persists the pending form without replacing an existing media session.
OK applies and closes; Cancel discards unapplied edits. Restore No retains the
pending form. Restore Yes resets only the supported editable scope and persists
immediately; a subsequent Cancel does not undo those defaults.

The four enum editors retain unknown stored values verbatim, including string
case variants, until an explicit valid selection replaces them. Unrelated
Apply does not normalize them. Numeric fields keep empty, noninteger and
out-of-range input invalid, blocking Apply/OK rather than clamping. HDD path
text retains its tokens or relative spelling; native browsing uses the existing
path service and cancel leaves the pending value unchanged.

## Actual target capabilities

The current RelWithDebInfo Gac host and fixture have FFMS2, LsmasNative,
SceneChange and XAudio2 support. The global cache's Avisynth option does not
represent Gac support: Avisynth is not in this host's provider registration.
Its five fields remain read-only, as do PortAudio and OSS device fields.
Only XAudio2 is in the current audio player factory; its buffer settings were
connected in the preceding increment, and there is no additional device-name
editor for this backend. Video renderer and subtitle provider also remain
outside the fixed Gac rendering contract and this write/reset scope.

Video frame caching is provider-specific: FFmpegSource requests the shared
frame cache; LsmasNative does not. A zero cache budget bypasses storage even
though the existing wrapper's HasFrameCache reports true. SceneChange backend
selection may fall back according to input dimensions and installed runtimes;
the setting is a preference, not a guarantee that an unavailable backend runs.

## Reproduce

Run from the checkout root. Use an existing trial-enabled RelWithDebInfo build, or configure a separate directory rather than changing a user build whose automation trial is disabled. The runtime DLLs required by the selected providers must be available:

```powershell
cmake --preset release-x64 -B build-gacui-advanced-provider-trial -DAEGISUB_BUILD_GACUI_HOST=ON -DAEGISUB_GACUI_AUTOMATION_TRIAL=ON -DWITH_GACUI_SKIA_AUDIO=ON
cmake --build build-gacui-advanced-provider-trial --config RelWithDebInfo --target AegisubGac gacui-preferences-http-smoke --parallel
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui-advanced-provider-trial/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/advanced-provider-preferences `
  -AdvancedProvider -Port 8941
```

The fixture observes the real factory result, not a replacement provider.
Marker-limited video diagnostics read frames 0, 37, 101 and the last frame before
returning the unmodified provider, warming its actual cache; this is not a claim
of unperturbed startup timing. Audio diagnostics retain native format/storage
statistics. FFMS diagnostics read the real index and its per-track frame counts
and error policy, plus the already loaded library's log-level getter.
Hard-disk audio caches contain raw PCM rather than a RIFF header; their files
are checked while the owning media session is alive.
Windows FFMS downmix defaults to false via the platform resource override,
not the base resource's true. Restore assertions use that independent platform
contract. The initial twelve-field edit seeds the opposite downmix value so
the exact twelve-key change assertion exercises every setting.

The workflow independently seeds the known generated media directory as the
Audio/Video last-folder baseline. This prevents unrelated, already-pending
native media-open history from first reaching disk during Preferences Apply;
the exact one/two/twelve-key assertions remain strict. Manual scene generation
accepts its actual Generate keyframes? confirmation before waiting for results.

Generated provider media is kept in a small provider-media subdirectory rather
than beside hundreds of automation artifacts. The stock file dialog enumerates
the selected directory asynchronously before enabling its filename control.
Both FFmpegSource and LsmasNative audio providers request audio caching; the
selected None/RAM/HD preference therefore applies to both. This is distinct
from LsmasNative video, which does not request the shared frame cache.

The existing video cache uses a soft limit and raises a positive budget to at
least six BGRA frames. Zero remains an actual bypass. The four-frame diagnostic
therefore retains 3,686,400 bytes at 640x360 with the 1 MB setting; it does not
claim a strict 1 MB upper bound or change the shared cache policy.

## Acceptance (2026-10-14, RelWithDebInfo x64)

| Gate | Actual result |
| --- | --- |
| Advanced provider workflow | 49 cases passed; normal exit; no timeout |
| Advanced media regression | 35 cases passed; normal exit; no timeout |
| Generic Preferences regression | 13 cases passed; normal exit; no timeout |
| Real audio playback regression | 50 cases passed; normal exit; no timeout |
| Complete C++ test-aegisub target | 2866 tests / 287 suites; 2843 passed, 23 conditional skips, 0 failures |
| Changed C++ static analysis | Three files, exit 0; no new owned modernize/performance warnings |
| Visual inspection | Actual lossless Audio/Video composition captures inspected; no new overlap or clipped controls |

The final workflow uses native input on an isolated inactive desktop, an
8-second 640x360/25fps FFV1 video with 48k stereo float PCM and a separate
two-audio-track variant, and complete Unicode body/metadata/timing drafts.
HTTP requests retain a five-second timeout; the workflow retains its bounded
190-second worker and 200-second supervisor deadlines. No unit tests were added.

| Requirement | Concrete evidence |
| --- | --- |
| Twelve-field pending edits, exact persistence and unrelated preservation | AdvancedProviderCancelDiscardsAllTwelvePendingFieldsWithExactBytes; AdvancedProviderApplyPersistsExactlyTwelveKeysAndPreservesHotkeys |
| Unknown enum literals | AdvancedProviderUnknownEnumsSurviveUnrelatedApply |
| Numeric validity and inclusive endpoints | Twelve AdvancedProviderInvalidNumeric cases and six AdvancedProviderInclusiveBoundary cases for fields 207/212/214 |
| Native HDD-path Browse | AdvancedProviderNativeCacheFolderBrowseCancelAcceptRemainsPending |
| FFMS error policy, selected-track/all-track indexing and actual log getter | AdvancedProviderFFMSUncachedStereoFloatSelectedTrackIndexClearAndActualInfoLog; AdvancedProviderNextOpenRAMMonoS16AllAudioTracksStopPolicyAndActualDebugLog; the Ignore and Abort HD cases |
| Audio downmix/cache consumers | AdvancedProviderNextOpenHDCacheContainsExactStereoFloatRawPCMAndIgnorePolicy; AdvancedProviderHDCacheNextOpenMonoS16AndActualAbortPolicy; AdvancedProviderLsmasRealMonoS16DownmixHonorsRequestedHDCache; AdvancedProviderNextOpenLsmasStereoS16WithHDCache |
| Real zero/positive frame cache | AdvancedProviderActualFFMSZeroFrameCacheAfterFourRealFrameReads; AdvancedProviderNextOpenPositiveFrameCacheKeepsComplexDraft |
| Real backend selection and keyframe generation | AdvancedProviderActualSceneGenerationscxvid; AdvancedProviderActualSceneGenerationwwxd |
| Existing sessions and complete drafts | AdvancedProviderApplyPreservesComplexDraftAndExistingUncachedMedia; AdvancedProviderDiskCachePreferenceIsNextOpenOnly |
| OK/Restore/restart/HD lifecycle | AdvancedProviderOKAndFreshProcessPreserveAllTwelvePreferences; AdvancedProviderRestoreNoPreservesAllPendingFieldsAndComplexDraft; AdvancedProviderRestoreYesImmediateDefaultsKeepCompleteOwnerDraftAndReadonlySentinels; AdvancedProviderRestoreDefaultsSurviveFreshProcessAndHDCacheLifecycle |

Raw HD cache payloads measured 3,072,000 bytes for FFMS stereo float,
768,000 bytes for either provider's mono S16, and 1,536,000 bytes for Lsmas
stereo S16. Payloads were non-silent bipolar PCM without a WAV header. Both
scene backends returned Generated with no error and distinct backend-tagged
cache files. For this continuous test-pattern clip, both returned frame 0;
this verifies backend dispatch/cache publication, not scene-cut algorithm accuracy.

Separately labeled read-only CDB observations at real native exports verified
FFMS threads=2/seek_mode=1 and threads=4/seek_mode=2, plus Lsmas AV threads=2
and threads=3. No target memory or return values were changed. These diagnostic
workflows failed later under perturbed timing/interaction and are not counted
as successful E2E runs; only their native entry observations are used.

The existing build cache has automation trial disabled. Production targets
were built with their existing configuration. The final fixture was built from
its existing Visual Studio project with BuildProjectReferences=false and a
fixture-scoped ForceImportBeforeCppTargets import whose definitions/includes
were extracted from an isolated direct CMake Ninja export after the new core
feature dependency. The existing build cache was not changed. The isolated
analysis lane reused 117 unmodified generated headers from the accepted
RelWithDebInfo resource build; its source commands are CMake-direct, not a
hand-assembled compile database. Provenance and warnings are retained.

Acceptance manifest and all failed formal runs:
`build-gacui/artifacts/advanced-provider-preferences/acceptance.json`.
The final 49-case run is
`gacui-preferences-http-e3e038f4edc8438bb1d9c08276e3665b` in that directory.
Reproducible source hashes, build logs, native ABI observations, raw PCM,
state/transport records and original BMPs are retained in the explicit build
artifact directories. Early failures include script setup/scope mistakes and
an initial five-second dialog-entry timeout that was not reproduced; none are
silently counted as passed.