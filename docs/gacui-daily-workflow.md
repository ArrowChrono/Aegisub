# GacUI daily-editing composition workflow

## Scope and status

This workflow composes Actor/Effect metadata choices, free metadata entry,
video seek-focus toggling and displayed-frame keyframe feedback, selected audio
clip export, subtitle save, and maximized main-window persistence. It uses one
profile and one subtitle document across two normal process lifetimes. It is
not a concatenation of independently seeded module suites.

The scenario is `real-entry-daily-workflow`, selected by `-DailyWorkflow` in
`tests/smoke/run-gacui-entry-persistence-http-smoke.ps1`. Its worker deadline is
300 seconds for the entire scenario, including restart. HTTP response/readiness
limits stay separate from the bounded 60-second audio-job wait. A fresh
observation must match the request sequence, current process, window and native
handle. A completed export must also match the accepted request and source
identities. No stage resets the scenario deadline.

The test source was prepared before integration. Combined native GUI acceptance
is **not achieved**: the original two attempts and the separately authorized
single supplemental attempt all failed. The latest candidate (`candidate04`)
has only offline validation and is **NotRun** in the GUI. Offline
PowerShell parsing and PCM-oracle checks do not imply UI acceptance. The parent
integration run owns the two-run total budget, including failures/diagnostics;
this scenario does not grant extra retries.

## Requirement matrix

| Requirement | Evidence |
| --- | --- |
| Real Actor and Effect dropdowns stage metadata without changing the committed document; Enter applies both to separated selected rows in one committed revision | `EntryDailyMetadataChoicesStageAndCommitOneSelectedTransaction` |
| Unicode free-form Actor/Effect edits participate in subtitle Undo/Redo, refresh exact candidates and leave unselected comments/content unchanged | `EntryDailyFreeMetadataUnicodeUndoRedoPreservesUnselectedRows` |
| Focus moves from the actual Effect editor to the seek bar and back; keyboard seek reaches a drawn keyframe and normal foreground returns on the next non-keyframe | `EntryDailySeekFocusRoundTripAndDisplayedKeyframeHintPreserveEditor` |
| An owned audio export uses min applied Start/max applied End across noncontiguous rows, not the active row, intervening row or pending timing draft | `EntryDailySeparatedSelectionExportsOwnedExactAppliedPcmRange` |
| Save preserves complete independent events, styles and Script Info, as well as accepted video/audio identities | `EntryDailySavePreservesMetadataMediaAndCompleteSubtitleContent` |
| Normal native close persists maximized state; another process uses the same profile/executable and loads the exact saved clean document | `EntryDailyNormalCloseRestartsSameProfileMaximizedAndSavedDocument` |
| The restarted session can edit metadata, save the same document, and exit normally | `EntryDailyRestartContinuesMetadataEditingAndNormalSaveClose` |

## Representative data and oracles

The generated four-row ASS document includes Unicode, override tags, an
unselected comment with punctuation, case-distinct actors, repeated metadata
candidates, distinct styles and margins. It is derived from the repository
fixture `tests/smoke/fixtures/gacui/entry-visual-workflow.ass.in`; inputs and saved
snapshots live below the runner's explicit artifacts directory.

Rows 0 and 2 start with different layers and margins and are selected by real
Ctrl-click input. Enter uses the existing complete metadata transaction: the
active row 2 Layer is applied to both selected rows, while unchanged margin
fields preserve each row's distinct margins. The independent full-event oracle
expects that Layer transition explicitly. Consecutive metadata Enter commits on
the unchanged selection intentionally coalesce into one Undo entry under the
existing contract introduced by `cc82d674ad` ("gacui: add dialogue metadata
fields to the editor pane"). Each Enter advances one committed revision; it does not
promise a new Undo entry. One global Undo must restore the independent initial
events, clean checkpoint and no remaining Undo, while Redo must restore the
complete final free-form edit and dirty checkpoint. Both transitions preserve
row IDs, styles, Script Info, selected rows 0/2 and active row 2, advance the
ordinary and committed revisions exactly once, and refresh the active fields.
Their applied interval is 20–1550 ms. The unselected intervening comment spans 0–1900 ms, and the active
row's pending End is changed to 1770 ms before export. These deliberately
separate the three incorrect range interpretations. The deterministic input is
mono signed-16 PCM at 44100 Hz, using the formal PCM provider, with 88200 samples
and sample value `(index * 37) % 24001 - 12000`. The export must contain exactly
samples `[882, 68355)`, or 67473 samples. The test checks all 44 WAV-header bytes
through their format fields/identifiers, the exact length, and every PCM sample.
It retains the accepted job's request ID, source generation, source/destination
paths, interval and terminal status.

Video uses a dummy 640×480, 25 fps, 300-frame source and an independently written
keyframe file containing frames 0, 25 and 50. Frames 24, 25 and 26 must agree
across requested, displayed, surface, drawn and upload/draw-revision state.
The keyframe foreground is exactly RGBA `(255, 191, 63, 255)`; non-keyframe
foreground must return to the observed resolved normal style. This proves
GacUI frame submission and native control style, not physical screen scan-out.

Live seek position and serialized ASS project state have different owners. Seek
and focus must preserve complete document/ASS/history state. The existing
save callback checkpoints video position into ASS properties only immediately
before Save (introduced by `11cc9bdff0`, "gacui: Restore associated media with
owned deferred loading"). The scenario explicitly enables Save UI State and
requires frame 26 in both post-Save properties and the actual saved ASS file.
A single positional ASS uses the ordinary-open route, not aggregate project
intake. Its aggregate state must remain typed idle with generation 0 and no
paths; that route invariant does not prove associated-media completion. The
restart gate separately binds the loaded document path and current-process
video/audio source paths, positive generations and exact keyframes. The restored
drawn-frame/host checks and native editor binding follow before continuing to
edit, and the persisted frame checkpoint is checked independently. It does not treat native-window readiness
or document binding alone as associated-media completion.

Metadata dropdown input is located from actual combo/editor allocations and
verified against popup ancestors and the native client. Focus, candidates,
clip status and time-field style are read by the existing test observer from
their real owning controls/services; no alternate product state owner is added.

## Artifacts and limits

The runner preserves `daily-source.wav`, `daily-export.wav`, the same working
`daily-workflow.ass`, `daily-saved.ass`, `daily-restarted.ass`, `daily-final.ass`,
`daily-proof.json`, exact marker Controls snapshots, selected captures, native
window-state observations, process launch/exit receipts, fresh workflow
observations and HTTP request records. Failures stay in their original run
directory. The supervisor rejects missing marker order, incomplete launches or
missing proof/files rather than inferring success from console text.

Covered configuration is Windows native AutomationService with basic owned
native-window and file-picker handling. This does not cover real IME, UIA
parity, arbitrary media providers, non-Windows hosts, fractional-DPI drift,
close/exit alias changes, or exhaustive module behavior. The two-process
composition is not an input-latency, throughput or scheduling benchmark.

## First integrated GUI attempt

The first integrated attempt (`gui-01`) completed the first ordered metadata
marker, then failed the second marker at `free-undo`. The initial harness
incorrectly expected the intermediate dropdown commit to remain after Undo.
Its single actual Ctrl+Z instead restored the complete initial clean document,
as required by the pre-existing continuous-metadata coalescing contract.
All 124 fresh observations (sequences 13–136) agreed on that restored state;
this was not a missing hotkey, local text undo, delayed background operation or
product regression. The unchanged precise full-content oracle is now paired
with the correct independent initial/final history states, and waits stop at a
revision change before asserting those states.

The failed result, supervisor receipt, HTTP responses, snapshots and capture
remain under the original unique `gui-01` run directory. The process was absent
after failure cleanup; no normal exit receipt was produced. There was one
completed marker, one failed marker, and the five later markers were NotRun.
That history correction passed in the separately authorized second attempt;
no timeout, retry limit, product source or executable was changed.

## Second integrated GUI attempt

The second integrated attempt (`gui-02`) completed the first two ordered
markers. It then failed the third marker because the harness incorrectly
expected saved ASS `video_position` to track live seek before Save. The retained
observations show identical document/history and ASS state while actual drawn
frames advanced 24/25/26, keyframe color changed and reverted exactly, and focus
returned to the Effect editor. Those partial observations do not make the failed
third marker pass, and the four later markers were NotRun.

The corrected test preserves full state through seek and moves the exact
persisted-frame oracle to Save and settled restart. It changes no product,
observer, executable, timeout or original artifact. The second result and
supervisor receipt remain failed; its owned process was absent after cleanup
and no normal exit receipt exists. The original two-run GUI budget is exhausted.
The next test revision was run only under the separately authorized supplemental
attempt below; offline observation/mutation checks alone are not combined-workflow
acceptance.
## Supplemental integrated GUI attempt and final offline candidate

The user authorized one additional complete attempt without resetting the two
original failures. That sole supplemental attempt (`gui-03`) completed exactly
the first five ordered markers, including every exported PCM sample and the
real Save checkpoint. The first process closed normally with exit code 0 and
persisted maximized state. The new process was observed maximized, with the
complete clean saved document, video frame 26 actually drawn and the linked
PCM source/keyframes restored. These observations remain partial evidence, not
a completed sixth marker or a passing combined workflow.

The sixth marker failed because its newly added readiness predicate incorrectly
expected aggregate project-input generation 1 and a document path in that
aggregate. The actual single-ASS startup branch calls `EditorWindow::OpenPath`
directly, leaving the aggregate at typed idle, generation 0 and no paths. All
116 fresh restart observations (sequences 27–142) agreed. This ordinary-file
branch was introduced in `9d5ab8622c` ("gacui: Aggregate project inputs through
shared intake") and retained by `ec4fdcb13b` ("gacui: Add explicit Matroska media
startup"). The prior synthetic restart-gate validation and static review missed
that entry-route distinction; this was another harness contract error, not
observed evidence of a product regression.

The latest candidate corrects only that route predicate. It retains exact live
media and drawn-frame checks, complete content/checkpoint assertions, native
binding, both normal-exit requirements and every original deadline. Its offline
positive uses the actual third-run restart observation rather than a fabricated
aggregate transaction; negative mutations must still be rejected. This corrected
candidate has not run in the GUI. The failed sixth marker, continued editing and
saving after restart, and the second normal close remain unaccepted. No fourth
attempt is authorized. All three original result directories remain unchanged;
the original budget is exhausted at 2/2 and the separate supplement at 1/1.