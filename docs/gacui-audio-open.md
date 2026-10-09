# Audio opening entry points

The XML Audio menu now exposes the existing wx commands for opening audio from
accepted video, 2h30 blank audio and 2h30 noise audio. From-video requires an
accepted audio-bearing provider and uses its path, not an unaccepted candidate.
All three reuse AudioWindow/session cancellation, choices and configured provider
selection. No extra dialog, worker, giant generated audio file or ZIP dependency
is introduced.

The debug commands use the exact wx `dummy-audio:` schemes: mono signed16,
44100Hz, 396900000 samples. Dummy data is produced on demand. From-video performs
actual audio track selection without another file picker; cancelled selection
retains the accepted source.

Native producer: `tests/smoke/run-gacui-windows-automation-smoke.ps1`, HTTP scenario
`audio-open`; optional CTest `gacui_audio_open_http_smoke`. It reuses tracked
`tests/fixtures/media-workflow/multitrack.mkv` and produces
`audio-open-critical-results.json`, request/state records and native BMPs.

Accepted artifact:
`build-gacui/artifacts/gacui-automation-audio-open-http-10e2cb19bd804009b4cf505302200f75`.

Coverage includes disabled/enabled native menu states, nontrivial timing draft,
blank/noise metadata and actual visible waveform payload, playback replacement,
file-picker Cancel, real video/audio ordinal 1, audio choice Cancel/retry,
retained video generation, video Close keeping audio, no-audio Dummy capability
and real-to-blank replacement without stale waveform.

Playback uses the production source factory and a quiet provider-consuming sink,
not a mock source or sound device. Exactly three bounded first/middle/end blocks
read 3072 actual samples. Silence is zero, requested start/count are independently
11025/209475, ownership remains on the worker, and replacement increases Stop
without unauthorized extra reads. Audio hardware output is deliberately untested.

Skia observations read valid viewport-visible ContentData tiles with matching
source and viewport generations. Missing tiles are not synthesized silence.
UNORM16 silence is exactly 32768; signed noise has independently expected endpoint
bounds 27768 through 37767. The legacy float branch retains its distinct exact
representation. Earlier disabled-control and wrong-observation-channel failures
are preserved, not counted as passing source/playback evidence.

The native gate/full C++ records and ownership limits are shared with
`docs/gacui-associated-media.md`. Visual evidence concerns current menu/choice/
workspace compositions, not all DPI/monitor placement or production sound output.
