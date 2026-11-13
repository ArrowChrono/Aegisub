# Single-project startup and drop aggregation (FILE-06)

## Contract and inventory boundary

The selected completion contract is wx-style **one project**, not multiple main
subtitle documents. Startup accepts zero or more positional inputs; native drops
use the same workspace owner. A sole recognized non-Matroska audio/video operand
now uses that aggregate resource owner. Unflagged sole MKV/MKA keep ordinary subtitle-track
selection, and MKS/text/unknown/timeline inputs keep ordinary main-subtitle intake
(including TXT options and reader-owned errors). Multiple startup operands and
every drop cardinality retain project classification. See the separately scoped
[sole-media CLI batch](gacui-sole-media-cli.md) for its composition and limits.
The explicit [`--media` startup mode](gacui-matroska-media-cli.md) additionally
opts one recognized MKV/MKA operand into media aggregation without changing
the unflagged track-reader contract; it rejects non-media and multiple operands.
`--`, invocation-relative paths, Unicode, spaces,
ordered duplicates and option validation remain explicit. Directory traversal
and multi-document/session creation are independent product capabilities, not
implicit requirements of wx `Project::LoadList`.

The source comparison is `gui_wx_runtime_entry_host.cpp`'s argv forwarding,
`Project::LoadList`'s first-per-kind resource aggregation, and `frame_main.cpp`'s
main/secondary destination and staged cancellation. The previous
[file-drop batch](gacui-file-drop.md) remains historical evidence, not a claim
that startup still rejects a second operand.

## Classification and ownership

`project_input::Build` owns normalized absolute lexical paths without accessing
active document/media owners. Known video/audio extensions choose the first
input of each kind; MKV is video and MKA is audio. The new table recognizes
`.webm` and `.wmv` independently rather than copying the old wx adjacent-literal
error. TXT/LOG identification reads at most 4 KiB and recognizes established
ASCII/BOM timecode/keyframe headers through existing conversion helpers. It does
not parse the file body or mutate a live timeline. Unrecognized, missing,
malformed-prefix and unsupported inputs remain ordinary subtitle candidates;
the selected reader owns their errors. Later recognized media/timeline inputs
do not become subtitle candidates.

Multiple subtitle candidates retain their order and duplicates and share the
existing owned filename-first one-of-N chooser. Full paths remain separate from
labels and accepted indices. With secondary subtitles disabled, the destination
is Main. With the existing secondary-subtitle option enabled, a request-local
Main/Secondary destination choice precedes any main dirty decision or reader.
No destination choice becomes a remembered override for later requests.

## Shared reader and staged outcomes

Main input retains ordinary dirty Save/Discard/Cancel, TXT options, MicroDVD FPS,
worker/runner, eligible original backup, adoption, history and Subtitle MRU.
Secondary input shares owned options/FPS/reader preparation but skips main dirty
confirmation, backup, adoption, history and MRU. Its successful result is owned
read-only data, not a second editable main document.

The terminal reader seam distinguishes Completed, Cancelled, Failed and Stale,
settles once for a live host, and suppresses publication after destruction.
Stale requests cannot apply media to a new owner. Expected subtitle failure or
candidate/destination/dirty/options cancellation skips that subtitle slot while
independent explicit media continues, matching wx's staged semantics. This is
not all-or-nothing rollback of already accepted resources.

MicroDVD prepares its owned FPS from the **pre-intake current video**, before a
later aggregate video opens, following wx's subtitle-first ordering. 'From video'
therefore does not refer to a not-yet-opened file in the same request.

## Resource settlement and secondary presentation

Explicit slots merge into the existing associated-file owner. They override
linked metadata and are honored even when automatic linked-file loading is off.
A declined linked-file prompt does not discard explicit slots. The matching
accepted video open precedes timecodes/keyframes; explicit audio takes precedence
over automatic audio-from-video, including when it is already the current audio.
An unsuccessful new explicit video preserves the previous accepted source and
skips its dependent timeline inputs; independent explicit audio still proceeds.

The aggregate reservation blocks competing startup/drop/Open/Recent/commands
without replay. Its own post-open property and automatic scene-change work can
progress through that reservation while still respecting real local modal,
automation, startup and video-dialog gates. Completion is the actual associated
resource terminal boundary, not merely `loading == false` or FIFO queue order.

A secondary result is retained privately until resource settlement. A failed
explicit video discards that pending result rather than binding it to the old
video. An accepted secondary source has its own VideoSession and compositor
surface in an XML-described strip that moves with detached video. Main rendering
is never replaced by secondary `SetSubtitles`. This first implementation decodes
the accepted video independently; it does not claim zero duplicate decoding cost.

Secondary readiness binds owned subtitle revision, accepted main video source
and open identity, timing and actual main displayed frame to the secondary
upload/draw acknowledgement. Pending replacement, close, hide and destruction
retire stale work. Accepted multi-track choices are owned and replayed only
against exact matching requests, not a default track or a second UI guess.

## Acceptance protocol

Tests precede their corresponding classifier, editor, aggregate and secondary
implementation. The predeclared allowance for this request is at most three
complete native cycles (startup, historical file-drop and new aggregate CTests),
four directed component cycles and two complete C++ custom-target executions.
The directed cycle includes editor/workspace/video/video-session suites. Native
worker/supervisor/CTest limits remain 600/610/625 seconds per test, one attempt;
component deadlines are unchanged. No allowance is reset by a changed label or
by narrowing a rerun. All failures and intermediate source-bound results remain
retained. Exhaustion requires explicit authorization.

**FILE-06 is complete for the selected ordinary-text, single-project contract.**
Current merged-tree acceptance is established by the final separately authorized
four-test run below, together with the unchanged three passing component suites
and full C++ suite. Earlier pre-merge passes remain attributed to their original
binaries; the source reconciliation, explicit stop, resumed failures and every
consumed allowance are retained as history, not rewritten as one green attempt.

The pre-merge-binary directed component cycle (4/4) passed all four exact CTests:
`gacui_workspace_smoke` (60 PASS receipts), `gacui_editor_smoke` (126),
`gacui_video_session_smoke` (26), and `gacui_video_default_smoke` (17).
The complete C++ custom target passed 2,941 tests with 22 existing skips out of
2,963 discovered tests. Trial/non-trial final application builds and scoped
clang-tidy completed; no new modernize/performance diagnostics remain.

Native cycle 3/3 passed `gacui_entry_startup_http_smoke` and
`gacui_file_drop_http_smoke`, but `gacui_project_input_http_smoke` failed at the
initial cancelled-subtitle/media-only state: its helper incorrectly required
subtitle-renderer readiness even though no primary subtitle document existed.
Fresh raw samples show exact video/audio/timecodes/keyframes, matching times and
keys, an idle aggregate, no pending frame, and an actual current-frame draw.
No-primary rendering legitimately reports `subtitles_ready == false`. This is
not a passed aggregate workflow; all later scenarios still require execution.
The native allowance is exhausted. Any additional run requires authorization;
the frozen helper correction retains explicit empty-owner assertions, later
positive readiness assertions, all scene inventory and original deadlines.
Offline replay accepts the actual retained empty-owner state only with the
explicit switch; twelve synthetic checks pin the readiness split and reject
owner mutations. These offline checks are not a native pass and do not certify
the later scenes. Product code and the already-passing binaries are unchanged.

Component failures are retained rather than replaced: cycle 1 exposed a raw-WAV
versus normalized-provider oracle and a missing profile-directory owner; cycle 2
reached an incorrect generic-error-callback expectation for structured video-open
failure; cycle 3 reached the inherited unavailable-secondary toolbar assertion.
The final test verifies actual enabled/configured show-hide-show and independent
draw/source/primary invariants, rather than deleting that assertion. Independent
source review also found and closed fresh aggregate admission during an ordinary
subtitle worker, with a tests-first reservation/no-replay witness.

Retained runs live under the build artifacts: the first native cycle selected
only file-drop/project-input because its regex omitted the actual
`gacui_entry_startup_http_smoke` name; it still consumes one complete allowance.
Both failed before a shown main. The second cycle ran all three and captured
matching CDB dumps: the new post-open busy query was reached by synchronous
`BindVisualTools` refresh before `AutomationSession` construction. The owning
query now treats that real preconstruction state as no active automation work;
no exception is swallowed and no startup-wide barrier is introduced. These
failures are not replaced by subsequent results.

## Deliberate limits outside FILE-06 ordinary text intake

This is supported project intake, not full VIDEO-05 parity. The secondary-source
increment adds current-script following, external text and selected bitmap /
Matroska sources; its implementation and remaining limits are recorded in the
[secondary-source scope](gacui-secondary-sources.md). GUI acceptance remains partial; that document records the verified cases and the existing workspace/media failures.
Native message-level drop does not certify a physical Explorer drag gesture.
Arbitrary long-label full-detail UI, multi-DPI, Linux/macOS and sanitizers need
separate verification. These limits must not be described as implemented
behavior.

Static test-quality review distinguishes additional verification limits: UTF-8
BOM/UTF-16LE are executed classifier fixtures; UTF-16BE/UTF-32 branches are source
reviewed only. The YUV workspace fixture does not advertise a real pending
automatic scene-change job, so enabling that option does not certify its pending
gate. The subsequent [detached/lifecycle acceptance](gacui-detached-secondary-lifecycle.md)
executes live pending-secondary Resources teardown through a cooperative factory
gate; private pending-document expiry itself remains source-reviewed. Ordinary
shutdown and pre-show pending-startup destruction have separate component tests.

### Authorized project-only follow-ups

The user authorized one additional complete aggregate CTest only, without
rerunning the two passing native suites or components. It failed after 83.50
seconds, eight case receipts, thirteen settled jobs and the first normal process
exit. Independent secondary glyphs, primary draft/source preservation and failed
video/timeline isolation were reached, but the second-process TXT stage was not
accepted by the test's inherited clean/no-undo predicate.

The settled TXT is correctly imported, then the existing video-property policy
changes `YCbCr Matrix` from `None` to `TV.601`. Resolution mismatch `Ignore` does
not disable matrix synchronization. This legitimate script-info transaction
makes revisions 2/2 dirty and undoable. Same-process Save As marks it saved
without clearing history (revision 3, committed revision 2); a fresh process
reopens the saved matching matrix with clean new history. No product change or
fixture alteration should suppress this actual combined behavior. The generic
ordinary TXT/TTXT oracles must remain unchanged; the project workflow needs an
explicit complete matrix/history oracle. That failed run exhausted its single
additional authorization; it was not silently retried.

The user then authorized exactly one more complete
`gacui_project_input_http_smoke`, retaining 600/610/625-second limits and without
rerunning the passing startup, drop or component tests. Only the project-owned
main-subtitle oracle changed: complete events/style/metadata/empty attachments
and extradata, native editor binding, row identities, MRU and exact history
states remain asserted. Secondary sources still require their independent
`None` matrix. Twenty-four offline checks, including actual failed state and
Controls plus clearly synthetic save/restart projections, and independent review
preceded that run; none was substituted for native acceptance.

The authorized pre-merge-binary run passed in **70.51 seconds**, with all ten exact case receipts,
fifteen settled jobs, eighteen choices, twelve native drops, three distinct
normal process exits, three actual secondary-draw receipts, thirteen unchanged
original-source receipts and three completed dirty-prompt UIA reads. Shared TXT
and FPS settings persisted through normal exits and restart. Raw native samples
confirm the three main history boundaries:

| Boundary | Revision / committed revision | Modified | Can undo |
| --- | --- | --- | --- |
| TXT adoption plus video-property publication | 2 / 2 | true | true |
| Same-process ASS Save As | 3 / 2 | false | true |
| Fresh-process saved ASS adoption | 1 / 1 | false | false |

The parent reviewed actual candidate and destination dialog pixels, independent
MicroDVD glyphs at frame 30, and the final restarted secondary strip. The
separate main/secondary source identities and unchanged main content/history are
also asserted, rather than inferred from a screenshot alone.

### Retained evidence and pre-merge coverage

All commands run from the repository root with existing `RelWithDebInfo`
configuration. The exact native target is `gacui_project_input_http_smoke` in
`build-gacui-preferences-validation`; its worker, supervisor and CTest limits
remain 600, 610 and 625 seconds. CTest runs one attempt, not a repeat-until-pass
loop. Its fixtures and captures are regenerated under that build's artifacts.

- Protocol, every native/component failure and final build/static logs:
  `build-gacui/artifacts/file06-multi-startup/`.
- Latest pre-merge-binary aggregate CTest log: `native-project-authorized-2.log` in that directory;
  result: `build-gacui-preferences-validation/artifacts/file06-project-authorized-2.xml`.
- Its native `result.json`, `supervisor.json`, complete raw observations,
  source/disk receipts and screenshots:
  `build-gacui-preferences-validation/artifacts/file06-project-input/gacui-entry-persistence-11e6419e0763452cbbd1a5811f611aed-profile Ω space/`.
- Pre-merge component report:
  `build-gacui-preferences-validation/artifacts/file06-components-cycle-4.xml`.
- Full C++ custom-target output: `core-cycle-1.log` in the protocol directory.
- Earlier native CDB dumps, offline replay scripts and frozen scenario versions
  remain in their original build artifact directories; no failed run was removed.

| Requirement | Evidence |
| --- | --- |
| Owned ordered classification and bounded header probing | Eight `project_input_plan` tests, including `KeepsFirstMediaOfEachKindAndOrderedIndependentSubtitleCandidates`, `RecognizesSupportedTimelineHeadersWithoutParsingTheirBodies` and `RecognizesBomTextAndRetainsMalformedOrBinaryPrefixesForTheSelectedReader` |
| Once-only cancellation/failure/stale publication and secondary reader isolation | `EditorInputRequestsSettleFailureCancelAndStaleAndSuppressDestroyedHost`, `EditorSecondaryInputOwnsFullContentWithoutPrimaryAdoptionBackupOrMru`, `EditorSecondaryInputReusesOwnedFpsChoicesAndCancellation` |
| Explicit media ownership, ordinary-reader reservation and staged cancellation | `WorkspaceAggregateExplicitProjectOverridesLinkedMediaAndRejectsBusyReplay`, `WorkspaceAggregateSubtitleAndDestinationCancelPreserveOwnerAndLoadIndependentMedia` |
| Failed video cannot apply its timeline to the retained source | `WorkspaceAggregateFailedVideoSkipsDependentTimelineAndLoadsIndependentAudio`, `EntryProjectInputFailedVideoSkipsDependentTimelineButLoadsExplicitAudio` |
| Actual independent secondary draw, accepted track replay and toggle | `SecondarySubtitlePreviewDrawsIndependentSubtitlesAtMainFrame`, `SecondarySubtitlePreviewReplaysAcceptedTrackWithoutNewChoice`, `WorkspaceNativeVideoToolbarStepsAndCommittedBoundariesPreserveDraft` |
| Same-profile TXT/FPS/main/secondary composition, Save/Recent and restart | `EntryProjectInputSecondaryTextOptionsShareSettingsWithoutPrimaryMutation`, `EntryProjectInputSecondaryMicrodvdFpsDrawsIndependentSourceOnActualFrame`, `EntryProjectInputMainSaveRecentAndSourcePoliciesComposeBeforeNormalExit`, `EntryProjectInputMixedStartupAcceptsTextAndPersistsConvertedAssAndSettings`, `EntryProjectInputThirdProcessReopensSavedAssAndDrawsSecondaryWithoutPrimaryChanges` |

The full ten-case native inventory is required in order by the supervisor and is
preserved in `result.json`; the table identifies pre-merge behavioral evidence,
not a substitute for that inventory or current-source validation. Windows
optimized trial and non-trial builds passed before the merge. Other platforms,
alternate DPI and the deliberate limits above are not certified by these results.

### Source reconciliation and explicit stop

Final reconciliation found the workspace had fast-forwarded from `c98647073` to
shared-editor commit `7052bef9c` at 13:06:28 on 2026-10-22. The tested trial EXE
was built at 13:05:15; the trial/non-trial build logs completed at 13:05:43 and
13:06:19. Source changes overlap the editor, XML, layout and editor smoke tests.
Neither the later timestamp of a CTest result nor an unchanged FILE-06 patch
turns that old binary into the merged implementation.

Read-only review also established a concrete test migration requirement: the
new body uses `GuiDocumentViewer`, while existing `Grid-EditorBinding` and
`Drop-WaitReady` native predicates require a `MultilineTextBox` ancestor. They
must be reconciled with actual viewer ownership and native text binding before
spending another runtime attempt; bypassing those checks or reverting the shared
editor is not an acceptable substitute.

The user explicitly declined a proposed single bounded post-merge cycle of the
three native and four component CTests. No such cycle, further build, helper
rewrite, staging or task commit was performed. All existing green and failed
results retain their original source/binary attribution. Completion requires
future authorization and actual validation of the current combined tree, not
relabeling the preserved pre-merge pass.

### First resumed post-merge cycle (retained failure)

The user subsequently authorized exactly one cycle of the three native and four
component CTests with unchanged deadlines. The merged trial application and all
four component targets rebuilt successfully, as did the non-trial application.
The second and final originally allowed full C++ custom-target execution passed
2,941 tests with 22 existing skips (2,963 discovered).

The two initial native helper migrations now require the actual
`DocumentViewer`, its exact published allocation, current window identity,
unique native document and literal source text. A narrowly scoped stock
single-paragraph decoder preserves style-run text and `sp`/`tab`/`br` tokens;
generic `Entry-NodeText` is unchanged. Sixteen prospective offline checks,
twenty actual-source offline checks and five zero-error parsers preceded runtime.
Two offline harness failures (missing retained-window adapter and misuse of
PowerShell's automatic `$input`) remain retained and are not native failures.
The native client check is scoped to docked video; it is not detached-host or
universal glyph-ink/ancestor-clipping certification.

Full-config clang-tidy on the merged editor reached its predeclared 180-second
limit before diagnostics. One further bounded pass per six merge-sensitive TUs,
disabling only `clang-analyzer-*`, completed parsing and the project's remaining
checks. The sole project modernize/performance warning is the unchanged
Shift Times `exception_ptr` callback in HEAD, outside this task's hunks. No new
modernize/performance warning was found; full-config analysis is not certified.

The authorized cycle completed all seven tests once, with **three passes and
four failures**, not a successful composition:

| CTest | Actual result |
| --- | --- |
| `gacui_workspace_smoke` | PASS, 32.38 seconds |
| `gacui_video_session_smoke` | PASS, 2.61 seconds |
| `gacui_video_default_smoke` | PASS, 3.47 seconds |
| `gacui_editor_smoke` | FAIL, 3.46 seconds: global main-queue size incorrectly treated as loader completion identity |
| `gacui_entry_startup_http_smoke` | FAIL, 56.69 seconds, after seven cases: `Folding-Wait` selection-target binding |
| `gacui_file_drop_http_smoke` | FAIL, 29.93 seconds, after one case: the same binding |
| `gacui_project_input_http_smoke` | FAIL, 35.29 seconds, after two cases: the same binding |

The shared `Folding-Wait` predicate still required `MultilineTextBox`; omitting
that inherited caller from the first migration audit was a test audit error.
The editor helper also assumed that every queued main-thread task belonged to
the loader, despite the merged viewer's deferred lost-focus notification. Exact
source/state diagnosis and any correction remain separate from runtime proof.
No additional runtime is authorized by that consumed cycle, and no task commit
has been created.

Evidence: `postmerge-authorized-cycle-1.log` and its exit code in the protocol
directory, plus
`build-gacui-preferences-validation/artifacts/file06-postmerge-authorized-1.xml`.
All three native failures retained raw state/Controls and completed failure-only
CDB collection. The pre-merge accepted EXE/PDB and the failed merged editor
EXE/PDB were separately preserved before any rebuild. The tracked source patch
and HEAD were unchanged throughout the seven-test cycle.

The follow-up correction is test-only and frozen, not another runtime pass.
`Folding-Wait` reuses the strict viewer matcher. The later startup bookmark route
was also audited: `Visual-Body` retains its Tree-only API and exact UTF-16
bookmark checks, using the same lossless decoder relocated once into the
unconditionally loaded persistence helpers. This avoids coupling pure visual
workflows to optional grid observations. Actual failed state/Controls replays
passed twelve folding checks, nine visual/bookmark checks and twenty relocated
matcher/decoder/input checks; eight scripts parsed without errors. The complete
selected call-chain audit found no remaining reachable old body predicate.
Unselected charset, Matroska and tools helper migrations are not claimed here.

The editor fixture now pumps one FIFO callback at a time under its original
single five-second deadline until the live loader becomes idle, stopping after
that synchronous completion returns. It does not drain unrelated later jobs.
All document/error/history assertions remain. The new viewer's deferred focus
producer comes from `7052bef9c`; the incompatible singleton-queue test assumption
originates in `dbec38f8c`. The failure did not record concrete thunk identities,
so no exact observed queue composition is invented. The corrected editor target
built successfully and its bounded parsing/modernize/performance check passed
with the same disclosed analyzer subset. Any further runtime still requires a
new explicit authorization; the four failed CTests remain failed records.

### Final current-source acceptance

The user separately authorized exactly one further run of **only the four failed
CTests**, without repeating the three green component suites or full C++ target.
All four passed with their original deadlines:

| CTest | Final result |
| --- | --- |
| `gacui_editor_smoke` | PASS, 9.16 seconds, 126 exact ordered PASS receipts |
| `gacui_entry_startup_http_smoke` | PASS, 38.25 seconds, eight cases and four normal exits |
| `gacui_file_drop_http_smoke` | PASS, 49.38 seconds, nine cases and two normal exits |
| `gacui_project_input_http_smoke` | PASS, 70.95 seconds, ten cases and three normal exits |

The aggregate report has fifteen idle jobs, eighteen choices, twelve native
drops, three current secondary draws, thirteen unchanged original resources,
three completed dirty-prompt UIA requests and persisted shared settings.
Native samples independently confirm the exact `TV.601` import/Save As/restart
history tuples shown above. The parent inspected actual destination-dialog
pixels, MicroDVD multilingual glyphs at frame 30, and the final restarted
independent strip with the merged `DocumentViewer` body. These are new merged
results, not substituted pre-merge screenshots.

The source HEAD remained `7052bef9c` plus this task throughout the final build
and runs; tracked source patch comparisons before and after both cycles matched.
Only test fixtures/helpers changed between the failed and successful merged
cycles. Thus the already-passing workspace/video-session/video binaries and the
second full C++ run retain their current-product attribution. This does not
certify the separate full shared-editor/Phase-0 gate or unselected native scripts.

Final retained evidence:

- `postmerge-authorized-cycle-2.log` and exit zero in the protocol directory;
  JUnit `build-gacui-preferences-validation/artifacts/file06-postmerge-authorized-2.xml`.
- Aggregate `result.json`, `supervisor.json`, complete raw state/Controls,
  captures and source/disk receipts under
  `build-gacui-preferences-validation/artifacts/file06-project-input/gacui-entry-persistence-b69a3ddd90a54a11b76b2a121a43b019-profile Ω space/`.
- Startup and historical-drop result directories are indexed by
  `final-native-receipts.json` in the protocol directory.
- Full C++ `core-cycle-2-postmerge.log`, trial/non-trial build logs,
  `tidy-results-postmerge-subset.json` and the final editor-pump static report
  remain alongside the original failures and source anchors.

Allowance totals are seven native cycles and six directed component cycles,
including every prior failed/partial selection and explicitly authorized narrow
rerun; full C++ custom-target executions are two of two. No counter was reset,
no scene was excluded and no deadline increased. Full-config analyzer timeout,
unselected charset/Matroska/tools helper migrations, detached-secondary native
workflow and all other deliberate limits remain explicitly unverified.

The subsequent [intake/viewer validation batch](gacui-intake-viewer-validation.md)
closes the three excluded charset/Matroska/tools helper gates with new actual
native results; it preserves these historical results and closed allowances.

The later [detached-secondary and Resources lifecycle batch](gacui-detached-secondary-lifecycle.md)
also closes those two previously unexecuted acceptance boundaries, with separate
bounded results and retained failures; the historical totals above are unchanged.

The [current-editor FILE-06 closeout](gacui-file06-closeout.md) verifies the
ordinary-text contract after the ASS-gesture/default-color merge. Its nine-target
results, narrowly authorized test-input followups and retained failures are
separate from the historical counts above; no independent capability is silently
added to the completion contract.
