# FILE-06 ordinary-text input closeout

## Completion contract

**Complete within the accepted ordinary-text, single-project contract.** This
closeout verifies the integrated editor at
`ffc47bcf215d21049e2a8711cebaf5c22b563683`, not just the earlier separate batches.
There is no new document owner, reader, preference or input queue in this change.

Covered capabilities are ordinary singleton startup; ordered multi-input startup
and native file drops; first-per-kind media/timeline aggregation; subtitle
candidate and Main/Secondary choices; guarded main replacement/adoption;
independent ordinary-text secondary presentation; staged cancellation and stale
resource retirement; single-media CLI; and explicit singleton `--media` startup.
Open/Recent, draft/history, source preservation and normal-exit/restart contracts
remain those of their existing owners.

Bitmap/VobSub and embedded-secondary selection, watchers/follow modes, recursive
directories, multiple editable documents and dedicated singleton timeline CLI
semantics are separate capabilities. They are not unfinished ordinary-text
FILE-06 work. VIDEO-05 remains partial for its other independent capabilities.

## Integrated revision and bounded execution

The ASS gestures/default-color merge changed the editor, startup defaults and
the editor-smoke link closure after the prior FILE-06 acceptance. The current
trial app plus editor, workspace and media-command targets were rebuilt once
under a 1200-second outer limit. No product source changed during this round.

The initial allowance was nine exact CTests, once each, with original deadlines:
editor 60/75 seconds, workspace/media 120/135, native worker/supervisor/CTest
600/610/625. Seven passed and two failed. The user then separately authorized
one workspace/startup followup each, followed by one workspace-only followup.
The actual totals are workspace 3, startup 2, every other selected CTest 1.
Each directed test rebuild passed its 600-second limit; no automatic retry,
counter reset, scenario exclusion or deadline extension occurred.

| Requirement | Evidence |
| --- | --- |
| Shared editor commands, document binding and ordinary editing integration | `gacui_editor_smoke`: passed, 8.69628 seconds, normal editor suite; not the opt-in ASS-semantics-only mode |
| Media authority, natural canvas demand, actual scrolling, detached zoom and XML menu ownership | `gacui_media_commands_smoke`: passed, 32.9974 seconds; includes `MediaVideoCanvasKeepsNaturalDemandAcrossViewportResize` and `MediaVideoSizingKeepsDockedZoomScrollsEdgesAndFitsDetached` |
| Ordinary startup, early CLI rejection, complete ASS/TTXT/SRT, saved edits and shared-profile restart | `gacui_entry_startup_http_smoke`: final authorized followup passed, 35.4716 seconds, eight scenarios and four zero-exit launches |
| Multiple native drop inputs, cancellation, replacement and persistence | `gacui_file_drop_http_smoke`: passed, 47.0422 seconds, nine scenarios and two zero-exit launches |
| Single-project mixed resources and Main/Secondary outcomes across save/restart | `gacui_project_input_http_smoke`: passed, 64.3481 seconds, ten scenarios and three zero-exit launches |
| Explicit Matroska media intent retains ordinary track-choice and adoption compatibility | `gacui_entry_matroska_media_http_smoke`: passed, 32.7201 seconds, eight scenarios and three zero-exit launches |
| Non-Matroska singleton media and subsequent ordinary intake | `gacui_entry_sole_media_http_smoke`: passed, 32.9042 seconds, eight scenarios and three zero-exit launches |
| Independent secondary intake, paired docked/detached hosts, seek/timecodes, hide/show, native close and re-detach | `gacui_entry_detached_secondary_http_smoke`: passed, 22.6045 seconds, six scenarios and one zero-exit launch |
| Pending input/secondary resource retirement, actual Unicode edits, timing drafts, VFR/CFR, preferences and shared owners | `gacui_workspace_smoke`: final authorized followup passed, 31.2021 seconds, 61 exact ordered PASS stages; includes `WorkspaceTimecodesDraftPreservation` and `WorkspacePendingSecondaryResourcesTeardownCancelsWorkerAndRejectsLateWork` |

The existing current-merge full-C++ result was independently read rather than
rerun: `test-aegisub`, RelWithDebInfo, 2966 reported, 2944 passed, 22 skipped,
zero failed; all 58 subtitle-edit helper cases passed. Its source/binary binding
is recorded by the merge delivery receipt. The normal-token run reused its
bound test binary with `BuildProjectReferences=false`; it is not a fresh rebuild
of every wx object or a wx-free full-suite result. Its earlier restricted-token
51-failure run remains failed, with no API-level root-cause claim added here.

## Retained failures and test-only correction

The initial `gacui_workspace_smoke` failed in 16.0134 seconds at the native
Unicode body oracle. Startup failed in 16.8582 seconds at its complete saved ASS
event oracle. Source and actual startup snapshots identify the same integration
assumption: `Ctrl+A` followed by typing `{` now wraps the selected original text
instead of replacing it. ASS pairing was intentionally connected by
`071bed3d1425edc8fa9e005e932bec48737a6561`; the shared helper's selection-wrapping
contract and product behavior are retained, not disabled to satisfy old tests.

Startup now clears the selected body through native Backspace before typing its
complete literal replacement. Its full event/disk/style/attachment/folding,
history, timing and restart assertions are unchanged and passed the followup.

The first workspace correction similarly cleared before retyping. Its input,
timing-draft and VFR/CFR checks then passed, but cleanup failed in 15.2917 seconds:
the old fixture required one Undo although retyping ASS tags now includes
separate pairing transactions. That failed run remains failed; no exact observed
undo-stack count is invented from its missing stack-state evidence.

The final timecode-preservation fixture instead clicks the real body, uses native
Ctrl+End and appends the same Unicode suffix. It checks the same complete
expected body and all original draft, owner, VFR/CFR and pixel invariants, then
strictly requires one native Undo to restore the original source and pixels.
There is no loop undoing until text happens to match. Full literal replacement
remains exercised by startup; pairing itself is not made a prerequisite of this
independent timecode scenario. Metadata replacement helpers are unchanged.

Only these two test input preparations changed. The final changed C++ test TU
passes clang-tidy with no new modernize/performance diagnostic on its changed
lines; existing warnings remain and `clang-analyzer-*` is disabled. The startup
script passes PowerShell AST parsing. No product, final oracle or timeout changed.

## Artifacts and verification limits

The round is retained at `build-gacui/artifacts/file06-final-ffc47bcf2/`:
`ctest.xml`/`round1-receipt.json` retain the initial seven-pass/two-failure result;
`followup.xml` retains startup success and the second workspace failure;
`workspace-final.xml`/`workspace-final-receipt.json` record final workspace success.
`native-receipts.json` indexes all six complete native reports, scenario names,
launch exits and original artifact directories. Build/tidy logs, original
protected changes, source patches, key binary anchors and the existing full-C++
receipt remain alongside them. Prior batches' failures and exhausted allowances
are not deleted or reclassified.

Accepted runtime scope is Windows x64 RelWithDebInfo, Automation trial, isolated
inactive desktops and OpenGL at the observed 120 DPI. The existing shipping
non-trial build is separate evidence, not non-trial GUI acceptance. Physical
Explorer gestures, other DPI/platforms, real IME, complete new ASS-gesture or
theme-restore GUI acceptance, and sanitizer/leak certification are not implied.
The earlier native-5 exact dynamic trigger remains unproved; this round is not
universal nonrecurrence proof. Unrelated working-tree edits remain outside this
closeout.
