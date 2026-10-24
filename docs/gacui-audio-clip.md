# GacUI selected audio clip export

## Contract and entry point

The Audio menu exposes the existing `audio/save/clip` command, **Create audio
clip**. It is enabled with an accepted audio source, no source replacement in
progress, at least one selected subtitle row, and no accepted export still
running. It uses the same command identity for menus, hotkeys and automation.

The command snapshots the earliest applied `Start` and latest applied `End` of
all selected rows. Nonselected rows, the active row alone, timing drafts and the
waveform audition selection do not redefine that range. The save dialog uses a
WAV extension and overwrite confirmation. Cancel submits no work. If the audio
source is closed, replaced or starts opening while the dialog is active, its
old source generation cannot authorize a subsequent export.

`AudioSession::SaveClip` copies the path, millisecond bounds and accepted source
generation into one in-flight request. `ClipExportSnapshot` exposes request ID,
source generation/path, output path, bounds and `NotStarted`, `Running`,
`Completed` or `Failed`. Export status is independent of playback/open status;
failure does not mutate the subtitle document or retire healthy media/player
state. The existing activity row displays progress, completion or failure.

## Ownership and terminal ordering

The UI never borrows the provider or calls the writer. The existing owned audio
worker invokes `agi::SaveAudioClip`; no second worker or generic job service is
introduced. The worker resolves the request's exact generation against its
accepted source or its already UI-accepted candidate, before processing source
retirement or replacement from the same work batch. It cannot silently export
from whichever source happens to be current later.

An accepted export is not cancellable. Source replacement is queued behind it.
Close immediately clears the UI media state but retains the accepted export;
its provider is retired only after the writer completes or reports failure.
Shutdown stops accepting new work, drains an accepted export and joins the
worker before source destruction. It then retains the terminal export result
without publishing callbacks to the retired UI. Stop observation and pending-work
extraction occur under the same mutex. A batch which did not observe shutdown
cannot exit on a later stop request: it must extract the following batch, which
contains any accepted export queued before shutdown. A native read or filesystem
write can delay queued playback controls, close and shutdown; this is not a
hard-latency guarantee.

The writer remains the shared wx/core implementation. Its independent rounded
start/end sample indices, EOF clipping, PCM/float encoding and checked-read
contract are not reimplemented. At 44.1 kHz `[1,2)` milliseconds exports samples
45 through 88 (44 samples); this differs from audition's separate rounding of
start and duration. Empty/out-of-source ranges retain the shared writer's
empty-WAV behavior. The shared writer already uses `agi::io::Save` and explicit
`Close`/`Cancel`; this frontend preserves that existing commit/cancel behavior
and adds no new atomicity, durability or output rollback contract.

## Verification matrix

The behavior-first additions to `tests/smoke/gacui_audio_smoke.cpp` use the
existing bounded process fixture, injected silent player and worker-owned
provider. WAV verification checks all 44 header bytes by fields/identifiers,
exact frame count/file length and every PCM sample, rather than file existence
or duration alone. Resource paths are fixture-relative.

| Requirement | Exact check |
| --- | --- |
| Shared endpoint rounding, synchronous request/source identity, invalid and duplicate request rejection | `AudioClipExportUsesExactSharedWavEndpointRoundingAndIdentity` |
| Checked-read and unwritable-destination errors are terminal; accepted media remains playable | `AudioClipExportReportsReadAndWriteFailuresWithoutRetiringMedia` |
| A gated accepted export finishes from the old source before a differently sampled source replaces it | `AudioClipExportKeepsAcceptedSourceAcrossReplacement` |
| Close keeps accepted export/provider alive but never resurrects UI media | `AudioClipExportCompletesAcceptedWorkBeforeCloseRetiresSource` |
| Shutdown drains accepted work, retires provider/player and suppresses late callbacks | `AudioClipExportShutdownDrainsAcceptedWorkWithoutUiCallbacks` |
| Real workspace command uses nonadjacent selected applied bounds, ignores draft, cancels dialog/stale generation and preserves document state | `AudioWorkspaceClipCommandUsesSelectedAppliedBoundsAndCancelsStaleDialogs` |

Review identified an initially unprotected interleaving between extracting a
batch without export and observing a later stop request. That candidate could
drop a newly accepted pending export. The mutex-bound stop observation fixes
this source-level interleaving. It has not been deterministically reproduced
dynamically; the shutdown behavior check does not claim to kill every earlier
race. No product-only test hook, sleeps or unbounded retries were introduced.

## Current offline validation

At base `a9c003dff` plus this feature, Windows x64 RelWithDebInfo, wx/GacUI,
CSRI, tests and smoke enabled, automation trial disabled:

- `AegisubGac`, `gacui-audio-smoke` and `gtest-run` built successfully in one
  bounded run: exit 0, 2137.512 seconds against a 3600-second limit.
- The additional exact media-menu position assertion compiled and linked in
  `gacui-media-commands-smoke`: exit 0, 29.454 seconds / 600 seconds.
- One full console `gtest-run` invocation completed in normal user context:
  exit 0, 39.951 seconds / 180 seconds including fixture setup. The actual XML
  contains 2838 tests in 281 suites: 2809 passed, 29 skipped, zero failures.
  Skips are Avisynth (3), compressed Lsmas cache fixtures (12), ASS drawing (11),
  and one each in `lsmas_provider_common`, `native_library`, and
  `video_renderer_placebo_runtime`. They are not claimed as covered.
- The shared writer checks include
  `lagi_audio.save_audio_clip_commits_complete_multichunk_pcm_over_existing_file`,
  `lagi_audio.save_audio_clip_reports_commit_failure_and_cleans_temporary_wave`,
  `lagi_audio.save_audio_clip_rejects_unready_ram_cache_without_replacing_destination`,
  and the four `FirstAndLateRead/AudioExportDecodeFailureTest.abort_preserves_destination_and_removes_partial_wave`
  parameter cases. They passed without changing the shared implementation.
- CSRI's x64 test prerequisite was explicitly staged from the coordinator's
  authorized read-only source, with one expected binary fingerprint checked;
  this is test deployment evidence, not a new product packaging claim.
- Initial configure failed because RagBag's external include path was absent;
  that failure is retained. The corrected configure and independent Ninja
  compile-database configure completed.
- Full-configuration `clang-tidy` completed once for all six changed translation
  units, including the media-menu fixture, with exit 0 and no 300-second timeout.
  Durations were 19.813, 10.047, 16.750, 17.360, 42.015 and 121.063 seconds.
  All actual generated include owners came from this build. The changed-file
  modernize/performance diagnostic inventory is zero; shared-header and
  readability warnings are retained, not claimed warning-clean.

## Private-desktop acceptance

The first authorized native run passed all **14 checks** (the eight existing
checks plus the six named above), exactly once and in order. The existing
runner used a private desktop and isolated profile with no global input:
worker exit 0, no timeout, 3579.6 ms supervisor duration and 4.083 seconds outer
receipt, against the original 120/135-second limits. No retry was used.
The executable fingerprint and receipt are retained under
`build-dir/artifacts/audio-clip/key-binaries.json` and `native-01.result.json`.
The complete run is
`native-01/gacui-audio-2cbad994461045f481fb3310666f88c9` under that artifact root.

A separate readback of the retained WAV files confirmed exact PCM and declared
sample rates for fractional (44 frames), replacement-source (3969), close
(3264), shutdown/EOF (44) and selected-subtitle (6240) outputs. The checked
half-open sample boundaries are preserved in `native-01.wav-oracle.json`.
An authorized process inventory found no remaining owned audio process. The
first sandboxed process query was denied and was not treated as a zero count.

This demonstrates the declared audio session and workspace-command workflow,
not real audio-device output or a deterministically reproduced scheduler race.
The broader media-menu smoke only compiled/linked in this branch; its runtime
and the cross-feature shared-profile/document workflow belong to integration
acceptance. No claim is made for those unrun combinations or other platforms.

Records are under `build-dir/artifacts/audio-clip`: `build-01.*`,
`build-media-01.*`, `full-suite-01.*`, `csri-stage.json`, and configure receipts.
The later media-test-only hunk is recorded separately from the original build
source patch. The original strict smoke runner now requires all six new checks
in addition to its eight existing checks, exactly once and in order.

The normal targets are `AegisubGac`,
`gacui-audio-smoke` and `test-aegisub`; the related CTest is
`gacui_audio_smoke`. Native execution requires the coordinating task's run
budget. Full-suite and combined-workflow evidence must be tied to the exact
accepted source/build configuration; older audio results do not validate this
increment. Linux/macOS and audible output remain outside this Windows fixture.
