# Explicit Matroska-as-media startup (FILE-06 followup)

**Status: implemented and accepted in the bounded repair/entry combination.**
The post-repair explicit Matroska native workflow passed all eight scenarios
with three normal exits. Workspace, ordinary startup, sole-media startup,
unflagged Matroska and full C++ passed in the same authorized round. A media
menu inventory failure was retained and corrected only in the test; its single
separately authorized followup passed. All five original explicit-native
failures remain failed. See [repair evidence](gacui-video-canvas-layout.md).
The original native-5 dynamic trigger is not claimed fully proved.

## Contract and compatibility

The valueless `--media` startup flag accepts exactly one recognized audio/video
operand. It opts MKV into the existing video aggregate slot and MKA into audio:

```powershell
AegisubGac --media -- 'Review clip.mkv'
AegisubGac 'Review sound.mka' --media
```

Recognition is case-insensitive and extension-based, not content sniffing or a
promise of successful decoding. Zero/multiple operands, MKS/text/unknown inputs
and duplicate flags fail with exit 2 before profile creation or UI. Attached
`--media=true` is an unknown option. `--` ends option parsing, so a later
`--media` is a filename. Profile and trial-only automation options remain
independent. Recognized unsupported media reaches its structured provider error,
not a silent fallback to subtitle intake.

`IsStandaloneMediaStartup(path, explicit_media)` reuses the existing classifier;
its default preserves the MKV/MKA ordinary reader exclusion. The request-owned
boolean passes through startup options and the workspace constructor, and is
consumed only for singleton startup dispatch through existing `OpenInputs`.
There is no new reader, document/history owner, preference, resource queue or
sticky mode. Unflagged MKV/MKA retain subtitle-track selection; MKS/text/unknown
retain their ordinary reader boundary. Multiple operands and native drops keep
the established first-per-kind classifier and Main/Secondary choices.

Open/Recent in a flagged-startup session are still ordinary guarded subtitle
replacement/adoption, including track choice, cancellation, backups and MRUs.
Media retention follows linked-file policy. This scenario selects Never and
turns automatic audio-from-video off; it does not promise unconditional retention.

## Requirement evidence and accepted workflow

`gacui_entry_matroska_media_http_smoke` exercises one isolated shared profile
across three normal application lifetimes. The following inventory is asserted
by the scenario. Final post-repair acceptance is recorded below; original failures remain unchanged.

| Requirement | Evidence |
| --- | --- |
| Explicit eligibility preserves default routing and existing resource slots | `project_input_plan.ExplicitMediaStartupOptsMatroskaIntoExistingSlotsWithoutChangingTheDefault` |
| CLI errors precede profile/UI, including flag/cardinality/terminator rules | `EntryMatroskaMediaCliRejectsInvalidIntentBeforeProfileOrWindow` |
| Actual startup video draw with empty primary document/history/MRU | `EntryMatroskaMediaExplicitVideoDrawsWithEmptyPrimaryOwner` |
| Ordinary track cancellation preserves empty primary and accepted video | `EntryMatroskaMediaOrdinaryTrackCancelRetainsEmptyOwnerAndVideo` |
| Supported track adopts complete ASS and retains accepted video | `EntryMatroskaMediaOrdinaryTrackChoiceAdoptsCompleteSourceAndRetainsVideo` |
| Dirty contents/history/timing survive Cancel while independent audio applies | `EntryMatroskaMediaDirtyTimingCancelAppliesIndependentAudioBeforeNormalExit` |
| Explicit MKA uses only audio and preserves Subtitle Recent | `EntryMatroskaMediaExplicitAudioRetainsEmptyOwnerAndSubtitleRecent` |
| Rich ASS Open/Recent retain audio and persist settings/MRUs on normal exit | `EntryMatroskaMediaOpenAndRecentRetainAudioBeforeNormalExit` |
| Subtitle-only flagged MKV fails as Video/NotSupported, then native drop recovers without subtitle adoption | `EntryMatroskaMediaNoVideoFailureRecoversWithoutSubtitleAdoptionAndExits` |
| Ordinary startup, unflagged Matroska and prior singleton media remain compatible | `gacui_entry_startup_http_smoke`, `gacui_entry_matroska_http_smoke`, `gacui_entry_sole_media_http_smoke` |

The complete workflow checks independent four-event embedded ASS and 64-row
rich ASS oracles, typed unique row IDs and extradata, pending timing and undo,
actual source/open/draw identities and geometry, separate Subtitle/Video/Audio
MRUs, original bytes and eligible backups. Its intended inventory is eight CLI
rejection subprocesses, eleven state boundaries, five aggregate jobs, two native
drops, two track modals, two native/UIA dirty decisions, thirteen capture receipts
and three normal exits. Case completion follows terminal/settings/source checks.

The MKA fixture is a committed audio/video container copied to an MKA filename;
it proves only the requested audio slot is adopted, with normalized 48000 Hz /
96000 samples. Independent audio is the dirty-cancel discriminator: opening new
video can legitimately add a missing color-matrix script property to embedded
ASS. That policy is not disabled to satisfy preservation assertions. The prior
sole-media batch covers cancellation plus new video on a matching-matrix source.

## Existing helper correction and test boundaries

The first compatibility run exposed an existing `Mkv-ImportReadiness` defect
introduced by `8d1f519e61ff8a5c05277dc80dad60e2ee570c7a` (`gacui: Import Matroska
text through guarded adoption`). The retained sequence-14 snapshot contains the
complete newly adopted four-row source and idle loader, but old draft/disabled
editor fields/MRU. Loader idle precedes completion, and model adoption precedes
editor draft retirement, fields/mode refresh and MRU publication.

The helper now waits an unpinned old draft within the unchanged 20-second
budget, after checking full content, typed unique row IDs and unmodified state.
Final fields/mode/MRU/native binding and pinned identity remain strict. A draft
reappearing after pinning still fails. Actual failed-state replay reproduced the
old rejection; corrected offline checks also reject duplicate rows and pinned
draft regression. Authorized unflagged Matroska compatibility then passed.

New-native run 1 corrected only its test oracle: container intake uses Exact
mode 1 and `0:00:07.500`, not ASS centiseconds. Offline replay accepts the actual
snapshot and rejects wrong mode/precision. No product mode or deadline changed.

Run 2 observed a settled Video/NotSupported state before the matching Controls
activity diagnostic. Controls 118 lacks it; 119 exposes it. The final local wait
joins provider settlement and actual Controls publication within the original
20 seconds. The provider manager publishes an aggregate unsupported-format
message, not its inner `no video tracks found` exception. Assertions retain the
structured status, exact equality with `open_error`, manager path/message and
visible diagnostic control. `SoleMedia-VisibleError` checks full semantic text
and node/ancestor containment, not every multiline glyph's pixel-level fit.

Run 4's worker completed, but the supervisor did not import the folding module
needed transitively by `Mkv-Ass` / `Folding-RequireField`. The initial dependency
review missed it. Only the supervisor import was added. Fresh-process offline
replay first reproduces the missing-command failure, then executes the corrected
actual supervisor branch against the complete retained report, all thirteen
BMP/PNG pairs, settings and backups. This offline pass never rewrites raw CTest.

## Bounded execution and retained failures

Original maxima: new native 3; existing startup, sole-media and unflagged
Matroska 1 each; workspace 2; full C++ 2. The user separately authorized one
extra unflagged Matroska run and two extra new-native runs. Actual consumption:
new native **5/5**, unflagged Matroska **2/2**, startup **1/1**, sole-media **1/1**,
workspace **1/2**, full C++ **1/2**. Worker/supervisor/CTest remain 600/610/625
seconds; workspace remains 120/135 seconds; full C++ has a 300-second outer limit.

| Gate / execution | Actual result |
| --- | --- |
| Full `test-aegisub` | Passed: 2966 reported, 2944 completed, 22 skipped, zero failures, including the new planner case |
| Workspace | Passed, 64.1901 seconds, 61 raw passing checks |
| Startup / prior sole-media | Passed, 51.9305 / 48.9795 seconds |
| Unflagged Matroska 1 | Failed, 27.947 seconds, premature draft rejection |
| Authorized unflagged Matroska 2 | Passed, 43.86 seconds; original combined failed JUnit retained |
| New native 1 | Failed, 37.19 seconds, four completed cases, incorrect timing oracle |
| New native 2 | Failed, 33.95 seconds, seven completed cases / two normal exits, diagnostic publication oracle |
| New native 3 | Failed, 48.72 seconds, disk full / incomplete evidence; functional completion unknown |
| Authorized new native 4 | CTest failed, 37.48 seconds, missing supervisor helper import; worker completed eight cases / three zero exits |
| Authorized new native 5 | Failed, 61.33 seconds, three completed cases / no completed normal exit; actual drawn-video geometry did not settle after track adoption |
| Trial / non-trial builds | Passed; non-trial GUI runtime not exercised |
| Changed C++ static checks | Exit zero, zero new modernize/performance warnings; existing diagnostics retained, clang-analyzer checks disabled |

Run 3's `result.json` is truncated at 4096 bytes, and some Controls/stack files
are empty. The final report-write disk failure can mask an earlier exception;
no completed-case or exit count is inferred. Earlier console inference about
one-byte grid JSON was incorrect: the smallest retained grid JSON is 27417 bytes.
Space reclamation cannot recover missing evidence. Original bytes stay intact.

Run 4 has eight ordered cases, eight CLI probes, eleven boundaries, five jobs,
thirteen captures, five source receipts, three zero exits and two normally
completed UIA requests. The process supervisor recorded worker zero/no timeout,
but original CTest remains failed at report validation.

Run 5 passed the CLI, initial empty-owner video and ordinary-track cancellation
cases. Complete ASS model adoption then passed before the draw-geometry wait.
Across 221 retained observations (sequences 9 through 229), the frame is drawn,
subtitles ready, pending flags clear and upload/draw revisions equal. Nevertheless,
the display alternates **324x210** (111 samples) and **304x230** (110 samples),
while the ancestor intersection is **304x210**. The raw Controls ancestor chain
corroborates the disagreement. Run 4 had an unclipped 324x230 display at the same
adoption boundary. This is not certified as a transient wait or harmless test
assumption; there is no tolerance, wider deadline, assertion removal or rerun.
Read-only source audit confirms a feedback path: the scroll container's cached
bounds callback calls `VideoWindow::RefreshCanvasSize`, which uses the current
view size as a content minimum; vendor `SetPreferredMinSize` invalidates layout,
while automatic scrollbars select visibility from content versus viewport sizes.
The container uses neither ExtendToFull dimension and hides unused scrollbars.
This is a strong candidate mechanism, not a proven root cause or repair.

The specific `GetGlobalBounds`, `GetCachedBounds` and `GetViewSize` getters read
cached geometry without layout writes; direct getter-induced relayout is not
supported by the inspected source. Controls request 604 independently shows a
304x230 viewport ancestor containing a 324x210 display, with a 20-pixel vertical
scrollbar. The oscillation therefore exists in retained cached allocations, not
just a mismatched workflow snapshot. Actual visible flicker and its triggering
event are not proved by these observations.

The application callback/sizing formula dates to
`27e545f684ef01f6939e03fe2c817388faf6c234`
(`gacui: Size docked video with scrolling and fit detached frames`). This is
candidate history only: no before/after runtime comparison or debugger evidence
yet proves an introducing-defect commit. The `--media` batch does not modify
those sizing paths. At that pre-repair checkpoint no layout change had been made; establish ownership and
causality before choosing a repair, following the shared-bug exp-first policy
if that ownership is confirmed. Further native validation requires a newly
agreed bounded allowance, not an unchanged sixth attempt.

## Evidence, storage and limits

Protocol, source freezes, three key EXE anchors, build/static/full-C++ receipts,
offline replays and geometry extraction are in
`build-gacui/artifacts/matroska-media-cli/`. Original CTest JUnit files are under
`build-gacui-preferences-validation/artifacts/`; original native directories are
under its `entry-matroska-media/` subdirectory. All five failures remain retained.
The failed fifth JUnit is `matroska-media-native-5.xml`; extracted geometry is
`native5-geometry-receipt.json`. Those historical results do not substitute for the separately authorized post-repair round.

Ended evidence directories and unused non-trial PDBs were transparently compressed
in place; failed/denied compression logs remain. The later user-requested cleanup
deleted 127 regenerable ILK link caches, not EXE/PDB/source/results/debug evidence.
No native allowance was spent on cleanup. Run 5 had more than 2 GiB reserve,
unchanged product/scenario/EXEs and only the reviewed supervisor import change.
A task-document working copy was subsequently found empty after the disk-full
period; this document is recovered from retained evidence and previously reviewed
text, not by reconstructing or overwriting raw failure files.

Runtime scope: Windows RelWithDebInfo Automation trial, isolated inactive desktop,
OpenGL, observed 120 DPI. Other platforms/DPI, full non-trial GUI execution,
every codec/container variant, default-profile runtime, physical Explorer gestures,
sanitizer/leak certification and complete diagnostic glyph-fit are not implied.
The prior capture-file sharing fault remains independent with unknown handle
origin; no speculative sharing workaround is added. Typed resource overrides,
multiple explicit-media operands, standalone timeline, recursive directories,
new document ownership and full bitmap/embedded-secondary parity are non-goals.
## Final post-repair combination

The separately bounded round ran each selected target once, retaining all
original assertions and deadlines. `gacui_entry_matroska_media_http_smoke` passed
in 31.6854 seconds: eight assertions, three zero-exit launches, all terminal
settings/source checks and strict drawn-video ancestor geometry. In particular,
`EntryMatroskaMediaOrdinaryTrackChoiceAdoptsCompleteSourceAndRetainsVideo` passed
on the repaired canvas owner. Unflagged Matroska passed in 38.9725 seconds
(nine scenarios, three exits), sole-media in 32.9593 seconds (eight, three),
startup in 36.3787 seconds (eight, four), and workspace in 32.9773 seconds.
Full C++ passed: 2966 reported, 2944 completed, 22 skipped, zero failures,
including `project_input_plan.ExplicitMediaStartupOptsMatroskaIntoExistingSlotsWithoutChangingTheDefault`.

The same round's media-commands CTest failed after both video-sizing stages at
an existing inventory assumption: focus-routed text buttons introduced in
`7052bef9cba1fe0f8915ad6496c9bc445939794a` were not recognized by the test's
editor/media maps. Its raw failure remains retained. The user authorized a
minimal test-owner correction and one media-only followup, which passed in
32.0042 seconds (25 named stages). No product changes, timeout extension or
rerun of the other passed targets followed the round. The source freeze and app/
workspace binary anchors stayed fixed; only the corrected test was rebuilt.

Final raw XML, reports, build/static logs and receipts are under
`build-gacui/artifacts/video-layout-diagnosis/post-repair-round1/`.
This acceptance is configuration- and workflow-bound, not paired red/green proof
of the source-cycle hypothesis or certification of every possible layout size.