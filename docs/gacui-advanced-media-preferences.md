# GacUI advanced media preferences

Advanced Audio and Advanced Video expose existing provider preferences through
stock XML combo boxes populated from the actual provider factories. Stored
provider identifiers are kept separate from the displayed labels. Audio player
choices come from the implementations registered in this target, rather than
from the wx source-guard inventory.

| Page | Setting | Activation |
| --- | --- | --- |
| Advanced Audio | Audio provider | Next audio open captures the applied preference; factory fallback remains available |
| Advanced Audio | Audio player | Next audio open creates a player using the applied preference |
| Advanced Audio | Buffer latency | New DirectSound/XAudio2 player; integer milliseconds, 1 through 1000 |
| Advanced Audio | Buffer length | New DirectSound/XAudio2 player; integer buffer count, 1 through 100 |
| Advanced Video | Video provider | Next video open captures the applied preference; factory fallback remains available |
| Advanced Video | Video renderer | Next application start captures OpenGL or compiled libplacebo; no silent backend fallback |
| Advanced Video | Subtitles provider | Apply asynchronously replaces the active subtitle renderer and redraws the current frame; no media reopen or application restart |

Apply persists the pending form without closing it; OK applies and closes.
Cancel discards changes that have not been applied. Confirmed Restore Defaults
uses the existing OptionValue defaults and persists immediately, so subsequent
Cancel does not undo it. Existing media and editor drafts are retained during
these Preferences operations. Applying an audio/video source provider or buffer
preference does not replace the loaded media or restart its player. Applying
`Subtitle/Provider` replaces only the subtitle renderer, not the video source or
the composited video surface.

A stored provider absent from the current choices remains visible verbatim and
is preserved until the user chooses a registered entry. Opening Preferences or
applying an unrelated option does not silently select another provider. Empty
or invalid numeric input remains pending and blocks Apply/OK; it is not clamped.
The buffer editors and their save/reset scope are enabled only when the target
includes DirectSound or XAudio2.

The subtitle-provider selector uses the real `SubtitlesProviderFactory` catalog:
libass and discovered `CSRI/<renderer>` entries, rather than a fabricated CSRI
choice. libass supplies a premultiplied overlay; CSRI supplies a baked BGRA frame
through the shared compatibility path. Presenting that baked frame hides any
previous subtitle overlay. The factory's existing fallback policy remains in
effect when a stored preference or its runtime is unavailable. The persisted
preference and the successfully activated provider name are observed separately;
a fallback is not evidence that the requested provider loaded. If no provider
can initialize, the session publishes a subtitle-preview error.

The video renderer selector still follows the startup-only
[composited renderer contract](gacui-video-renderer-preferences.md); it is not the
live subtitle-provider setting.
PortAudio/OSS device editors also remain outside the current Gac build's scope;
no device names or unavailable backends are fabricated. Provider-specific
conversion, decoding and cache options are separate follow-up work.

## Reproduce

Run from the repository root with the existing RelWithDebInfo validation build.
`build-gacui-preferences-validation` has `AEGISUB_GACUI_AUTOMATION_TRIAL=ON`;
leave the user's `build-gacui` cache, where that option is OFF, unchanged.

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo --target gacui-preferences-http-smoke --parallel
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/advanced-media-preferences `
  -AdvancedMedia -Port 8938
```

The native scenario uses an isolated profile and inactive desktop, actual
Preferences controls, generated PCM audio and FFV1 video, and bounded process
and state deadlines. Its artifacts retain input requests, persisted option
trees, provider selection records, real playback telemetry, screenshots and
structured results. Acceptance results must come from the current executable.

The representative owner draft contains a committed Unicode body with undo
history, pending start/end and actor/effect edits, and invalid layer/margin
text. Before taking the preservation baseline, native Exact/ASS display-mode
changes refresh the pending range's derived duration to 2.92 seconds without
committing it. Subsequent Apply, Restore, and media reopen comparisons retain
all timing fields, including that duration, as exact values.

### Live subtitle-provider workflow

The separate scenario requires an actual matching-architecture CSRI renderer DLL
beside the executable in its `csri` directory, for example
`build-gacui-preferences-validation/RelWithDebInfo/csri/VSFilter.dll`. Missing CSRI choices fail this
scenario rather than producing a passing skip; normal application fallback is
not a substitute for testing both providers.

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/subtitle-provider-preferences `
  -SubtitleProvider -Port 8996
```

The scenario checks live libass/CSRI Apply, unapplied Cancel, actual provider
identity and drawn subtitle pixels, expired-glyph clearing after seek, return to
libass, saved-CSRI restart, and Restore No/Yes. It also compares raw and subtitled
captures through the video-window boundary: raw capture decodes the source and
does not assume a CSRI display texture is subtitle-free.

The final bounded run passed all eight expected cases, exited normally, and
returned worker exit code 0 without timeout. Its `result.json` and
`supervisor.json` are retained at
`build-gacui/artifacts/subtitle-provider/gacui-preferences-http-a05c30a8ea6e461e9e7d5314dca490bd/`.
The scenario took 23,027.18 ms; the supervisor took 24,257.80 ms. It used an
isolated inactive desktop with no global input or real clipboard. The one
recorded process restart also exited normally.

The six captures record actual libass and `CSRI/pf-xy-vsfilter_textsub` output.
At frame 45, subtitle pixels differ from the raw frame at 6,263 pixels for
libass and 6,246 for CSRI, including 792 pixels of the independently positioned
red ASS drawing for each. Seeking CSRI to frame 0 leaves no subtitle difference;
returning to libass restores identical same-frame subtitle pixels. The 12 raw
and subtitled capture buffers contain 909,156 pixels, all with alpha 255 after
the [opaque capture correction](gacui-composited-video.md#opaque-frame-capture-boundary).
Native final-composition screenshots accompany the captures. Restore records
the default preference `CSRI/xy-vsfilter_aegisub` separately from the actual
`CSRI/pf-xy-vsfilter_textsub` renderer.

This result is bound to the frozen RelWithDebInfo x64 runtime at
`build-gacui/subtitle-provider-evidence/runtime` and its key executable/
renderer identities in `build-gacui/subtitle-provider-evidence/binary-identity.json`,
copied from `build-gacui-preferences-validation`. Parallel work continued in the
working tree; this is not a claim that all current workspace edits or later
build outputs were validated. The earlier failed run remains preserved in the
capture-correction evidence. Historical Advanced Media results below do not
replace this subtitle-provider acceptance.

Independent missing-plugin verification passed all three expected cases with
worker exit code 0, normal exit and no timeout at
`build-gacui/artifacts/subtitle-provider-fallback/gacui-preferences-http-e9ae013f1c6a46018f4762c94b2dae85/`.
Its real catalog contained zero CSRI entries. The unavailable saved value
`CSRI/vsfilter_textsub` remained intact while libass rendered visible pixels;
unrelated Apply preserved it, and explicitly selecting libass repaired it.
The separate Chinese backend-locale run passed all eight cases with worker exit
code 0, normal exit and no timeout at
`build-gacui/artifacts/subtitle-provider-locale/gacui-preferences-http-c57dfcc436de40f5965451399c3420c4/`.
Requested and effective language were both `zh_CN`; its 11 UIA operations
completed without an aborted or timed-out UIA client. This is locale-regression
coverage, not a second eight-case provider-switching run.

For fallback reproduction, prepare a dedicated copy of this run's runtime at
`build-gacui/subtitle-provider-evidence/runtime-no-csri`, omitting its `csri`
plugin directory. Keep the frozen evidence runtime and shared build outputs
unchanged; do not remove or rename another build's plugins for this test.

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui/subtitle-provider-evidence/runtime-no-csri/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/subtitle-provider-fallback `
  -SubtitleProvider -SubtitleProviderFallback -Port 8997
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/subtitle-provider-locale `
  -BackendLocale -UiLanguage zh_CN -Port 8998
```

## Acceptance evidence

The final Advanced Media run passed 35 assertions and exited normally in
40.6 seconds using the current RelWithDebInfo fixture. Its supervisor returned
exit code 0 without timeout, on an isolated inactive desktop, with no global
input or real clipboard use. Results and native captures are retained in
`build-gacui/artifacts/advanced-media-preferences/`
`gacui-preferences-http-9a485d5a233d4eb1a47497f9041e1f88`.

The scenario exercises generated eight-second 48 kHz PCM / FFV1 media with 200
video frames and a three-line Unicode ASS document. It opens audio via
FFmpegSource and video via LsmasNative, then reopens with the opposite provider
combination. Playback output contains 1,488-frame full buffers and a maximum
queue of three at 31 ms / three buffers; these remain unchanged after Apply.
Next open produces 1,392-frame full buffers and a maximum queue of four at
29 ms / four buffers. Final partial buffers contain 192 and 336 frames,
respectively.

Coverage includes exact five-key Apply, unknown stored values, Cancel bytes,
eight invalid/empty inputs, four accepted spinner bounds, OK process restart,
Restore No/Yes and persistence across Cancel/reopen/restart, plus exact editor
preservation through all preference operations and real media reopen.
The successful screenshots show both provider combos and the complete buffer
editors after scrolling, with no footer overlap. Long unknown labels use the
stock combo's ellipsis; the observed text retains the complete stored value.
Existing native Preferences regression passed 13 assertions in 76.6 seconds;
Audio Playback regression passed 50 assertions in 52.7 seconds. Both used the
final fixture and exited normally without supervisor timeout. Their artifacts
are retained in `build-gacui/artifacts/advanced-media-preferences-regression/`
`gacui-preferences-http-401a1e3f5a3b40ce8a75f905b47c7821` and
`build-gacui/artifacts/advanced-media-audio-playback-regression/`
`gacui-preferences-http-0f615daf21fe4c50bb3cac0f94a4d0a7`.

`AegisubGac` and `gacui-preferences-http-smoke` were built in RelWithDebInfo.
The full `test-aegisub` gate ran 2,866 tests in 287 suites: 2,843 passed,
23 conditional skips, and zero failures. All three changed C++ files completed
clang-tidy with exit code zero and no new owned modernize/performance warnings.
The separate `build-tidy/advanced-media-current` database uses verified current
Visual Studio target settings; it is not a direct CMake database export.
The combined result is `build-gacui/artifacts/advanced-media-acceptance.json`.
