# Sole-media CLI intake (FILE-06 followup)

## Selected contract

This batch adds **one recognized non-Matroska audio/video startup operand** to
existing single-project aggregation. `IsStandaloneMediaStartup` shares the same
extension classifier as `project_input::Build`; there is no second media table,
content sniff, new document owner or independent adoption state machine.

The compatibility boundary is deliberately cardinality-sensitive:

- Sole known video/audio inputs such as Y4M, MP4, WAV and FLAC use `OpenInputs`.
  Provider support, missing files and decode errors remain the media owner's job;
  recognizing an extension does not promise that every provider can open it.
- Sole MKV/MKA keep the established ordinary subtitle-track reader. MKS, ordinary
  text, unknown extensions and standalone timeline text also retain `OpenPath`.
  Container-as-media can still be requested in a multi-input aggregate or drop.
- Multiple operands and every native drop retain the existing first-per-kind
  aggregation, ordered subtitle choice, Main/Secondary destination and staged
  cancellation. This batch does not change their classification or destinations.
- CLI option validation, invocation-relative paths, Unicode/spaces and `--` are
  unchanged. An absent primary document must remain absent during media intake:
  no subtitle history, dirty state, draft, selection or Subtitle MRU adoption.

Startup releases its pending-path reservation only after automation initialization,
then hands the owned list to the existing aggregate. Explicit resource settlement,
competing-input blocking, generation/source checks, cancellation and shutdown keep
one existing owner. Subsequent Open/Recent still use ordinary replacement/adoption.
Media retention during those operations obeys the shared linked-file policy; it
is not a new unconditional preserve-media rule. The native scenario selects Never
linked loading and disables automatic audio-from-video explicitly.

The test-only workflow observer adds audio playback identity/range/progress and
structured video `last_open`. These fields expose existing snapshots; they do not
change normal builds, commands, providers, playback or settings persistence.

## Requirement evidence

New CTest: `gacui_entry_sole_media_http_smoke`, one shared isolated profile,
three application processes, eight ordered cases and sixteen native captures.
All startup operands are actual relative Unicode/space filenames after `--`.

| Requirement | Evidence |
| --- | --- |
| Known singleton media uses the exact normalized resource slot, not a subtitle candidate | `project_input_plan.StandaloneStartupRoutesUnambiguousMediaThroughTheSameResourceSlots` |
| Matroska/text/unknown/lookalike/timeline singleton compatibility | `project_input_plan.StandaloneStartupPreservesMatroskaSubtitleAndOrdinaryReaderCompatibility` |
| Sole video settles an aggregate and draws without a primary renderer | `EntrySoleMediaVideoStartupOwnsAggregateAndDrawsWithoutPrimaryRenderer` |
| Open adopts the complete rich ASS while retaining video under Never-linked policy | `EntrySoleMediaOpenAdoptsCompleteAssAndRetainsVideoWithNeverLinkedPolicy` |
| Dirty history and pending timing survive subtitle Cancel while explicit new video applies | `EntrySoleMediaDirtyDraftCancellationPreservesOwnerWhileReplacingVideo` |
| Recent discard restores the source before normal exit and exact MRU/settings persistence | `EntrySoleMediaRecentDiscardRestoresSourceAndFirstNormalExit` |
| Sole audio starts with empty main owner and previous Subtitle Recent | `EntrySoleMediaAudioStartupRetainsEmptyOwnerAndPersistedSubtitleRecent` |
| Recent adopts the ASS without replacing audio; real playback progresses and stops | `EntrySoleMediaRecentAdoptionRetainsAudioAndActualPlaybackProgresses` |
| Missing video publishes Video/FileNotFound with an activity diagnostic, not a subtitle modal | `EntrySoleMediaMissingVideoPublishesStructuredFailureWithoutSubtitleError` |
| Valid drop recovers, then full subtitle adoption, normal exit and source/backup policy compose | `EntrySoleMediaValidDropRecoversBeforeCompleteSubtitleAdoptionAndNormalExit` |
| Existing ordinary startup compatibility | `gacui_entry_startup_http_smoke`, eight cases and four normal processes |
| Existing sole-container track cancellation and adoption | `gacui_entry_matroska_http_smoke`, nine cases and three normal processes, including `EntryMatroskaStartupTrackCancelRetainsEmptyOwnerAndRecoversAss` and `EntryMatroskaStartupAcceptedTrackAdoptsCompleteExactSource` |

The scenario retains thirteen fresh raw state boundaries, five settled aggregate
jobs, two actual main-HWND drops, two exact native/UIA dirty decisions, full
64-row ASS metadata/extradata/folding and separate Subtitle/Video/Audio MRUs.
Actual audio progress binds one playback ID and exact sample range; it is not a
latency or scheduling measurement. The five original inputs remain byte-identical,
ordinary ASS adoption creates exact original backups, and cancelled replacement
does not create one prematurely. Settings/MRUs are checked after each normal exit.

## Fixed budgets, results and retained failures

Predeclared allowances were new native CTest **3**, workspace CTest **3**, existing
startup **1**, Matroska **1**, full C++ suite **2** and focused planner runs **3**.
The user later explicitly authorized only **one additional unchanged Matroska
CTest**. Used: new native **2/3**, workspace **1/3**, startup **1/1**, Matroska
**2/2**, full C++ **1/2**, focused standalone planner runs **0/3**. The planner
cases executed within the full suite. No unused allowance was spent.

| Execution | Actual outcome |
| --- | --- |
| Full `test-aegisub`, RelWithDebInfo | PASS: 2965 reported, 2943 completed/passed, 22 skipped, zero failures; XML includes both new cases completed |
| `gacui_workspace_smoke` | PASS, 34.1349 s, 61 exact PASS receipts |
| `gacui_entry_startup_http_smoke` | PASS, 38.8694 s, 8 cases / 4 normal exits |
| Matroska 1 | FAIL, 17.3319 s, first case not completed; result-file sharing conflict during screenshot read |
| Sole-media 1 | FAIL, 36.4922 s; worker completed 8 cases / 3 zero exits, but supervisor report validator rejected the capture inventory |
| Sole-media 2, final frozen source | PASS, 32.7572 s, 8 cases / 3 zero exits; supervisor, exact report and decoded image validation passed |
| Authorized unchanged Matroska 2 | PASS, 40.6008 s, 9 cases / 3 zero exits |

Native worker/supervisor/CTest limits stayed **600/610/625 seconds**. Workspace
worker/CTest limits stayed **120/135 seconds**. Full-suite invocation had a
300-second outer bound. Affected trial app and workspace targets built with the
existing configuration. Changed C++ ranges were formatted; clang-tidy ran on the
planner, workspace dispatch, unit TU and main/observation TU. No new
modernize/performance warning was introduced; existing style/header diagnostics
remain, with `clang-analyzer-*` disabled. This is not full analyzer cleanliness.

Sole-media attempt 1 omitted the existing Recent-menu four-capture group twice
from its exact report inventory. The correction accounts for all sixteen captures
and verifies their exact sequence, process, HWND/window identity, popup owner chain,
metadata and decoded BMP/PNG dimensions. It does not filter arbitrary extras or
remove assertions. The actual failed report was replayed offline before attempt 2;
that replay is not native acceptance. A parameter rename also occurred after the
first source freeze, so attempt 1 is not final-source attribution. Final ready
acknowledgement, frozen source, binary anchors and successful execution are linked.

Matroska attempt 1 failed in unchanged `Entry-CaptureImage` opening `capture.result`
with a sharing violation after earlier dirty-content/bookmark/config checks. Its
retained sequence-4 result is successful and the BMP exists, but the first case
completion was not published. The producer closes/checks a temporary result before
atomic rename. The exact conflicting handle/process and timing remain **unknown**;
no speculative retry/sharing-flag fix was added. Capture protocol history originates
in `6134f79ce7`. The authorized unchanged pass is compatibility evidence for that
run, **not** proof that this infrastructure fault was fixed or cannot recur.
Neither failed JUnit report is overwritten or relabelled green; no debugger/dump
was requested for these failures.

Other retained issues include restricted MSBuild worker startup stalls, resolved
by terminating only the identified task-owned trees and rebuilding in approved
host context with node reuse disabled. Logs remain. Pre-execution review caught
wrong disabled-secondary dialog expectations and early terminal completion IDs;
these were corrected before native execution. Read/query/receipt-extraction issues
are retained in the protocol and are not counted as native runs.

## Artifacts, reproduction and limits

- Build/static/protocol logs, protected-ledger patch, source freezes, key binary
  anchors and final raw-directory receipts: `build-gacui/artifacts/sole-media-cli/`.
- CTest JUnit: `build-gacui-preferences-validation/artifacts/sole-media-compatibility-1.xml`,
  `sole-media-native-1.xml`, `sole-media-native-2.xml`, `sole-media-matroska-2.xml`.
  The compatibility report retains one failure alongside its two passes.
- Final native raw directories are indexed in `final-native-receipts.json`;
  original Controls, source snapshots, images, UIA and settings remain in each run.
- Full C++ XML and receipts are `full-cpp.xml` and `full-cpp-receipt.json`.

```powershell
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo `
  -R '^gacui_entry_sole_media_http_smoke$' --no-tests=error --output-on-failure
```

Actual runtime coverage is Windows RelWithDebInfo Automation trial, isolated
inactive desktops, OpenGL and observed 120 DPI. Other providers/formats, non-trial
runtime, default profile, other platforms/DPI, physical Explorer gestures and
sanitizer/leak certification are not certified. This batch added no sole Matroska-as-media flag,
standalone timeline startup, directory traversal, new multi-document owner or
bitmap/embedded-secondary parity is added. Earlier historical contracts/results
remain history rather than being rewritten as tests of this extension.

The later [explicit Matroska-media startup batch](gacui-matroska-media-cli.md)
adds that opt-in without changing the historical results or unflagged behavior.
