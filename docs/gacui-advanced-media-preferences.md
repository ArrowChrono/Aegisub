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

Apply persists the pending form without closing it; OK applies and closes.
Cancel discards changes that have not been applied. Confirmed Restore Defaults
uses the existing OptionValue defaults and persists immediately, so subsequent
Cancel does not undo it. Existing media and editor drafts are retained during
these Preferences operations. Applying a provider or buffer preference does not
replace the loaded media or restart its player.

A stored provider absent from the current choices remains visible verbatim and
is preserved until the user chooses a registered entry. Opening Preferences or
applying an unrelated option does not silently select another provider. Empty
or invalid numeric input remains pending and blocks Apply/OK; it is not clamped.
The buffer editors and their save/reset scope are enabled only when the target
includes DirectSound or XAudio2.

The current Gac subtitle preview requires the libass premultiplied overlay
contract. Subtitles provider stays outside this increment. The video renderer
selector now follows the [composited renderer contract](gacui-video-renderer-preferences.md).
PortAudio/OSS device editors also remain outside the current Gac build's scope;
no device names or unavailable backends are fabricated. Provider-specific
conversion, decoding and cache options are separate follow-up work.

## Reproduce

Run from the repository root with the existing RelWithDebInfo Gac build:

```powershell
cmake --build build-gacui --config RelWithDebInfo --target gacui-preferences-http-smoke --parallel
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui/RelWithDebInfo/gacui-preferences-http-smoke.exe `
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