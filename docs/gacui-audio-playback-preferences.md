# GacUI audio playback preferences

Preferences → Audio edits five existing options in the Preferences transaction:

| Control | Option | Limits / default |
| --- | --- | --- |
| Playback length before selection | `Audio/Play/Section/Before` | 0–36000 ms / 500 ms |
| Playback length after selection | `Audio/Play/Section/After` | 0–36000 ms / 500 ms |
| Playback length at selection beginning | `Audio/Play/Section/Begin` | 0–36000 ms / 500 ms |
| Playback length at selection end | `Audio/Play/Section/End` | 0–36000 ms / 500 ms |
| Play audio when stepping in video | `Audio/Plays When Stepping Video` | false |

Apply writes validated values without closing the dialog. OK applies and closes;
Cancel discards only unapplied edits. Restore asks for confirmation, immediately
writes defaults, and replaces the pending form; cancelling the dialog afterwards
does not undo a confirmed Restore. All five values use the existing configuration
store and survive a fresh process.

## Playback consumers

The wx selection commands were introduced with configurable lengths in commit
`026afaa0bb`. Both UIs use `audio_playback_section.h`. Each section command reads
its current option when invoked, so Apply affects the next audition immediately.
GacUI uses the timing draft represented by the waveform range. Begin and End are
limited to the selected range. Before and After can extend outside the selection;
GacUI clips them to the loaded audio source. wx passes the requested interval to
its player; AudioProvider::GetAudioChecked fills the portions outside the source
with silence. A zero or empty GacUI interval does not
start playback. Audition does not commit subtitle text, metadata, or timing drafts.

Single-frame Next and Previous commands and video buttons use the shared
`SteppedFrame` policy. For target frame n, Next auditions the interval from n−1 to
n; Previous auditions n to n+1. Times come from the active video timecodes. The
step toggle is read on each command. General seeks, the seek slider, and jumps do
not audition. Stepping at an unavailable boundary is disabled. Loading video and
modal operations block the step command; loading audio permits a ready-video step
without audition. Audio audition requires loaded audio and a valid timing range.

## Reproduce the real media E2E

Run from the repository root using an existing RelWithDebInfo GacUI build:

```powershell
cmake --build build-gacui --config RelWithDebInfo --target gacui-preferences-http-smoke --parallel
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/audio-playback-preferences `
  -AudioPlayback -Port 8937
```

Use the configured Visual Studio CMake executable when CMake is not in PATH.
The scenario requires FFmpeg in PATH and a usable XAudio2 output device. It
creates an isolated profile and desktop, generates an eight-second 25 fps FFV1
video and a 48 kHz non-silent PCM WAV, and verifies the WAV sample format, count,
and positive/negative PCM values. It uses the actual providers and audio player.

The scenario has a finite supervisor deadline and five-second state waits.
Artifacts include the generated media and generation log, profile and saved
configuration snapshots, exact request/response records, named assertion states,
playback sample-range/progress JSONL, natural-completion states with exact end
sample positions, synchronous real-opening guard records,
renderer screenshots, normal-exit evidence, and a structured `result.json`.
Loading guards start a real asynchronous open and immediately dispatch commands
in the same GUI callback, before the queued completion can run. This records the
real loading state without a fake provider or player or timing-dependent sleeps.
