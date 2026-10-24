# GacUI cross-batch workflow acceptance

## Classification and scope

The [migration ledger](gacui-migration-ledger.md) is the current overall
implementation/backlog index, including older missing operations and recent exp
increments. This document owns the individual composition evidence and its
limits, not an all-features completion claim. The original 2026-10-20 survey
and the 2026-10-24 post-merge ledger reconciliation are documentation audits,
not new runtime passes. Current sequencing belongs to the ledger, not to an old
workflow checkpoint.

This inventory follows the editor-height, ASS style-projection, dictionary,
video-provider and first visual-tools integrations. It describes observable
workflow boundaries, not an option-completion percentage or a new migration plan.
Independent module tests do not establish that their operations compose in one
workspace. The same-workspace batch is recorded in `c0e1ea1cc`; `2471fe711`
records the initial eleven-case real-entry extension and `d0a91339a` records the
thirteen-case edited-filename cancellation/retry extension. `c70abcdd7` records
the fifteen-case destination-replacement failure/retry batch. The twenty-case
external-conflict/recovery batch is recorded at `e795cbcde`. The current twenty-four-case
follow-up adds an uncommitted End-time draft, close/save application followed by
real replacement failure, continued editing and retry in the same lifecycle.
These are acceptance gaps, not new confirmed product defects.

| Boundary | Classification | Evidence or remaining work |
| --- | --- | --- |
| Height, dictionary-path and renderer drafts across Apply, Cancel, reopen and fixture-process restart | Existing acceptance | `run-gacui-preferences-http-smoke.ps1 -VideoRenderer` includes the `VideoRendererCrossPage*` cases. Runtime renderer selection remains construction-time; Apply does not replace an existing surface. |
| Applied Preferences followed by native visual drag, one Undo/Redo, detached Preferences, detached close/reopen and actual video-source reopen | Existing acceptance | The four `WorkspaceAppliedPreferences*` lifecycle cases in `gacui_workspace_smoke` run in the same workspace after `WorkspaceCombinedPreferencesApplyPreservesDraftAndPersistsEditableKeys`. |
| Persist that visual result, traverse its saved checkpoint, reopen the ASS, continue Unicode editing and save | Existing acceptance from `2ebfc39b8` | The three persistence cases below extend that same workspace, rather than substituting a separate ordinary-save scene. |
| Consume real dictionaries across the combined workspace Apply/visual/save/reopen/continued-edit chain | Existing acceptance from `c0e1ea1cc` | The three dictionary cases below use the real toolbar command, unchanged repository Hunspell dictionaries and independent UTF-16 word positions in the same workspace/profile. They do not substitute configuration writes or separate fixture passes for consumption. |
| Preserve metadata drafts when Preferences changes the enabled state of an owner with a live spell checker | Product defect found and fixed by the combined scene | The owner enabled-state callback introduced by `1f481f5e44` reloaded pending metadata from the document. It now refreshes readiness without replacing control values. This is a GacUI integration defect, not a shared Hunspell reload-policy defect. |
| Automatic ASS syntax highlighting in ordinary editing | Missing product capability, not just missing acceptance | `ApplyAssSyntaxStyle` is an explicit-palette adapter. EditorWindow has no ordinary-edit caller; palette/theme policy, option binding and publication triggers remain consumer work. See [ASS style projection](gacui-ass-style-projection.md). |
| Preferences, real dictionary consumption, native Drag, saved ASS and continued Unicode editing through the real entry and process restart | Existing acceptance from `2471fe711`, extended below | `run-gacui-entry-persistence-http-smoke.ps1 -VisualWorkflow` retains the original eleven cases in two actual `AegisubGac` processes using one isolated profile. It is not a claim that every first-batch tool or detached-host combination has been exercised across restart. |
| Edit a nonexistent Save As filename, Cancel, continue Unicode editing and retry Save As in that chain | Existing acceptance from `d0a91339a` | The thirteen-case batch requires complete native filename readback, restored original owner and unchanged unsaved document/history/bookmark/drawn content. It carries the post-cancel edit through retry, history, restart and final Save. Its results are not evidence for a real writer failure. |
| Accept native overwrite, fail real destination replacement, continue editing and retry the same target before process B reopens it | Existing acceptance from `c70abcdd7` | That fifteen-case run passed in 41.386 seconds. A read handle without delete sharing blocks final `agi::fs::Rename`, not the native picker or staging write. Its one `system:32` error/two-stage proof and failed-helper history remain historical evidence, not a pass for the new conflict extension. |
| Decline external reload/save, recheck a changing file during close/save, keep editing and recover through Save As | Existing twenty-case acceptance from `e795cbcde` | That run passed all twenty exact ordered cases in 51.031 seconds. Its five added cases and retained failures remain historical evidence, not a pass for the timing-draft extension. |
| Apply a real End-time draft on close/save, retain the applied transaction after failed replacement, continue editing and retry | Twenty-four-case runtime chain passed with rebuilt integrated source | The canonical run from the original checkout against clean isolated `4db8ba7d9` binaries passed in 69.778 seconds. The earlier `e795cbcde` run took 53.881 seconds. Both cover the genuine draft/applied timing boundary, separate timing/text history, seven-transaction recovery and persisted timing in process B; neither validates unrelated dirty product changes. |
| Physical multi-monitor DPI, other GPU/driver combinations, other platforms and build capabilities | Unverified configurations | Simulated fractional-DPI tests and one Windows renderer configuration do not establish those environments. |
| Rotation, scaling, vector clip, measurement, motion tracking and text-label drawing | Outside first-batch scope | See [Visual Tools scope](gacui-visual-tools.md). The separate Skia visual-tools implementation remains outside current maintenance; this does not exclude the supported GacUI Drag/rectangular-Clip tools. |

Automatic highlighting still needs a separately scoped product consumer design
and implementation, not an enabled Preferences field or a test palette presented
as a finished feature. The new real-entry/process-restart scenario remains
distinct from the same-process workspace acceptance below. It changes neither
vendor code nor the supported tool/highlighter scope.

## Real-entry long-document, metadata and adaptive-grid workflow

The independent `-GridWorkflow` chain now closes the same-process composition
gap between content-based column sizing and real long-document editing. Its
ten ordered cases preserve one actual main window/grid while moving through
320-row Unicode content, offscreen maxima deletion and history, three-row
actor/style edits, pending timing, native splitters/resizes, Preferences font
and time formats, normal Save As, complete saved-history traversal, document
replacement and continued editing/Save/normal exit.

The scene first exposed a numeric-label clipping defect introduced by
`3044645c3`: the adaptive Line width omitted the native first-column template's
unused icon reservation. The owning GacUI template now removes only that
horizontal reservation while retaining the vertical row floor. The
[grid workflow record](gacui-grid-column-layout.md#real-entry-workflow-acceptance)
contains exact case-to-requirement evidence, final regressions, raw failures and
the initially unresolved unexpected unsaved-dialog/HTTP-timeout observation.
The follow-up [mailbox ownership acceptance](gacui-entry-persistence.md#observation-mailbox-ownership-after-font-applycancel)
identifies that observation-protocol defect and its introducing commit,
preserves the bounded diagnostic failures, and verifies the corrected handoff
with dirty history, pending timing and continued editing through normal exit.
This does not establish cross-process column-width restoration, add visual
tools/highlighting, extend save-error handling or resolve Win32 1175.

## Real-entry subtitle-provider workflow across two processes

The independent `-SubtitleProviderWorkflow` chain closes the composition gap
between live libass/CSRI switching and real editing, saved ASS and cross-process
continuation. It is distinct from the twenty-four-case save/recovery chain below:
the subtitle provider changes immediately, while the compositing backend stays
OpenGL in both processes. Process A retains pre-switch Drag/Unicode history and
a pending timing draft across Cancel and Apply, then continues editing under
actual CSRI, saves and exits. Process B consumes both the persisted actual CSRI
provider and the saved edited document, starts clean history and edits again.

The [advanced-media acceptance record](gacui-advanced-media-preferences.md#real-entry-provider-edit-save-restart-workflow)
contains the exact twelve ordered cases, raw evidence and regression scope.
This was an acceptance gap, not a newly established product defect. It neither
extends automatic highlighting/visual tools nor resolves the separately retained
`File.Replace` Win32 1175 stability issue with unknown root cause.

## Real-entry folded-grid workflow

The independent 14-case `-FoldingWorkflow` scene is accepted at source
`a69b80fc5` for Windows RelWithDebInfo / 125% scaling. It combines persisted
folds, source/display identity, native navigation/selection/gutter input, all
eight commands, row operations, draft/visibility preservation, complete ASS,
saved history, same-process replacement and shared-profile restart/continued
Unicode editing with two normal exits. See [the exact cases, failures and
regression scope](gacui-folded-grid.md). It does not close other DPI/platforms,
every hidden-active adapter/guard route or the independent save failures.

## Real-entry visual workflow across two processes

`gacui_entry_visual_workflow_http_scenario.ps1` extends the existing real-entry
runner rather than the workspace fixture. Process A and process B use the same
caller-owned isolated profile and saved ASS, but must have distinct process IDs
and both exit normally. The runner requires the following exact ordered case IDs,
an explicitly empty failures array and the successful two-launch record; a case
count alone is insufficient.

| Case ID | Required behavior |
| --- | --- |
| `EntryVisualInitialRealSourceAndOldDictionary` | Open the repository-derived ASS and generated 320 × 180 video through native file pickers. A real old-directory spell-check session selects `wrng` at UTF-16 `[43,47)` without changing the pristine document/history/source. |
| `EntryVisualPreferencesDraftApplyCancelPreserveOwnerAndSession` | Apply the literal `?user/combined visual dictionaries/字典` path, editor height 180 and restart-required libplacebo renderer preference. Only those three configuration values change; a subsequent unapplied path/height draft and Cancel preserve the applied bytes, live spell-check window and pending Unicode replacement. The current surface remains OpenGL. |
| `EntryVisualOldSessionStillRejectsSecondWordAfterApply` | Native Ignore traverses `typo` at `[48,52)` and the second `wrng` at `[53,57)` with the same old-engine window. Cancel retains the final native/document bookmark. |
| `EntryVisualNativeDragCommitsOneUndoRedoWithDrawnPixels` | Invoke Drag through the real toolbar, deliver native pointer input inside the measured display/ancestor/native-client bounds and require the owned capture. The resulting ASS position is computed independently from the delivered logical coordinates. One Undo restores the initial text/image and clean history; one Redo restores the committed result. |
| `EntryVisualSaveAsEditedCandidateCancelPreservesUnsavedState` | Change the real Save As filename from `input.ass` to `cancelled visual Ω😀.ass`, read back its full native value and press Cancel. The same original main owner must return visible/enabled; complete observed document state, path, revisions, dirty/history flags, UTF-16 bookmark and actual-drawn content remain unchanged. Neither candidate nor retry target exists, and the original input bytes remain unchanged. |
| `EntryVisualCancelledSaveAsContinuedUnicodeUndoRedo` | Append ` Ж😀` through native body input after Cancel. One Undo restores the still-dirty visual result and its bookmark/image; one Redo restores the full edit. Neither operation creates a destination or changes the original input bytes. |
| `EntryVisualSaveAsWriteFailurePreservesUnsavedStateAndDestination` | Confirm replacement of `combined-visual.ass` through the real picker while a read handle with no delete sharing protects its sentinel bytes. Dismiss the application-owned save error; require unchanged complete document state, original path, dirty/history flags, UTF-16 bookmark, source/configuration and drawn image. The sentinel and input bytes remain intact, the cancelled candidate stays absent and no document-save staging file remains. |
| `EntryVisualFailedSaveAsContinuedUnicodeUndoRedo` | While the destination remains locked, append ` 界😀`. One Undo restores the exact still-unsaved failed-save body/image; one Redo restores the complete edit. Sentinel/input bytes and staging cleanup remain unchanged throughout. |
| `EntryVisualSaveAsPreservesCompleteAssAndSavedCheckpoint` | Release the destination handle and retry Save As to the same target, again confirming overwrite. Compare complete event/style/Info and associated-video content, including both process-A suffixes, and preserve the original input. Three Undos reach the failed-save body, visual-only body and original body; three Redos return through those stages to the clean saved result. Every stage preserves disk bytes and checks its image, excluding a spurious history transaction for the failed save. |
| `EntryVisualExternalReloadDeclinedPreservesBothVersions` | After the successful save, append local ` Δ😀` and atomically replace the saved ASS with a valid external version whose independent second event gains ` External author first Ω😀`. Decline the native reload prompt; preserve complete local document/history/bookmark, owner and drawn image together with exact external/input bytes. |
| `EntryVisualExternalSaveDeclinedPreservesBothVersions` | Native Ctrl+S reaches the external-change overwrite warning. Choose No; retain both versions and all local state without a staging write. |
| `EntryVisualCloseSaveRechecksExternalFileAndRetainsOwner` | Request native close and choose Save. While its external-overwrite warning is open, atomically install `External author second Ω😀`, then choose Yes. Require exactly one no-file-written error and one new-version reload prompt, declining reload; their scheduling order may differ. The same main window stays open and the local state plus second external version survive. |
| `EntryVisualConflictCloseCancelContinuedUnicodeUndoRedo` | A further close request chooses Cancel and retains all state. Append local ` Λ😀`; one Undo/Redo restores the exact retained/conflict-continued text, independent bookmark and drawn image without changing external bytes. |
| `EntryVisualConflictSaveAsRecoversCompleteHistoryAndExternalBytes` | Save As to previously nonexistent `recovered-visual.ass`. Five Undos reach the original document and five Redos return through every editing transaction to the clean recovered checkpoint. Complete recovered ASS/disk bytes, external second-version bytes, source/configuration and stage-specific images/bookmarks stay correct. |
| `EntryVisualPendingTimingDraftDoesNotCommitBeforeClose` | Type End `0:00:00.87` without Enter into the actual ordered native timing controls. End displays `.87` while Duration remains `.99`; only the draft flag changes. The recovered document stays clean with unchanged revisions/history, body/bookmark, disk bytes, owner and drawn image. |
| `EntryVisualCloseSaveWriteFailureRetainsAppliedTimingAndOwner` | Lock the recovered destination without delete sharing, request close and choose Save. After the real owned Rename error, retain the same owner, exactly one applied timing transaction, dirty document and no remaining draft. End and Duration both display `.87`, while disk still contains `.99` and the body/bookmark is unchanged. |
| `EntryVisualFailedTimingSaveContinuedUnicodeUndoRedo` | Undo/Redo the applied timing back to the old clean `.99` checkpoint and forward to dirty `.87`, then append ` Ψ😀`. Two Undos/two Redos distinguish timing and text transactions while the destination remains locked and unchanged; native timing, body/bookmark and corresponding images must match at each stage. |
| `EntryVisualTimingSaveRetryPreservesCompleteHistory` | Release the handle and retry ordinary Save with Ctrl+S. Verify full ASS with explicit End `.87`, then seven Undos/seven Redos through all prior edits, applied timing and continued text to the clean final checkpoint. Disk, external-version bytes, source/configuration and stage-specific timing/body/bookmark/image remain correct. |
| `EntryVisualFirstProcessExitsWithPersistedProfileAndDocument` | Process A exits normally with applied configuration bytes unchanged. Its log must contain exactly five staging writes and two Rename `system:32` errors in order `S0 E0 S1 S2 S3 E1 S4`: initial failure/retry, conflict recovery and timing-draft failure/retry. Both errors match their owned native messages; rejected/raced saves introduce no additional staging write. |
| `EntryVisualFreshProcessConsumesNewRendererAndSavedSource` | Process B opens `recovered-visual.ass` from the same profile, loads its associated video and draws frame 0 using libplacebo. Full body including ` Ж😀 界😀 Δ😀 Λ😀 Ψ😀`, End/Duration `.87` and disk bytes match the saved result; history/draft state is clean and the external second version stays untouched. |
| `EntryVisualFreshDictionaryUsesPersistedDirectoryAndUtf16Bookmark` | A new real spell-check session skips `wrng` and selects `typo` using the persisted directory; its native/document UTF-16 bookmark accounts for the serialized visual prefix and non-BMP text. Cancel preserves that bookmark. |
| `EntryVisualReopenRetainsMediaAndStartsCleanHistory` | Reopening the saved ASS advances document revision, resets bookmark/history, retains the current video-source generation and displays persisted End/Duration `.87`. |
| `EntryVisualContinuedUnicodeEditUndoRedoAndSave` | Append ` Ω😀` after retained ` Ж😀 界😀 Δ😀 Λ😀 Ψ😀`, require the independent collapsed UTF-16 bookmark and changed subtitle image, then Undo/Redo and ordinary Save with timing still `.87`. Full ASS matches the explicit-end oracle while external second-version bytes stay unchanged. |
| `EntryVisualBothProcessesExitWithFinalDiskAndProfileIntact` | Process B exits normally; applied configuration bytes, final recovered ASS bytes, external second-version bytes and untouched original input survive, and the cancelled candidate is still absent. |

The two cancellation cases follow native Drag; the two failure cases follow
`EntryVisualCancelledSaveAsContinuedUnicodeUndoRedo`. The five conflict/recovery
cases follow `EntryVisualSaveAsPreservesCompleteAssAndSavedCheckpoint` before
process A exits. None runs in an independent fixture. Relative to the serialized
`MMMM` prefix offset, the end bookmark is `prefix + 35` at cancellation,
`prefix + 39` after the post-cancel edit, `prefix + 43` after the post-failure
edit/retry, `prefix + 47` after local conflict editing, `prefix + 51` after
continued process-A editing/recovery, `prefix + 55` after post-timing-failure
` Ψ😀` and `prefix + 59` after process B's final edit. The timing draft and its
application keep the prior bookmark (`prefix + 51`); for prefix 26 these are
77, 81 and 85 respectively. The original one-, three- and five-transaction
checks remain, followed by the seven-transaction checkpoint.

Every asynchronous video checkpoint requires the expected current process,
source generation, actual display host, renderer and drawn frame identity, not
only `loaded` or an empty pending flag. The natural-resolution RGBA exports are
offscreen frame captures linked to that actual-drawn identity before and after
export; their byte comparisons prove expected subtitle-image changes/restoration,
not a direct readback of the presented native video host. Separate existing
native final-composition BMP captures retain window identity, DPI and client
dimensions for visual inspection. See [real-entry persistence](gacui-entry-persistence.md)
for the observation boundary, build gates, reproduction and retained artifacts.

The post-integration canonical run used rebuilt clean isolated `4db8ba7d9`
binaries and the script in the original checkout. It passed all twenty-four
cases in 69.778 seconds, with two zero-exit entry processes and a 76.463-second
supervisor result under unchanged limits. The five stages are 49/53/63/74/83
and two Rename errors 50/75; six native compositions were inspected. Fresh
integrated regressions passed 5/5 CTest targets in 111.435 seconds: 116 exact
ordered native cases and 31 exact ordered baseline assertions, with 13 expected
exit-2/zero-window CLI rejections. Independent raw review found no actionable
issue, and the integrated verified summary binds the evidence. The canonical
scenario ran once and passed; this is not a full C++ unit gate or validation of
the original checkout's unrelated dirty product code. See the compact
post-integration record in [entry persistence](gacui-entry-persistence.md).

The prior isolated `e795cbcde` Windows x64 `RelWithDebInfo` run passed all twenty-four
exact ordered cases in 53.881 seconds, with two distinct zero-exit entry
processes, empty failures and a normal fourteen-request UIA helper exit.
Five staging writes at 108/134/200/255/300 and two Rename `system:32` errors at
109/256 prove the required sequence; both messages match their native errors.
Six actual native compositions were inspected, including the genuine pending
End `.87` / Duration `.99` boundary and persisted `.87` / `.87` after failure,
retry and process-B reopen/save.

The first isolated run failed before any case completed because ignored libass
runtime files were missing from deployment. Copying the existing six runtime
DLLs and CSRI directory corrected deployment only; configuration and built
binaries did not change. That 23.512-second failure remains retained. A deployed
diagnostic-copy run passed in 56.389 seconds with no CDB attachment before the
prior canonical run; neither pass is a stability guarantee. That batch's regressions in the
same isolated trial-ON configuration passed 5/5 serial CTest targets in 166.642
seconds: 116 exact ordered native cases and 31 exact ordered baseline assertions,
plus 13 expected exit-2/zero-window CLI rejections. This is not a new full C++
unit gate and does not cover unrelated product changes in another checkout.
The independent File.Replace investigation completed
three finite attempts: a repeated Win32 1175 failure, a diagnostic-startup
failure and a 43-case pass under timing-changing native instrumentation. The
blocking owner/failing NTSTATUS remain unknown, with no product fix or ordinary
untraced-pass claim. See the entry document for the original-checkout report and
limitations. This timing-only batch changes no product commit semantics: metadata
and Duration remain Enter-committed, while invalid drafts, other I/O failure
classes and crash recovery remain separate boundaries.

The canonical Windows x64 `RelWithDebInfo` run recorded at `e795cbcde` passed all twenty exact
ordered cases in 51.031 seconds, with two distinct zero-exit entry processes,
an empty failures array and normal twelve-request UIA helper exit. It retained
19 native captures, with six key native compositions independently inspected.
Final stage accounting is 111 / Rename error 112 / 137 / recovery 203, and the
actual close/save prompt order was error then reload No. A preceding diagnostic
run passed in 48.273 seconds without a CDB
attachment. These passes do not establish stability or resolve earlier failures.

The first attempt failed a fixture assumption after nine cases in 39.883 seconds:
it expected a four-W row suffix, while the fixture contains three. The corrected
version appends the external marker to the independently identified complete
second event. A second attempt hit the unchanged three-second Controls HTTP
timeout after eight cases in 33.322 seconds; its root cause remains unknown.
An independent existing ExternalChanges scenario also failed at `File.Replace`
in 13.644786 seconds. Its single bounded diagnostic replay failed again at a
later `File.Replace` call, reaching 34 recorded stages of 43 planned, not
34 passes. The completed CDB observation lacked handle Name data and captured
only post-error stacks; the owner/root cause remain unknown, with no fix or
further replay claimed. None is erased or relabelled as passed by subsequent
successful runs.

That batch's native regressions passed 4/4 with 116 exact ordered cases in 53.036
seconds, and the real-entry baseline passed 31 assertions through CTest in
54.24 seconds. See [real-entry persistence](gacui-entry-persistence.md) for raw
reports, retained attempts and the canonical `verified-summary.json` version
binding. This batch changes no product C++ or vendor code and confirms no
product defect; its validation does not cover unrelated later parallel edits.

The final fifth Windows x64 `RelWithDebInfo` attempt recorded in `c70abcdd7` passed all fifteen
exact ordered cases in 41.386 seconds, with an empty failures array, two distinct
zero-exit entry processes and normal five-request UIA helper shutdown. The log
places the unique `agi::fs::Rename` `system:32` error at record 112 between staging
writes 111 and 137; its message matches the actual owned native error. Both
overwrite proofs name the same destination and record completed native actions
and destroyed prompt/chooser windows. Four inspected native captures confirm
the dirty failed-save/post-failure states and clean process-B reopen/final save,
including ` Ж😀 界😀 Ω😀` at completion. This is one final passing run, not five
passes; it fixes new test-helper assumptions rather than a product defect.

The first attempt stopped
after six cases in 29.656 seconds: the harness's Windows-button UIA Invoke used
SendInput on an inactive desktop and failed before the document writer was
entered. The second and third attempts failed in 32.539 and 32.731 seconds
after accepted overwrite because the error observer assumed acknowledgement
button ID 1; the retained native children show the actual unique button has ID
2, with the sharing-violation text present. A fourth 28.477-second attempt
counted a nonclient title-bar Close button as another acknowledgement. The
observer now joins read-only semantic identity to the verified native child HWND
and uses its actual ID, excluding that title-bar control. These four
failures are retained as harness failures, not product defects or passes.
Independent regressions for that batch passed 4/4 with 116 exact ordered
cases, and Preferences UIA/base-entry HTTP regressions passed 2/2; they supplement
rather than replace the combined run. See
[real-entry persistence](gacui-entry-persistence.md) for the required failure-stage
proof, artifacts and remaining validation.

The first cancellation/retry run recorded in `d0a91339a` passed all thirteen exact ordered
cases in 40.876 seconds with two distinct zero-exit entry processes. Review
subsequently removed a theoretical length-query/read race from the native
filename helper using one fixed-capacity read. The final-helper run passed the
same thirteen-case contract in 39.787 seconds. Fresh runtime, editor and workspace
regressions passed their 17, 33 and 52 ordered cases, and the real-entry baseline
passed its 31 assertions. See
[real-entry persistence](gacui-entry-persistence.md) for its retained proof and
scope. That test-only follow-up changed no product C++ and confirmed no new
product defect.

The prior Windows x64 `RelWithDebInfo` batch recorded in `2471fe711` passed its
eleven cases
in 42.150 seconds with two distinct zero-exit entry processes. It was invoked
directly because the existing validation build's optional libplacebo smoke gate
remains OFF. Of two planned final confirmations, the first failed a new harness
assumption about blank popup captions; the second passed after native window
identity mapping was corrected. This is one final pass, not two repeat passes.
The retained failures and the earlier integration pass are detailed in
[real-entry persistence](gacui-entry-persistence.md). That batch's full C++ gate
has 2,889 discovered cases, 2,867 passed,
22 explicitly skipped and zero failures; its discovery/result reconciliation is
retained in `build-dir/artifacts/entry-visual-workflow-cpp-final`. That independent
gate is not a new run for either later follow-up or a substitute for the
current twenty-four-case behavioral run.

## Real dictionary consumers and modal drafts

The workspace opens `combined-input.ass`, retaining the representative visual
line and adding an ASS line break, smaller text, an emoji, accented text and
`wrng typo wrng`. The unchanged old/new repository dictionaries use `en_US` and
disagree only about `wrng`. Uppercase visual fixture words are skipped explicitly.
The same profile contains both directories; Preferences applies the literal
`?user/combined visual dictionaries/字典` path, without normalizing it.

- `WorkspaceCombinedPreferencesPreservesLiveDictionaryEngine`: the real
  spell-check toolbar command opens the old engine before creating the protected
  timing/Actor/invalid-Layer draft. Opening modal Preferences, editing its pages,
  Apply, a subsequent unapplied path/height draft and Cancel must preserve the
  spell-checker window, pending Unicode replacement, current word, language,
  native selection and document history. Native Ignore then reaches `typo` and
  the second `wrng` in that same session: this proves actual old-engine traversal,
  not just an unchanged stale display. The independent UTF-16 selections are
  `[43,47)`, `[48,52)` and `[53,57)`. Closing the session preserves its last
  selection before visual/history/persistence operations continue.
- `WorkspaceAppliedPreferencesSavedVisualReopenUsesNewDictionary`: after the
  native visual gesture, saved-checkpoint Undo/Redo and actual ASS reopen, a new
  spell-check session skips `wrng` and selects `typo` using the applied directory.
  Its expected bookmark accounts independently for the serialized ASCII visual
  prefix, ASS tags and non-BMP text. Cancel preserves that word selection; native
  Ctrl+Home then restores the reopened editing position. Full events, metadata,
  saved bytes, clean history, owner/source identity, configuration and actual
  subtitle pixels are unchanged.
- `WorkspaceAppliedPreferencesContinuedEditUsesNewDictionary`: after Unicode
  body typing, Undo/Redo and normal Save, another new session again consumes the
  applied directory. Its traversal and Cancel preserve the saved transaction and
  disk data; native Ctrl+End restores the exact UTF-16 end bookmark. Continued
  glyphs remain the actually drawn image, not a retained pre-edit frame.

The pre-fix native run failed immediately on opening Preferences: Actor became
empty and invalid Layer `-` became `0`, while time drafts, complete events,
revision/history and the live spell-check session remained intact. The failure
chain was `ShowModal` -> owner `EnabledChanged` -> `RefreshState()` ->
`RefreshMetadata(true)`. The fix passes `false` at that enabled-state boundary;
spell-checker readiness and command/control enablement still refresh. No shared
backend, dictionary data, vendor code or engine-reload contract is changed.

## Persistence workflow

The native `gacui_workspace_smoke` scene first applies Preferences and completes
its existing visual/history/host/source operations, then requires:

- `WorkspaceAppliedPreferencesVisualSaveAsPreservesSourceAndCheckpoint`:
  File / Save As consumes exactly one explicit ASS destination with overwrite
  prompting enabled. An independent `SubtitleDocument` reload compares complete
  event entries, original Info/Styles, empty attachments and the associated video.
  Original input bytes remain unchanged. One native Undo crosses the saved
  checkpoint and becomes dirty; one Redo returns to the clean checkpoint. Neither
  changes disk bytes. Both retain native caret/selection, document bookmarks,
  configuration, owner/source identity and exact expected subtitle pixels.
- `WorkspaceAppliedPreferencesSavedVisualReopenRestoresContentAndPixels`:
  the native Open toolbar route publishes a newly loaded document, full saved
  content, clean history and zero caret/bookmark. The already-owned associated
  video is retained without a reload/discard prompt; its rendered subtitle image
  matches the saved visual result.
- `WorkspaceAppliedPreferencesReopenedVisualEditUndoRedoAndSave`:
  native body typing appends an explicit Greek/non-BMP suffix. One Undo restores
  the saved visual text and clean checkpoint; one Redo restores the complete
  edit. Native collapsed caret and document bookmarks use independent UTF-16
  end-position expectations. Ordinary Save writes to the existing destination
  without another file dialog. Independent reload checks full content and
  metadata; configuration, source identity and the current glyph image survive.

Cleanup explicitly returns to the untouched input and verifies its original
rendered pixels before subsequent independent scenes continue. No existing
scene, timeout, failure guard or expected result is removed.

File-dialog test inputs are resolved from relative fixture resources at runtime,
matching the native Windows selector's full-path result. A relative fake video
path is not interchangeable with the resolved associated-media path for the
workspace's path comparison; prompting in that artificial situation is not
proof of a product save/reopen defect.

## Reproduction and evidence

Build the affected `gacui-workspace-smoke` target in the existing GacUI build,
then run `ctest --test-dir <gacui-build> -C RelWithDebInfo -R
'^gacui_workspace_smoke$' --output-on-failure` from the repository root. The
Hunspell-enabled runtime runner requires all 52 unique PASS markers in order,
including the persistence and dictionary cases above, followed by
`STATUS passed` and a clean process exit. Without Hunspell, the same three
consumer markers must explicitly say `SKIP ... Hunspell unavailable`; the
remaining 49 still run. That reporting branch is not a claimed no-Hunspell
runtime validation.

The Windows x64 `RelWithDebInfo` same-workspace run recorded in `c0e1ea1cc`,
based on `2ebfc39b8`, completed
all 52 workspace cases with Hunspell enabled and the originally constructed
OpenGL renderer. Related regressions for that source also passed:
`gacui_spell_checker_http_smoke`,
`gacui_dictionary_preferences_http_smoke`,
`gacui_preferences_dictionary_process_e2e`, and all 16 cases from
`run-gacui-preferences-http-smoke.ps1 -VideoRenderer`. The full `test-aegisub`
gate reported 2,867 passed and 22 explicitly skipped of 2,889 discovered tests;
skips cover unavailable xy-VSFilter/AviSynth and platform/backend-specific cases.
These independent regressions supplement, rather than replace, the combined
workspace evidence.

The workspace build has `AEGISUB_GACUI_AUTOMATION_TRIAL=OFF`; HTTP regressions
were rebuilt and run in the existing validation build with that option ON.
An old HTTP project left in the OFF build is not a configured target: invoking
it produced a missing Discord link dependency, not a new source defect. The
validation build retains `AEGISUB_GACUI_LIBPLACEBO_SMOKE=OFF`, so the renderer
regression was invoked directly with the repository runner rather than claimed
as a registered CTest pass. Neither build's options were changed.

The generated `artifacts/gacui-workspace-*` directory contains
`workspace-result.txt`, `combined-preferences-visual.tsv`,
`combined-dictionary.tsv`, `combined-input.ass`, `combined-visual.ass` and native
`combined-*.bmp` captures. The dictionary trace records each word, UTF-16 range,
native window, document revisions, source generation, language and configured
path. Captures include old/new dictionary sessions as well as `visual-saved`,
`saved-checkpoint-undo`, `saved-checkpoint-redo`, `saved-document-reopened`,
`reopened-live-edit`, `reopened-live-undo`, `reopened-live-redo` and
`continued-edit-saved`. Paths and process details in these generated artifacts
are local evidence, not versioned configuration.

The same-workspace batch validates the successful ASS persistence path. The
real-entry scenario extends that path across normal process shutdown/restart
and edited-filename cancellation. The prior replacement-failure batch covers a
real final-replacement sharing violation followed by same-target retry in the
specified Windows configuration. The twenty-case external reload/save
rejection, close/save revalidation and new-destination recovery passed as
one extended runtime chain. Accepting an external reload/discard, accepting a stable
external overwrite, other filesystem failure classes, metadata/Duration draft
application, invalid timing drafts, crash recovery and detached-host restart remain
outside this combined acceptance. Separate editor failure tests are not promoted
to passes for those combinations.
