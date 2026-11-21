# GacUI Host Probe: Requirements and Acceptance Gates

> Current actions (2026-10-26): use the [migration ledger](gacui-migration-ledger.md)
> and [post-investigation plan with complete next-session prompt](gacui-next-session-plan.md).
> NumericSpinner is delivered; LUA-05 shared P1+W1 code is imported but merged-tree
> Gac validation remains pending; endpoint underline is the sole next new consumer.
> Plugin Bridge is explicitly deferred. The dated summaries and unchecked boxes
> below are historical evidence, not a second current backlog.

<a id="current-roadmap-reconciliation"></a>

## Current roadmap reconciliation (2026-10-20)

The [migration master ledger](gacui-migration-ledger.md#scope-and-status) is the
canonical **current capability inventory and priority index**, including older
unported wx capabilities and recent exp increments. Its
[next work and dependencies](gacui-migration-ledger.md#next-work-and-dependencies)
supersede old numbered batch proposals here. This retained reconciliation,
older checkpoints, six-increment table and checked/unchecked gates preserve
their stated source and acceptance scope, not a second current backlog. Later
implementation does not retroactively pass an earlier failed or unverified
gate; focused topics retain their actual accepted scenarios and limits.

The original 2026-10-20 documentation inventory was source-bound to `a69b80fc5`, following
semantic merge `a953b8c9e` of the previous Gac parent `d216071aa` with `exp`
through `ee5e16ce8`. That merge's
identity and [selected integration evidence](#current-integration-evidence) are
recorded below; neither its selected passes nor this matrix establish full
wx/Gac parity. The final exp validation corrections declare a standalone presenter-smoke
include dependency, observe collector requests at the real lister boundary and
include the five original inventory ASS fixtures; they do not change product
behavior.
Imported wx implementations and shared helpers are not, by themselves, Gac UI
ports. This documentation reconciliation ran no build, test or native scenario.

<a id="current-integration-evidence"></a>

### Current integration evidence (2026-10-20)

Semantic merge `a953b8c9ea81fb2c4446d8050a9218b4568c30cc` has parents
`d216071aa` and `ee5e16ce8`. The integration evidence index is
`build-gacui/artifacts/exp-merge-roadmap-20261020/final-validation-summary.json`;
the report filenames below are relative to that artifact root. These are
selected integration results, not a rerun of every historical GUI scenario or
full wx/Gac parity acceptance.

| Gate | Actual recorded result |
| --- | --- |
| Reconciled Gac selection | `gac-reconciled-ctest.xml`: **18 of 19 CTests passed**, with the media workflow still failing its old all-fit disabled-scrollbar oracle. |
| Final targeted media workflow | After correcting that oracle from `070e221ca` to check actual complete row containment, one complete targeted run passed: `workflow-final-ctest.xml`, **1 CTest / all 12 named workflow cases**, **27.92 seconds**, with no drawn/upload identity mismatches. This is a separate result from the 18 passes above, **not one 19/19 run**. |
| Complete C++ suite | `unit-final-results.xml`: **2,926 tests, zero failures/errors, 22 conditional skips**. Skips are not passes. |
| Additional selected integration checks | Collector contract **13** checks; Font Usage Inventory **20** cases with **66 child processes**; wx geometry **5** accepted cases; **30** translation catalogs. The geometry acceptance index is `geometry-deployed-executions.json`; earlier failed deployment/preflight records remain retained. |
| Changed-source static analysis | **80 of 84** changed C++ files had compilation-database coverage; four non-Windows/unconfigured files had no context. The final workflow-source supplement, `tidy-source5-report.json`, completed with exit zero in **47.671 seconds**, no compile errors and no related new modernize/performance findings. Earlier reports and their original warnings remain retained; this is not an all-platform or warning-free claim. |
| Standalone presenter | Built, but **both** inactive-desktop runtime attempts failed with `Desktop capture failed`. There is **no presenter runtime pass** to count. |

The merge repairs a real Gac same-family font-selection intent defect introduced
by `9cd99e393`: selecting the same family could clear explicit weight/italic
intent. In contrast, the native metadata-column, raw-alpha, upload-reuse and
disabled-scroll failures were stale test contracts reconciled with their current
owners, not product fixes manufactured from failed expectations. The original
failure reports/logs remain in the artifact root and are indexed by the summary;
they are not erased by the final targeted pass.

The matrix below remains a source reconciliation. That integration did not
implement the proposed folded grid; subsequent commit `a69b80fc5` (from Gac
parent `3201b784d`) implements it with scoped Windows RelWithDebInfo / 125% native,
regression and changed-source static-analysis acceptance recorded in the
[folded-grid evidence ledger](gacui-folded-grid.md#evidence-ledger-and-scoped-acceptance).
Neither change closes the environmental/manual acceptance gates or resolves the
retained Save As HTTP timeout or independent File.Replace 1175. Those root
causes remain unknown, and neither failure scenario was rerun here.

### Source-summary links and acceptance boundaries

| Area | Current implementation | Remaining classification and evidence boundary |
| --- | --- | --- |
| UI-1 workspace and dialogue editing | XML owns the main editor panes, menus and four-field status layout. Splitters, minimum-window handling, live body/history, timing drafts, metadata, Original text actions and formatting/font/colour controls exist. | **Combination/acceptance:** paired wx/Gac workflow, proportions, supported DPI transitions and physical presentation are not signed off. The first status field deliberately does not pretend that the Shift-selection anchor is wx's pinned anchor. See [workspace alignment](gacui-ui-alignment.md) and [dialogue contracts](gacui-dialogue-workspace.md). |
| Grid columns, fonts and displayed values | Adaptive eight-column sizing, native manual splitters, font/palette/CPS and override-display consumers, bounded row realization and the real-entry long-document workflow exist. | **Implemented with scoped acceptance:** the old font/column/cache box is not wholly missing. Other DPI/platforms and measured wx performance parity remain unaccepted. Same-instance manual widths are not cross-process persistence; adding persistence is not a next-batch goal. See [adaptive columns](gacui-grid-column-layout.md). |
| Folded grid projection and fold commands | Gac now connects shared folding/display projection to native count, navigation, source selection, viewport restoration and all eight `grid/fold/*` routes. XML gutter/menu affordances consume the existing folding-column option without adding a content column or Preferences field. | **Implemented with scoped acceptance:** the fourth bounded 14-case, two-process real-entry attempt passed at Windows 125% scaling; the exact 12-CTest regression aggregate and all 11 changed-C++ static contexts are recorded separately. Three earlier complete attempts and other failed evidence remain retained. Other DPI/platforms, external hidden-active adapter routes and the exhaustive guard matrix are not closed. See [folded grid](gacui-folded-grid.md). |
| Remaining structural row commands and selection | Insert/delete/duplicate/move, six-key sort and row clipboard/Paste Over have Gac routes; folded display selection has its own accepted scope. | **Older and recent-exp gaps:** all four Join modes, Swap, row Select All, frame/cursor splits and Recombine remain absent, alongside whitespace split. Gac still lacks the four added Text, Stripped Text, raw-length and rendered-character-count sort keys. Selection history and wx return-anchor behavior are older separate gaps, not supplied by live Shift-anchor preservation. The [canonical editing/grid/selection inventory](gacui-migration-ledger.md#editing-grid-and-selection) and [recent exp increments](gacui-migration-ledger.md#recent-exp-increments) distinguish them; topic evidence remains in [document operations](gacui-document-operations.md) and [hotkeys](gacui-hotkeys.md). |
| Commands Bar, shortcuts and Preferences | Commands Bar editing, runtime wrapping/dispatch and shared persistence are implemented. Hotkeys has its native editor and the supported Preferences fields have real consumers. | **Implemented, not a new missing batch:** old statements that Commands Bar was outside an increment do not describe HEAD. Readonly Preferences previews still require a real consumer before becoming editable. See [Commands Bar](gacui-commands-bar.md), [Hotkeys](gacui-hotkeys-preferences.md), [Preferences](gacui-preferences-port.md) and [remaining consumer inventory](gacui-preferences-remaining.md). |
| Styles, ordinary tools, Lua and Export | Style Manager/Editor, search/replace, Select Lines, Translation/Styling assistants, Resample, Shift Times, Timing Post-Processor, Spell Checker, karaoke timing copier, font tools, Lua Manager/macros/parameter forms and export adapters exist. | **Implemented with reachability/frontend limits:** Select Lines is registered but absent from the default XML menu; Timing Post-Processor has its working toolbar route but no default Timing-menu leaf. TOOL-02 grouped replacement reporting and the TOOL-09 modeless watched Font Usage List frontend are implemented and integrated through the real workspace entries; their shared-document/disk and two-process acceptance is recorded in the [tools composition](gacui-tools-workflow.md). The normal inventory CLI remains separate from AegisubGac. Lua debugging is the external DAP/Live Debug boundary, not a ported wx Lua Workspace. See the [master inventory](gacui-migration-ledger.md#scope-and-status), [tool/menu ownership](gacui-tools-menu-audit.md), [Lua](gacui-automation-port.md) and [Export](gacui-export.md). |
| Ordinary subtitle input and entry reachability | Ordinary Open accepts ASS/SSA/SRT. Manager TXT import and its pre-worker options form are a separate workflow; Export writer support does not expand ordinary Open. | **Specific implementation gaps:** ordinary TXT/other formats, Open with Charset, embedded-subtitle/from-video import, recovery discovery/picker, subtitle MRU reopening, startup-file and drop-file entry routes remain missing. Periodic recovery-file writing and general MRU state are not those consumers. See the [canonical inventory](gacui-migration-ledger.md#scope-and-status), [SRT](gacui-srt-workflow.md), [Manager TXT](gacui-text-import.md) and [autosave boundaries](gacui-preferences-port.md). |
| Editor assistance and numeric controls | Formatting assistance and the separate Spell Checker exist. An explicit-palette ASS syntax adapter exists but is not called by ordinary body editing. Layer/margins have keyboard stepping with immediate shared-history commits. | **Partial implementation/design decision:** ASS-aware body input, call tips, inline spelling and corresponding consumers remain distinct from the migrated tools; generic autocomplete parity is source-unconfirmed, as recorded in the [ledger](gacui-migration-ledger.md#editing-grid-and-selection). Visible dialogue spinner arrows still require a layout/minimum and behavior decision; the reusable NumericSpinner is not a drop-in semantic replacement. Automatic highlighting is not proposed here. See [syntax adapter](gacui-ass-style-projection.md), [margin step](gacui-margin-spin-preferences.md) and the [spin-field tradeoff](gacui-ui-alignment.md). |
| UI-2/UI-3 media | Audio Box, seek/playback, video navigation/zoom and the dedicated media settings/workflows have implementations and retained focused evidence; the amplitude slider works. | **Specific gesture plus combination/environment gaps:** Shift+wheel amplitude adjustment is missing; that does not make the slider absent. Old UI-2/UI-3 headings do not mean their entire implementations are missing. The two original video reports, full paired workflow, real IME, native clipboard and GPU/RDP/VM/physical A/V coverage retain their own gates. See the [master inventory](gacui-migration-ledger.md#scope-and-status), [media workflow](gacui-media-workflow.md) and [workspace alignment](gacui-ui-alignment.md). |
| Save/observation failures | Ordinary Save/Save As and several complete successful persistence workflows exist. The opt-in failure collector adds diagnostics, not a product fix. | **Unresolved, not next-batch expansion:** the retained Save As HTTP timeout has unknown root cause and introducing commit; its three-launch/900-second diagnostic budget is exhausted. Independent managed `File.Replace` Win32 1175 is reproduced with unknown root cause. Neither is declared repaired by successful later scenes, and no new save-exception investigation is authorized by this roadmap. See [entry persistence and retained failures](gacui-entry-persistence.md). |
| Explicit defer and release obligations | Existing migrations retain their stated scope rather than redefining completion. | **Deferred/non-goals:** font-collector ZIP, ASSDraw, karaoke segmentation/syllable timing and advanced visual geometry-link/static-shear/perspective-best-fit work. The migrated karaoke timing copier is not full karaoke editing. Automatic highlighting is not authorized. **Open release obligations:** full accessibility, packaging, platform backends and wx retirement are not silently closed. Native-spinner decisions, unsupported runtime consumers and column-width persistence remain separate. See [current priorities and dependencies](gacui-migration-ledger.md#next-work-and-dependencies). |

<a id="next-folded-grid-batch"></a>

### Historical proposed UI-1/UI-3 batch: folded grid

This proposal records the gap at the roadmap reconciliation. The migration on
Gac parent `3201b784d` now implements this boundary; use the
[current folded-grid topic](gacui-folded-grid.md) for its contracts and actual
scoped acceptance. The proposal below is retained as history, not a new work
authorization or a broader parity claim. Later structural-row candidates
remain separate.

Implement the actual display-row boundary before extending the later UI-4 tool
inventory. Reuse `SubtitleGridFolding`'s `DisplayRows`, `DisplayToSource`,
`SourceToDisplay`, `EnsureVisible` and
`presentation::BuildFoldedSubtitleGridWindow`, retaining source line IDs and the
existing document/history/selection authority. Register
`grid/fold/create`, `grid/fold/toggle`, `grid/fold/expand`, `grid/fold/collapse`,
`grid/fold/clear`, `grid/fold/expand/all`, `grid/fold/collapse/all` and
`grid/fold/clear/all` through the existing guarded dispatcher.

At that proposal baseline, the gap was visible in `src/ui/gacui/subtitle_grid.cpp`
(`Provider::Count`, `OnMouse`, `OnKey`) and
`src/ui/gacui/subtitle_document.cpp` (`QueryRows`). The shared reuse boundary is
`src/subtitle_grid_folding.h` and
`src/presentation/subtitle_grid_projection.cpp`; wx's existing commands are in
`src/command/grid.cpp`. This is an index/selection/viewport integration, not a
second fold-metadata codec.

The exp policy from `68a8f0f7c` is part of that contract: the shared
`Subtitle/Grid/Show Folding Column` option defaults to true, but the effective
gutter is absent when the preference is false or the document has no groups.
Hiding the gutter must not change persisted fold state, expand the document or
create an Undo step. Effective-width changes belong to the grid's geometry/cache
owner; unchanged fold-state geometry must not trigger unrelated remeasurement.

Proposed acceptance is one bounded, representative native workflow, not a claim
that it has run: load a multilingual, scrolling ASS with existing expanded and
collapsed groups; verify display/source mapping, mouse/range and keyboard
navigation, fold commands and hidden-gutter behavior; exercise supported row
operations around group boundaries; traverse Undo/Redo and ordinary successful
Save/reopen while comparing complete events, fold metadata and unrelated
extradata. Include no-group/create/hide/show/clear-last-group transitions and
separate profile visibility persistence from ASS fold-state persistence. Retain
settled geometry, images, input/state and full-file oracles under a fixed scene
deadline. This does not expand Save As exception handling, File.Replace
investigation, visual tools, automatic highlighting or column-width persistence.

For a later structural-row batch, exp's whitespace split (`5bce4603b`) and ASS
line-break Join (`7a197c303`) reuse
`subtitle_edit_ops::SplitTextByWhitespace` and
`JoinSelectionIntoFirst(…, JoinMode::WithLineBreaks)`. Unicode whitespace splitting
preserves timing/metadata and active identity while selecting fragments; ASS
line-break joining preserves every input boundary, including empty text. They
must not be conflated with plain duplication or space-separated concatenation.

## Historical checkpoint and priority (2026-09-29)

This section and the six-increment table record the 2026-09-29 baseline. Their
then-current wording does not override the 2026-10-20 reconciliation above or
the later focused topic documents. Validation results below remain bound to
their original source/configuration, not automatically to the companion exp merge.

- Merge `168e45c6a` integrates `exp` through `b6a99de3a`, retaining separate wx/GacUI host builds,
  the shared history/runtime boundaries and the new Lua hotkey migration.
- **Close the recorded Opus blocker**, not all Opus/device support. Shared fix
  `d0ad06f41` corrects raw Matroska sample timing and non-contiguous preroll.
  Both providers now retain 164832 samples and the 11232-sample origin. The
  standalone provider workflow and all four GacUI complex-media gates run with
  the unchanged owned media/oracle. See [closure and limits](gacui-opus-timing-repro.md)
  and [reproduction](gacui-media-seek.md).
- Live subtitle body/history, independent timing drafts, dialogue Audio Box,
  provider/async-seek/playback integration, XML pane layout and detached video
  are implemented. This is a useful editing/media vertical slice, not full wx
  application parity. [Dialogue contracts](gacui-dialogue-workspace.md) list the
  direct behavior evidence.
- `GAC-VIDEO-001` has the `a7c972217` native track-click correction and pixel
  regressions but still needs the original user scenario's acceptance.
  `GAC-VIDEO-002` remains open: a long-GOP Next burst is useful narrow evidence,
  not proof that the original sustained-Next display defect has been repaired.
- Full-window visual/interaction comparison, IME candidate placement, native
  clipboard and GPU/RDP/VM/physical A/V acceptance remain separate gates. The
  core fast-amend saved-checkpoint issue still uses the documented host snapshot
  path; this merge does not claim to fix that separate history issue.

### Merge validation (RelWithDebInfo/x64)

- `build-gacui`: built `AegisubGac`, the selected GacUI smoke executables,
  provider/core/C API probes and `test-core-link-audit`. All **22/22** selected
  GacUI CTests passed, now including `gacui_media_seek_smoke`; only the native
  clipboard suite remains intentionally excluded from this label selection.
- The separate provider/core selection passed **6/6**: `audio_timeline_smoke`,
  `aegisub_core_smoke`, `core_api_facade_smoke`, `core_c_api_smoke`,
  `core_c_api_shared_smoke` and `provider_manager_registry_smoke`. The audio
  timeline test includes all 16 file/provider/mode combinations.
- The whole-archive link audit ran successfully, and `dumpbin /dependents`
  found no wx DLL import in the rebuilt GacUI executable. This is a Windows
  dependency boundary check, not a cross-platform implementation claim.
- `build-dir`: rebuilt and ran `test-aegisub`: **2825 tests / 282 suites,
  2789 passed, 36 conditional skips, no failures**. Also rebuilt and ran
  `xaudio2_playback_smoke`: **1/1 passed**, including actual silent-device
  endpoint shrink/EOS extension and worker-starvation clock recovery.
- The initial full-unit attempt found seven hotkey-config fixture failures:
  its completed-migration list omitted the newly imported Lua migration.
  Updating that one fixture entry retained every exact assertion; no production
  behavior or assertion was weakened. The retained complex-media fixture was
  likewise adapted to the already-shipped live-body and visible-pane contracts.
- Merge-adapted C++ and the retained media E2E were formatted and checked with
  the separate `build-tidy` compilation database. No new modernize/performance
  diagnostics remain in those changes; existing dependency/style/analyzer
  diagnostics are not represented as clean analysis.

Fresh logs: `build-gacui/exp-merge-full-tests.log`,
`build-gacui/exp-merge-core-tests.log`, `build-gacui/exp-merge-imports.log`,
`build-dir/exp-merge-wx-final.log`, and `build-dir/exp-merge-xaudio2-test.log`.
GacUI process artifacts retain isolated-desktop/global-input/timeout metadata.
The XAudio2 device test uses silent PCM and does not exercise audible lip sync.

### Historical UI-1–UI-4 alignment plan (2026-09-29 checkpoint)

This table preserves that checkpoint's plan and wording. It is not the current
implementation inventory or priority order; use the
[migration master ledger](gacui-migration-ledger.md#scope-and-status) and its
[dependency order](gacui-migration-ledger.md#next-work-and-dependencies).

Earlier increments aligned individual operations and established the XML pane
skeleton. They did not complete a wx-versus-GacUI screen/interaction review.
Systematic alignment is now the next implementation workstream, ahead of probe
closure and further optional tool expansion. This checkpoint is planning and
integration, not a claim that a new visual redesign was implemented in this run.

| Order | Scope | Exit evidence |
| --- | --- | --- |
| UI-1 | Main window and dialogue workflow: pane proportions, three splitter bounds, minimum/narrow window behavior, toolbar/status placement, tab/focus order, selection/edit/save/undo | Paired wx/GacUI operation inventory; representative multilingual multi-row ASS plus real video/audio; reproducible layout/render/state artifacts across resize and supported DPI settings |
| UI-2 | Audio Box presentation and interaction: button grouping/icons/tooltips, sliders and scrollbar, enable/check states, mouse modifiers, shortcut focus, selection/frozen audition, automatic timing commit | Actual native widget input through a combined edit/audition/seek sequence; exact document/history and audio-position evidence; review of rendered controls rather than merely checking that callbacks exist |
| UI-3 | Video/grid/editor details: seek/Next/zoom, row navigation, native dialogs/popups, font/column/DPI behavior, body selection and IME boundary | Revisit the two reported video scenarios; paired workflow artifacts; explicit manual acceptance for OS IME/clipboard/physical presentation where isolated automation is not equivalent |
| UI-4 | Reassess probe closure, then remaining migration | Signed-off retained workflow checklist and a separate backlog for styles, ordinary tool dialogs, export, Automation/script UI, preferences, accessibility, packaging and platform backends |

Karaoke remains explicitly deferred from the current dialogue-timing scope.

### UI-1 first alignment increment (2026-09-29–30)

The [main-workspace alignment inventory](gacui-ui-alignment.md) now records the
wx/GacUI operation comparison and repeatable, strictly private-desktop review.
The GacUI status/activity and selection summary use a dedicated bottom row
outside the splitters. Body and time fields navigate on Tab/Shift+Tab rather than
accepting literal tabs; the supported narrow toolbar no longer leaves an
unlabelled Tools dropdown alone on a second row. The existing real-media process
scenario now includes a 24-row multilingual ASS, native text/time editing,
save/reload/undo/redo, exact unchanged-row checks, silent real-PCM audition and
whole-window pre-Present capture/layout artifacts at three sizes. Loaded video
activity identifies its accepted filename/provider rather than showing an
empty-state prompt beside decoded frames; the video-pane label is checked before
the captures without hiding higher-priority progress/error/warning messages.

This is **not UI-1 closure**. Only the current 120-DPI environment is measured.
The separately launched full-AV wx reference failed bounded startup even after its
current executable and decoder runtimes were staged: the retained native stack
places the wait in bootstrap-error dispatch/join handling, not an established
GPU-driver stall. A narrower subtitles-only wx reference did capture the same
multilingual ASS at three sizes; it is useful contrast, not AV parity. A successful
same-scenario wx AV reference, equivalent wx native
editing/focus evidence and other supported DPI/physical presentation acceptance
remain open. All automation stays off the active input desktop; there is no
fallback to global mouse/keyboard or clipboard input.

Fresh RelWithDebInfo/x64 validation passed all **22/22** selected non-native-
clipboard GacUI CTests and the complete C++ runner (**2825 tests, 2789 passed,
36 conditional skips**), with the C++ runner also isolated on a private desktop.
The alignment document records exact targets, current artifacts, formatter/tidy
scope, failures and remaining acceptance gates; these results do not replace the
failed wx AV comparison.

Automation and other new wx features arriving from `exp` are not counted as
GacUI UI capabilities until their host routing and actual interfaces are wired.
A feature percentage based on test counts or checked boxes would be misleading:
the build/runtime foundation is established for Windows, the three main editing,
video and dialogue-audio paths are usable, while full UI/tool/release migration
still has substantial unimplemented work.

## Purpose and baseline

This is an evidence tracker, not a declaration that the host probe or migration
is complete. Historical baseline: `476a425ea` (`gacui: Connect asynchronous video
sessions`). Workspace integration landed in `dafd23966`, following the shared GL
edge correction in `ca65b657e`. The timing increment, validated on 2026-09-21,
added selected-row timing and frame snaps. The audio increment adds
worker-owned audio opening and applied-line audition, with seven session/control
checks and four opt-in real-XAudio2 silent-PCM checks. Its final GacUI/core CTests
and full C++ regression run passed; the precise scope and remaining media gates
are recorded below and in `gacui-audio-session.md`. Historical results are not
substitutes for validation of later changes. The A/V increment connects
those sessions through a draw-gated, clock-driven transport; its exact acceptance
evidence is recorded in the playback section below and `gacui-playback.md`.
The waveform increment adds a shared-analysis mono view, timing-draft
interaction and selection audition. Its wx/full-C++ regression, final 16/16
selected CTests and separate actual-main lifecycle evidence are recorded in its
section below and `gacui-waveform.md`; these close only that narrow mono workflow.
The `a6e0543ec` document increment adds guarded New and initial row insertion/deletion,
including shared wx deletion ownership and native row-count refresh. Its 17/17
CTest and complete C++ results are recorded below and in
`gacui-document-operations.md`. The `3e9156999` duplicate/move/sort increment
has shared mutation and guarded Rows-menu integration, with its own fourteen
document checks, final 17/17 selected CTests and full C++ results recorded below.
The `0cce831b6` explicit row-clipboard increment has shared codec/model integration,
an injectable native service and guarded menu actions. Core and injected-host
checks passed narrowly, but native acceptance remains open after private-station
creation failed its environment prerequisite. The subsequent Paste Over increment
connects shared field/targeting policy and one history transaction to a native
field dialog. Its seven injected-clipboard/model/host groups, selected 19/19
non-native-clipboard CTests and complete C++ regression passed narrowly; the
native clipboard prerequisite stays open. The subsequent shared-hotkey increment
adds key-down-only routing for implemented editor commands, without enabling the
wx registry or closing remaining command/script workflows. The background-task
increment adds the existing runner/progress contracts, cooperative cancellation
and a read-only font-check consumer. Its scope and timer-reentrancy adaptation
are recorded below; historical results remain separate from current acceptance.
The rendering experiment reuses the existing Skia audio backend through the
shared composited GL surface. The following session-content increment connects
the original CPU worker to `AudioSession`, with source/request-checked immutable
payload delivery. The main-panel increment now selects that renderer in opt-in
ON builds, retaining the original timing/input control and adding mode switching.
The build option remains OFF by default; this is not a platform fallback or a
claim of full wx audio-tool parity. The workspace-command increment connects
implemented media actions to that same hotkey map and native Audio/Video menus,
with owned-popup, modal and draft protection. Each increment's evidence is
recorded below. The real-media acceptance increment exercises their combined
workflow through actual FFmpegSource and LsmasNative providers, retaining the
normal RAM audio cache and using a silent PCM-reading output sink. It adds no
new production media behavior or physical synchronization claim.

The user-authored migration plan distinguishes three levels:

1. **First task / empty-host probe:** independent build switches, pinned GacUI,
   native entry/theme, core linkage, and preservation of wx/core tests.
2. **Useful host and workflow increments:** runtime services, real subtitle grid,
   shared editing/history, and media. The media increment explicitly includes
   audio and timing, not only a video rectangle.
3. **Full migration and release switch:** ordinary dialogs, styles, export,
   Automation/script UI, remaining application behavior, then removal of wx only
   after retained workflows no longer need it.

Completing level 1 does not complete levels 2 or 3. Working separately in two
probe windows did not establish integration; the current `AegisubGac` workspace
now has its own combined-workflow checks, without closing the broader gates.
Probe closure is deferred until the current UI/interaction alignment is accepted.
Do not redefine that as "the targets currently present build successfully."
Items inherited from the full migration plan remain visible below; any boundary
requiring a product decision must be agreed, not relabeled as implemented or
removed from the checklist.

## Status vocabulary

- **Established:** implementation plus specifically identified acceptance evidence
  exists for that narrow requirement, not for all neighboring features.
- **Partial:** implementation or useful evidence exists, but the stated gate has
  remaining behavior or environment coverage.
- **Open:** no completion evidence has been established here.
- **Reported defect:** user-observed behavior takes precedence over narrower
  passing automated checks. Deferred means still open.

Checked boxes below apply only to the exact item stated. All unresolved gates,
including platform and release obligations, remain unchecked.

## Original six increments (historical 2026-09-29 snapshot)

This table preserves the original migration stages and their evidence at that
checkpoint. In particular, its tools/script/Preferences absence claims are
superseded by later ports indexed in the current matrix above; its remaining
acceptance gates have not been retroactively marked passed.

| Increment | Evidence at that checkpoint | Remaining gate at that checkpoint |
| --- | --- | --- |
| 1. Build and empty host | Independent `AegisubGac`, host switches, pinned Lite runtime, native entry and skin; prior wx-free/core link-audit checks. | Repeat clean-dependency and dual-host audits when the dependency graph changes; actual non-Windows builds remain open. |
| 2. Runtime integration | Shared `AppRuntime`, main queue, timers, isolated configuration, dialog adapters, and contextual cancellable background-runner service with a real read-only font-check consumer. | Positive native-dialog interactions, remaining consumers, locale/language behavior, and enabled optional runtime facilities. |
| 3. Read-only subtitle grid | Real ASS load, shared visible-row projection/layout/selection policy, bounded virtual rows and rapid-wheel regression checks. | Folding/display-row semantics beyond the implemented view, font/column/DPI invalidation coverage, and measured wx-versus-GacUI performance parity. |
| 4. Editing and history | Live body editing, shared history/save checkpoints, independent timing commits, selected/coincident timing gestures, row and clipboard-service operations. | Paired actual-host workflow/UX acceptance, IME and native clipboard, remaining ASS editing assistance and script operations. |
| 5. Media | Composited GL, real provider/async seek, libass overlays, CFR/VFR timing, Skia waveform/spectrum, dialogue Audio Box, draw-gated playback and detached video; the scoped complex-media/Opus gate is now passing. | Audio/video visual and interaction parity, the two original video reports, perceptual/physical synchronization, font/attachment and visual-tool workflows, platform/device recovery. |
| 6. Tools and Automation | Shared hotkey configuration, implemented editor/media routing, native menus/popups, background progress and read-only Check fonts; XML layout compilation. | GacUI still lacks most ordinary tool dialogs, styles, export, Automation/script UI, preference UI, accessibility, complete command/workflow inventory, packaging and eventual wx retirement. Merged wx implementations are not GacUI UI completion. |

## Detailed gates

### Historical integration priorities and branch ownership

The following records the reuse-first integration pass that led to the current
workspace. The next priority is the UI alignment sequence above; shared-media
fixes still belong on `exp`:

1. **Reuse the existing Skia + GL audio-display backend.** The current GacUI
   mono Direct2D waveform is an intermediate host slice, not a reason to build
   another spectrum renderer. Reuse `skia/audio` content analysis, worker,
   immutable tiles, upload payloads, frame model and `Presenter`. The presenter
   already accepts an external GL context token and an explicit framebuffer.
   Replace the wxGLCanvas/event/timer wrapper with a GacUI adapter, feeding its
   output into the same host-owned composited presentation design as video.
   Do not embed wx, add a visible independently-swapped GL child, or route the
   normal output through GPU readback. Reusing this audio path does not revive
   the separately deferred Skia video visual-tools work.
2. **Use the pinned framework's own GUI automation.** Prefer the available
   GacUI automation service, control/window inspection and native IO commands
   for complete keyboard, popup and modal scenarios. Existing owned key IO
   already delegates to the framework; extend those scenarios instead of
   introducing a competing input or event-pump framework. The pinned native
   `WindowsAutomationService` and `RunIOCommandOnWindowsNativeWindow` are
   available for this path; enable the service explicitly for development.
   Keep the native controller for GL surface acceptance rather than substituting
   a remote renderer. The full upstream unit-test harness has reflection and
   entry-point requirements and cannot simply be added to the production Lite
   target. Automation setup must match the pinned release's actual entry points.
   Native IO can activate its target, so private-desktop isolation and finite
   supervision remain required; an automation endpoint alone does not remove
   focus side effects. Do not switch desktops or use the interactive clipboard.
3. **Treat existing audio/video behavior as the shared baseline.** This worktree
   validates the GacUI integration: scheduling handoff, input, context ownership,
   composition and resource lifetime. It does not make a new audio clock,
   decoder, FFT implementation or a general playback redesign a prerequisite
   for the host probe. The existing XAudio2 estimated clock is a baseline
   observation, not by itself a reproduced GacUI regression.

Classify failures before changing code:

| Finding | Owning work |
| --- | --- |
| GacUI-only input, popup, dispatch, composition or lifetime defect | Fix in `exp-probe-gac`, with a host-level regression. |
| Confirmed shared provider, playback, analysis or rendering-logic defect | Retain a bounded reproduction; fix on `exp`, then merge the verified change into the probe. Do not repair the shared behavior opportunistically here. |
| Behavior-preserving build or adapter boundary required to reuse existing code | Integrate in the probe without moving source files, leaking GUI dependencies into core, or changing media semantics. |
| Cause not yet classified | Compare the existing host/backend and GacUI on equivalent input before assigning ownership; a missing test is not itself a shared-logic bug. |

The Skia backend is now wired into the configured main audio panel in opt-in ON
builds, with reusable wx-free build ownership and session-bound worker lifetime.
Implemented media commands now use the shared hotkey authority and native menus,
with exact display-focus contexts and owned-popup/modal guards. Remaining
dynamic-audio commands, complete menu navigation and broader codec/device
acceptance remain separate gates. The lossless same-file workflow below now
provides narrowly scoped actual-source evidence; preserve that reuse boundary
rather than duplicate the backend.
Keep shared dependencies read-only and `VCPKG_MANIFEST_INSTALL=OFF`; use a
separate dependency install tree if different package features are needed.

### Build, dependency and runtime boundaries

- [x] Keep new GacUI code under `src/ui/gacui`; do not move existing source files,
  create a hidden wx application, or put GacUI types/macros into shared core APIs.
  Evidence: `src/ui/gacui/CMakeLists.txt`, `cmake/Gacui.cmake`, existing core/runtime
  target separation.
- [x] Pin the GacUI subproject instead of following a moving branch. Current
  runtime is Release 1.4.1.2, commit
  `3f8b914a8f23d316314522871fa52cb532144e05`, with the Lite Windows source set.
- [x] Reuse `AppRuntime` and existing queue/timer/service interfaces. Named runtime
  checks include `MainQueueDispatchesAndContainsExceptions`,
  `UiTimerStopRestartAndDestructionRejectExpiredCallbacks`, and
  `ShutdownOrderDrainsThenClosesQueue`.
- [x] Isolate probe configuration from the user's editor profile; fail requested
  capabilities whose hooks are absent rather than install success-shaped stubs.
  Evidence: `RuntimeUsesIsolatedProfile` and
  `RuntimeRejectsRequestedCapabilitiesWithoutHostHooks`.
- [x] Re-run whole-archive core audit and the five core/facade/static C API/shared
  C API/provider-registry CTests for the workspace increment; the audit exited
  zero and all five CTests passed.
- [x] Complete the workspace increment's final wx/shared-GL rebuild and regression
  checks: wx `Aegisub` built, 12/12 GacUI/core CTests passed, and the full C++ suite
  passed. The current timing increment also rebuilt `Aegisub` and ran
  `test-aegisub` successfully, followed by its dedicated timing smoke and the
  existing GacUI/core tests (13/13).
- [ ] Keep clean-dependency/wx-free configuration audits and affected tests current
  when their inputs change; an ordinary static link is not a dependency audit.
  Preserve `VCPKG_MANIFEST_INSTALL=OFF` when reconfiguring an existing build that
  shares an installed dependency tree; use a separate install tree for changes
  to manifest features/triplets rather than modifying another build's packages.
- [x] Implement the existing `BackgroundRunnerFactory`/`ProgressSink` contracts
  as a contextual GacUI service, with worker callers, progress/log display,
  cooperative cancellation, original exceptions and shutdown/lifetime draining.
  Eight progress-smoke groups cover the real editor Check fonts consumer and
  native main queue/timers; the increment evidence is recorded below. Existing
  audio/video session-owned inline runners remain deliberately separate, rather
  than introducing modal waits into their asynchronous join paths. This does
  not establish every future tool consumer or bounded task cancellation.
- [ ] Validate affirmative/cancel/save-overwrite/directory native-dialog flows
  and locale selection. Invalid-lifetime tests and fake dialogs do not cover
  those native interactions.

### Subtitle document, grid and editing

- [x] Load real ASS data without replacing it with a reflected UI model. Preserve
  the accepted document on load failure or cancellation. Evidence:
  `FailedLoadPreservesDocument`, `CancelledLoadPreservesDocument`, and
  `AsyncLoaderCancellationWinsBeforeAndAfterWorkerCompletion`.
- [x] Bound retained visible-row data and use shared selection authority.
  Evidence: `LargeDocumentQueriesStayBounded`, `SelectionUsesCorePolicy`,
  `VirtualGridWheelFramesFillViewport`, and `VirtualGridScrollKeepsBoundedCache`.
  Very long visible fields still have transient full-string projection cost;
  retained-cache bounds are not a whole-process memory bound.
- [ ] Verify folding/projection behavior, column/font/display-option/DPI cache
  invalidation, and large-document cost against wx, not merely against a fixed
  cache-size assertion.
- [x] Use shared history for the first body-edit workflow, with UTF-16 bookmarks,
  no competing native text undo authority, explicit save and dirty guards.
  Evidence: `ModelFullTextApplyUndoRedoRestoresBookmarksWithoutImplicitSave`,
  `EditorControlsApplyUndoRedoSaveFullUnicodeText`,
  `EditorMultilineShortcutsRestoreReverseUtf16Bookmark`, and
  `EditorFailedCloseSavePreservesUnsavedAndExternalData`.
- [ ] Exercise equivalent editing sequences through actual wx and GacUI hosts,
  including old-row reference lifetime during commit/history restoration.
  Reusing a class plus unit tests is useful evidence, not complete UI parity.
- [x] Validate exact Start/End fields, selected-row timing, CFR/VFR snaps and
  atomic mixed text/timing Apply through shared history. The dedicated timing
  smoke passed six named checks, including invalid/save/cancel preservation,
  accepted-versus-queued frame selection, native undo suppression and actual
  libass timing-boundary pixels. Physical presentation remains a separate caveat.
- [x] Connect New, row insertion and selected-row deletion through shared
  history/selection/dirty guards. The document-operation increment uses the same
  deletion helper as wx; nine named host checks, six focused core cases and the
  final regression results are recorded below.
- [x] Connect duplicate/move/sort through the same history, selection and dirty
  contract. Shared duplication, shared moves, six existing comparators and
  guarded Rows-menu actions passed the five added row-order checks, final 17/17
  selected CTests and full C++ regression recorded below. Selected-only sorting
  acts on contiguous blocks. Live reorders preserve Shift-anchor identity;
  historical Undo/Redo retains the existing active-row anchor fallback.
- [ ] Accept explicit row Copy/Cut/Paste through shared parsing/history and
  guarded host clipboard transport. Shared core and six injected-host groups
  passed; native private-window-station creation failed before the probe could
  launch, leaving this gate partial. The native test remains enabled and failing,
  not silently skipped. V1 unrelated extradata carries IDs only, not portable
  definitions.
- [x] Connect field-selective Paste Over through shared targeting/field policy
  and one history transaction. Seven groups validate the model and guarded native
  field dialog with an injected clipboard: exact-time field changes, in-place
  identity/metadata preservation, no-ops, captured source and stale intent,
  native labels/pixels, Undo/Redo and queued-close lifetime. This does not close
  the separate native clipboard transport or physical-input parity gates.
- [x] Connect implemented editor/row-command hotkeys to the same menu dispatch,
  history, selection and dirty contract. Native down/up dispatch executes once;
  text and timing controls retain clipboard/input keys. Bounded evidence is
  recorded in the shared-hotkey section below, not native clipboard acceptance.
- [ ] Connect script mutations and remaining commands to the same contracts.
  Structural operations and copied fold metadata do not establish script
  workflows, folding UI or complete wx command parity.
- [ ] Accept real IME composition: start/update/commit/cancel, candidate placement,
  selection replacement, CJK and non-BMP input, focus transitions and shortcuts.
  Current tests call text/control APIs; correct Unicode text replacement does
  not prove Windows IME behavior. Use framework input support, not a replacement
  IME implementation; automated acceptance must not steal global input focus.
- [ ] Migrate ASS syntax coloring, completion, tips and spelling assistance with
  explicit behavior checks. A multiline text box is not evidence these exist.

### Media workflow and presentation

- [x] Preserve a single host presentation path. GL renders into a dedicated
  shared texture, then the parent composes video and controls together. The user
  confirmed that transparent flashes, disappearing chrome and resize slowdown
  did not occur in the accepted run. See `gacui-composited-video.md`.
- [x] Validate the actual composed image, alpha/black bars, clipping, fractional
  DPI, native sizing loop and both destruction orders. Evidence includes
  `CompositedSurfaceProducesOpaqueD2DPixels`,
  `CompositedSurfacePresentsDuringSystemSizingLoop`, and
  `CompositedSurfaceReleasesBothDestructionOrders` in both GL pipelines.
- [x] Select real providers and asynchronously request decoded frames. Evidence:
  `VideoSessionSelectsFFmpegSourceAndSeeksRealAviContainer`,
  `VideoSessionSelectsLsmasNativeAndSeeksRealAviContainer`,
  `VideoSessionRejectsStaleFrameAlreadyQueuedOnUiThread`, and
  `VideoSessionMarshalsTrackChoiceAndCancelsWithoutWaitingForReply`.
- [x] Initialize the populated edges of oversized GL texture allocations so
  linear filtering does not sample padding. Actual workspace pixels exposed the
  320 x 180 source / 512 x 256 allocation case; the shared renderer now replicates
  right/bottom/corner guard texels on full and edge-touching dirty uploads, without
  a CPU staging image. Evidence:
  `CompositedSurfaceReplicatesNpotSourceAndDirtyOverlayEdges`, both GL pipelines.
  This is a separate bug, not a resolution of either reported seek defect.
- [ ] Resolve both reported seek/picture defects below, then validate actual
  input routing and output pixels together under sustained input.
- [x] Integrate subtitle editor, media session and live libass rendering in
  `AegisubGac`'s `WorkspaceWindow`. Validate actual overlay pixels through
  Apply/Undo/Redo, explicit clear/restore, latest-snapshot video reopen, active-line
  selection seeking, and failed/cancelled document replacement. Evidence:
  `gacui_workspace_smoke`, seven named checks listed below.
- [ ] Establish shutdown while font initialization is deliberately still active,
  plus attachment/transient-font replacement coverage. The queued-load shutdown
  check and ordinary video reopen do not prove either case.
- [x] Establish the narrow audio-only applied-line audition path: per-open
  provider selection with existing cache policy, staged worker-owned source and
  player acceptance, progress/choice cancellation, applied subtitle timing,
  playback/stop/volume and strict output-error handling. Evidence: seven
  `gacui_audio_smoke` checks, four strengthened real-XAudio2 silent-PCM checks,
  final 14/14 GacUI/core CTests and full C++ regression results below. This is not
  an audio/video playback or audible-content acceptance gate.
- [x] Establish the narrow mono waveform/timing-draft
  surface: ready-prefix analysis, provider-free UI drawing, cancellation/capture
  bookkeeping, preserved body draft/caret, atomic Apply, and selection audition.
  Evidence: seven `gacui_waveform_smoke` checks, final 16/16 selected CTests,
  wx/full-C++ regression and separate actual-main lifecycle record below. This
  does not establish full audio-tool parity or perceptual playback quality.
- [ ] Complete spectrum rendering, multichannel display and remaining wx audio
  tooling parity. The new mono waveform surface does not establish these.
- [ ] Establish perceptual A/V acceptance, including real-media drift/seek,
  content and audible-output checks. Audio-panel audition remains audio-only;
  Play applied line in both panels uses committed timing, while Play selection
  explicitly auditions the timing draft without Apply. Deterministic clocks and
  rendered pixels do not establish audible synchronization quality.
- [x] Connect draw-gated A/V playback to the existing sessions with current audio
  clock identity, bounded startup/final gates, coalesced video requests and
  explicit failures. Evidence: the seven playback smoke checks below, including
  CFR/VFR output pixels and stale-request/source/error invalidation. This does
  not close waveform, audible synchronization or native seek-input defects.
- [ ] Validate video pointer input, capture/release, coordinate transforms among
  window/video/ASS spaces, visual handles/guides, separated windows, and their
  resource lifetimes. Do not assume ordinary UI overlays can bypass compositor
  ownership rules.
- [ ] Establish non-NVIDIA, integrated/hybrid GPU, RDP and VM behavior with real
  capability checks and tested compatible fallback paths. Current interop-only
  support is not universal; no automatic CPU/WARP fallback or device-loss/session
  recovery is implemented at this baseline.
- [ ] Establish Wayland and Cocoa platform builds and media/IME/input evidence.
  The current CMake entry explicitly rejects non-Windows/MSVC configurations.
  A working HWND adapter does not close these platform obligations.

### Tools, Automation, accessibility and release

- [ ] Inventory and migrate retained tools: ordinary dialogs, styles, export,
  script dialogs and remaining application behaviors. For each, record its shared
  operation, host UI, failure/cancel handling and acceptance scenario.
- [ ] Enable remaining command/hotkey, Automation factory/global script and export
  hooks for their consumers. Implemented editor actions now have a thin GacUI
  dispatcher; the wx command registry and Automation/export facilities remain
  disabled by probe entry points. Core availability and wx/headless tests are not GacUI UI
  coverage.
- [ ] Validate script-driven mutation through shared history plus script UI,
  cancellation and errors. Do not create a separate GacUI Automation engine.
- [ ] Adopt pinned XML-to-C++ generation for stable ordinary layouts/dialogs,
  keeping business logic in C++; verify regeneration consistency and explicit
  resource linkage. Handwritten C++ remains appropriate for experiments but does
  not establish the planned generated-resource workflow.
- [x] Retain reusable native debugging rather than relying on screenshots alone.
  Evidence: `tools/debug-cpp.ps1`, GacUI Natvis integration and host debug snapshots.
- [ ] Complete development-only automation against the pinned release's actual
  capabilities. Audit snapshots for revision, selection anchor, visible IDs,
  pending refresh ranges, requested/accepted/rendered frames and cache size.
  Distinguish application Automation scripts from test/debug automation.
- [ ] Establish accessibility behavior: keyboard-only navigation, names/roles,
  text/selection exposure, focus order, high-contrast/scaling and assistive-tool
  compatibility. Framework controls alone are not acceptance evidence.
- [ ] Establish packaging and fresh-machine launch: app-local provider/native
  dependencies, resource registration, profile behavior and uninstall/update
  assumptions. Manually copied local runtime DLLs prove only that test setup.
- [ ] Review redistribution obligations for the pinned GacUI runtime and other
  dependencies, retain required notices, and avoid assuming the upstream license
  is unmodified Apache 2.0. No new release permission follows from a local build.
- [ ] Measure old wx workflow performance and GacUI's additional conversion,
  layout, refresh and memory costs on equivalent inputs. Keep latency and visible
  correctness evidence distinct from successful API return codes.
- [ ] Switch release/default host and remove wx only after retained workflows
  pass without wx fallback. This is the original plan's final migration gate,
  not something already achieved by the first probe task.

## Open user-reported defects: final cleanup queue

The user requested recording these and deferring their repair until final
cleanup. They remain completion blockers; neither is marked fixed here.

| ID | Exact reported behavior | Missing acceptance evidence |
| --- | --- | --- |
| GAC-VIDEO-001 | Clicking the seek slider does not seek. | Native/GacUI pointer dispatch to the slider, requested and accepted frame transition, and visibly changed decoded output at the clicked position. |
| GAC-VIDEO-002 | Repeatedly clicking Next updates the seek/frame number, but the picture remains unchanged. | A burst through the actual Next input path, event-loop/render scheduling, and frame-distinct final pixels rather than only a changed numeric snapshot. |

At the baseline, `VideoWindowControlsOpenSelectProviderSeekAndCloseRealMedia`
sets the seek control's position directly and checks session/control state.
It does not simulate a pointer clicking the track or prove that every successful
session callback becomes a changed visible picture. The compositor pixel tests
exercise another path. Their success does not invalidate either user report.

After repair, add a bounded regression at the missing boundary and recheck native
resize, opaque black bars and parent chrome. Preserve the single-present design;
do not revive independent child-window swaps as a workaround.

## Recorded evidence and rules for closing gates

### Historical asynchronous-video baseline

The baseline's local records under `build-dir/artifacts/gacui-video-session`
show `RelWithDebInfo` results: six GacUI CTests passed, and `test-aegisub` ran
2,626 tests with 2,590 passes, 36 existing skips and no failures. The committed
video-session rerun contains 12 named process assertions. These are historical
baseline evidence, not a claim that newer working-tree changes have been tested.

### Established unified-workspace increment

`gacui_workspace_smoke` passed these seven checks with actual libass output and
the combined editor/video controls:

1. `WorkspaceOpensSubtitleAndVideoControlsWithRealLibassPixels`
2. `WorkspaceRejectsAlreadyQueuedSubtitlePacketAfterNewEdit`
3. `WorkspaceClearsRestoresAndPreservesLatestSubtitlePixelsAcrossVideoReopen`
4. `WorkspaceApplyUndoRedoUpdatesRealOverlayAndClearsOldGlyphs`
5. `WorkspaceActiveLineSelectionSeeksSharedTimelineAndReplacesOverlay`
6. `WorkspaceFailedAndCancelledSubtitleLoadPreservesMediaDocumentAndDraft`
7. `WorkspaceShutdownRejectsQueuedMediaLoadsAndDisconnectsDocumentSignals`

The output-level check exposed the NPOT padding defect instead of accepting a
changed frame counter as success. After the shared edge-guard fix, a bounded
`until-fail:5` run passed all five repetitions of each of
`gacui_workspace_smoke`, `gacui_video_default_smoke`, and
`gacui_video_compatibility_smoke`: 15 process runs total. The surface suites include
`CompositedSurfaceReplicatesNpotSourceAndDirtyOverlayEdges`; assertions were not
relaxed to pass the original workspace failure.

After removing temporary capture diagnostics, the empty-overlay assertions were
strengthened to require every RGB byte to equal zero. A final bounded
`until-fail:3` run passed all nine process executions of the same three suites.

Local records are under `build-dir/artifacts/gacui-workspace`. In the existing
`RelWithDebInfo` configuration:

- The built `aegisub_core_link_audit` whole-archive executable exited zero.
- `aegisub_core_smoke`, `core_api_facade_smoke`, `core_c_api_smoke`,
  `core_c_api_shared_smoke`, and `provider_manager_registry_smoke` all passed.
- The final wx `Aegisub` target built with the shared GL correction, and the full
  `test-aegisub` run passed 2,590 tests with 36 existing skips and no failures,
  under a 300-second total build/test deadline. The explicit shared host/runtime
  link contract remains intact.
- All seven GacUI CTests and five core CTests passed together (12/12); the
  subsequently strengthened workspace assertions and final surface-test source
  were rebuilt and passed the bounded nine-execution run above.
- The actual `AegisubGac` executable opened its identified `VczhWindow` workspace,
  resized from 1100 x 900 to 1400 x 940, responded to a message probe and exited
  normally after `WM_CLOSE` on an isolated desktop. No global input was used.

These results establish the stated workspace/renderer cases, not native slider
clicks, the reported sustained Next behavior, active-font-initialization shutdown,
attachment-font replacement, audio/timing, other platforms or full migration.

### Established timing increment

The implemented model/UI path now provides:

- Exact `h:mm:ss.mmm` Start and End fields. `ParseEditorTime` bounds the input
  before using the existing `AssCompat::ParseTime` and canonical `FormatTime`
  round-trip; it does not add a separate time parser. The accepted range is
  `0:00:00.000` through `596:31:23.647`. Abbreviated times, comma decimals, signs
  and noncanonical component formatting are not accepted by these probe fields.
- A combined Apply for active-row text and optional selected-row timing.
  `SubtitleDocument::ApplyEdit` validates both before document mutation and
  records one history entry. Timing-only operations reuse the same document and
  selection authority; invalid ranges and unchanged values must not create edits.
- Exact millisecond display, preserving an unchanged endpoint instead of
  reparsing a rounded centisecond display. ASS saving still uses the existing
  `LegacyRounding` output contract: values round to centiseconds, so very short
  exact intervals can collapse at save. This increment does not silently change
  saving to `FrameSafeProjection` or impose a ten-hour limit.
- Start/End snap buttons using the session's accepted frame rather than a newer
  queued seek target. The model reuses `Framerate::TimeAtFrame(START/END)`,
  `ProjectAssTimeForStorage`, and `SnapSelectionToVideoRange` for CFR/VFR boundary
  semantics, opposite-endpoint conflict adjustment and shared history.

Here "displayed frame" currently means the frame accepted by the synchronous
surface upload, not independently confirmed physical parent presentation.
This distinction is material while GAC-VIDEO-002 is open; the timing controls do
not by themselves prove the user is snapping to the picture visibly on screen.

The final build of `gacui-timing-smoke` passed all six named assertions in
`tests/smoke/gacui_timing_smoke.cpp`:

1. `TimingModelAppliesSelectedRowsWithBookmarksHistoryAndSaveProjection`
2. `TimingModelRejectsInvalidAndNoopWithoutMutatingHistory`
3. `TimingModelSnapsCfrVfrBoundariesAndPreservesFrameIdentity`
4. `TimingControlsValidateDraftsAndApplyTextAndTimingAsOneHistoryEntry`
5. `TimingControlsSnapDisplayedFrameInsteadOfQueuedSeekTarget`
6. `TimingControlsRenderFrameBoundariesAndPersistSnappedTiming`

The timing assertions include malformed/overflow/reversed drafts, unchanged
history, selected-versus-active row behavior, preservation across failed/cancelled
replacement and close, exact untouched milliseconds, suppression of native time
control undo stacks, one-step mixed-edit Undo/Redo, and saved/reloaded snapped
times. Pixel checks require all RGB bytes to be zero outside the subtitle range.
The queued-seek test withholds UI dispatch until a real decoder completion is
queued, then confirms the accepted frame is still the snap source.

Final timing-increment records are under `build-dir/artifacts/gacui-timing`, all
using the existing `RelWithDebInfo` configuration:

- `build-verified.log`: `AegisubGac`, `AegisubGacVideoProbe`, and all seven GacUI
  smoke executables built successfully.
- `tests-verified.log`: all eight GacUI CTests and five core CTests passed (13/13),
  including the strengthened timing smoke source, not an earlier binary.
- `build-core.log` and `full-cpp.result.txt`: wx `Aegisub` built and the full
  `test-aegisub` run completed with 2,626 tests total, 2,590 passed, 36 existing
  skips and no failures. Exit code was zero, timeout false, with a 300-second
  total deadline.
- Changed C++ files completed clang-tidy with exit zero and no newly introduced
  `modernize-` or `performance-` warnings; existing diagnostics remain. Final
  records include `tidy-editor-final.log`, `tidy-final.log`,
  `tidy-test-final.log` and the subtitle-model analysis record.

The timing CTest uses a 120-second process-tree deadline and a 135-second CTest
deadline. It runs on an isolated desktop through owned controls/framework APIs,
without global mouse/keyboard input, focus theft or desktop switching. These
results close only the narrow timing gate, not either user-reported video defect,
audio/playback, other platforms or the complete host-migration goal.

### Established audio-only audition increment

See `gacui-audio-session.md` for ownership, cancellation, cache, timing and device
verification boundaries. `AudioSession` keeps providers and players on one owned
worker, stages replacement opens until UI acceptance, and rejects cancelled or
superseded callbacks. `WorkspaceWindow` exposes open/provider/track choice,
applied-line audition, Stop, volume and close controls. Provider preference is
per request; the existing global cache policy is preserved without rewriting
`Audio/Provider`.

The dedicated `gacui_audio_smoke` passed all seven named checks:

1. `AudioSessionSelectsPcmAndPreservesConfiguredCachePolicy`
2. `AudioSessionPreservesAcceptedSourceAcrossOpenFailureCancellationAndSupersession`
3. `AudioSessionMarshalsTrackChoiceAndCancelsWithoutUiReply`
4. `AudioSessionClampsRangesRejectsUnreadyCacheAndTracksCompletion`
5. `AudioSessionCancelsPendingStartsOnStopCloseAndReplacement`
6. `AudioSessionOwnsPlayerLifetimeAndSuppressesDestroyedCallbacks`
7. `AudioWindowUsesAppliedSubtitleRangeWithFakePlayerAndVolume`

These use real generated PCM/cache cases and controlled source/player seams for
error, race, ownership and UI assertions. They do not silently count a fake
player as native device evidence. The separate `audio-playback-smoke` executable
uses the actual factory and XAudio2 output with only zero PCM bytes and zero
volume. Its strengthened final source passed four checks:

1. `RuntimeUsesIsolatedProfile`
2. `SilentPcmPlaybackStartsAdvancesAndStops`
3. `CancelledPrefillReturnsBeforeProviderRelease`
4. `CancelledPrefillNeverStartsAndNextGenerationSurvivesStaleStop`

The cancellation oracle requires two restart attempts but only one real start,
a stop before that start, zero engine-consumed samples before the replacement
starts, and positive consumed samples afterward. Required trace counters cannot
be missing or negative. This is a native output/control-contract check, not proof
of audible media quality, sample-content correctness or audio/video sync.

Final audio-increment records are under `build-dir/artifacts/gacui-audio`, using
`RelWithDebInfo`:

- `build-final.log`: `AegisubGac`, `AegisubGacVideoProbe`, all eight GacUI smoke
  executables and `audio-playback-smoke` built. `build-smoke-verified.log` records
  the final session-smoke cleanup rebuild.
- `tests-final.log`: 14/14 CTests passed (nine GacUI, five core), including all
  seven audio-session checks; the audio CTest took 2.80 seconds.
- `native-final-5e383a0262574fc5a93f83a29d62f07d`: final four-check native report
  and trace files, process exit zero, timeout false, no global input, a
  60-second outer deadline and a 45-second executable watchdog.
- `full-cpp-final.result.txt` and `full-cpp-final.stdout.log`: `test-aegisub`
  completed with 2,626 tests total, 2,590 passed, 36 existing skips and zero
  failures; wx `Aegisub` and `aegisub_core_link_audit` also built. The command
  exited zero without timeout under a 900-second total deadline.
- `core-link-audit.result.txt`: the whole-archive audit executable also ran and
  exited zero without timeout under a separate 30-second deadline.
- `main-process/result.json`: the actual `AegisubGac` process launched, resized to
  820 x 760 and closed normally with `WM_CLOSE` on an isolated desktop, exiting
  zero without global input. This checks native lifecycle, not layout pixels.
- Changed C++ files completed clang-tidy with exit zero and no newly introduced
  unsuppressed `modernize-`/`performance-` diagnostics. The cache-source test
  callback has one documented narrow suppression for the mandatory by-value
  `AudioProviderCreate` signature; existing diagnostics remain.
- A `WITH_XAUDIO2=OFF` configure produced no shared XAudio2 target, and the
  factory compiled without that backend macro. A complete no-audio host build
  was not performed and is not claimed.

`AEGISUB_ENABLE_AUDIO_DEVICE_SMOKE` defaults to `OFF`; enabling it registers the
60-second `audio_playback_device_smoke` CTest. The shared
`aegisub_audio_xaudio2` target and `aegisub_stage_xaudio2_runtime` deploy the
selected redist DLL beside wx/GacUI/test consumers without adding wx to the
GacUI dependency path. Missing native output is an explicit failure, not a skip.

At this audio-only baseline, waveform editing remained open; its subsequent
implementation and narrow final acceptance are recorded below. Perceptual
synchronized-playback acceptance, both reported video defects, non-Windows and
the full host/migration goal remain open.

### A/V playback coordination increment

The video panel now exposes Play, Play applied line and Stop, coordinating the
existing sessions rather than introducing another decoder or audio backend.
`gacui-playback.md` records first-draw/audio-start gates, clock identity and sample
timestamps, coalesced decode targets, final-frame acknowledgement, and invalidation
on Stop, seek, replacement, content updates and output failure.

The dedicated `gacui_playback_smoke` passed seven named checks:

1. `VideoPlaybackCoalescesClockBurstsWithoutStarvingInFlightFrames`
2. `VideoPlaybackInvalidatesSeekCancelContentReplacementAndDecodeFailures`
3. `AudioPlaybackIdentityRejectsPendingStoppedReentrantAndReplacedClocks`
4. `PlaybackWaitsForRealFirstDrawAndAcknowledgedAudioStart`
5. `PlaybackUsesOnlyCurrentAudioIdentityAndDrawsNaturalEndFrame`
6. `PlaybackSteadyClockHonorsCfrVfrBoundariesAndDistinctFinalPixels`
7. `PlaybackControlsBoundSeekBurstsAndInvalidateStopReplacementErrorAndShutdown`

These exercise the actual sessions, shared async provider, GacUI controls, and
composited surface with controllable video providers, a silent fake player,
bounded worker barriers and an injected timer/clock. The draw checks require
matching upload/draw identities and inspect frame-distinct retained GL output
pixels after the real D2D draw callback. They do not prove parent Present or
audible-device synchronization. Native Next/slider input defects remain open.

The tests additionally cover queued old errors before a newer seek, stopped
playback followed by subtitle clear, live source retirement before draining old
UI deliveries, a shorter audio source ending exactly at a video-frame boundary,
and terminal native-owner loss revoking coordinated audio. The supported logical
820 x 760 minimum is tested using the same preferred minimum as the main entry
and DPI-aware GacUI sizing. On the tested 125% DPI host this produced a native
1025 x 950 window and a visible 978 x 42 shared video target with correct frame
pixels; visible interactive controls stayed within their panels without overlap.
The preview is small at that minimum; these checks do not establish ideal UX.

Final `RelWithDebInfo` records are under `build-dir/artifacts/gacui-playback`:

- `build-final.log`: both GacUI entries and all nine GacUI smoke executables built.
  `build-playback-minimum.log` records the final strengthened playback smoke.
- `tests-verified.log`: all 15 selected CTests passed (10 GacUI process suites,
  including default/compatibility GL paths, plus five core/facade/C API/provider
  checks). Playback completed in 3.53 seconds; total CTest time was 25.42 seconds.
- `full-cpp-final.log` / `full-cpp-final.result.txt`: `test-aegisub` rebuilt the
  final shared-error tests and ran 2,638 tests in 269 suites: 2,602 passed,
  36 existing skips, zero failures; exit zero in 43.005 seconds under a
  300-second supervisor deadline. The preceding `full-cpp.log` also records the
  affected wx `Aegisub` rebuild. Eight new pure playback-policy tests and four
  queued-error/legacy-callback tests ran successfully.
- `build-core.log` / `core-link-audit.result.txt`: refreshed core smoke targets
  and whole-archive audit; the audit was executed and exited zero.
- `main-process/review-run-filtered`: the actual visible `VczhWindow` main entry
  started, responded, and exited zero after WM_CLOSE within ten seconds, on an
  isolated desktop without global input. A preceding harness attempt selected
  an IME helper window before the main window appeared; captured CDB stacks
  showed the application still in its normal message loop, not a shutdown hang.
- Changed-source clang-tidy logs are in this directory and the sibling
  `gacui-av` directory. All invocations completed; no new modernize/performance
  warnings remain in the changed code.

One strengthened minimum-size test initially bypassed the logical minimum by
forcing an 820 x 760 physical HWND at 125% DPI. It correctly failed the unchanged
draw assertion. The corrected test uses GacUI's DPI-aware declared minimum;
it does not remove the size/pixel assertions or change production layout.
Historical failing artifacts are retained rather than reused as final evidence.

### Established mono waveform and timing-draft increment

`AudioSession` now reuses the worker-owned mono display source and shared summary
cache for identity-checked, coalesced immutable ready prefixes. The UI owns no
provider; it composes waveform/range/cursor pixels into GacUI's parent target.
Incomplete decoded blocks remain unavailable rather than cached silence, and
completed EOF tails are clipped to the source. Display failures do not become
audio-output failures. Playback controls invalidate display work at read
boundaries; builds during playback still contend through existing provider
locks, and a native read already in progress can delay Stop or shutdown.

Dragging previews without editing the document; release stages timing while
preserving body text and caret. Apply/save use the existing atomic shared-history
path. Play selection auditions the staged range; Play applied line continues to
use committed timing. Pan/zoom and draft staging do not stop coordinated playback.
The pane is 210 layout units; the main entry's default is 1100 x 1040 with an
820 x 840 preferred minimum. These new dimensions supersede the earlier minimum
for this increment without rewriting historical playback-run evidence.

Requests are bounded to 8192 columns and one sample..1000 ms per column.
Samples-to-milliseconds conversion avoids multiplying a declared source extent
before division; column representability is checked before integer conversion.
Unsupported viewport positions report a recoverable zoom-out error rather than
repeating an invalid query on every audio notification. The shared cache's index
and touch metadata still scale with global source columns at the selected zoom:
bounded payload/request size is not constant whole-process memory.

The pinned GacUI capture-loss gap is handled by a window-local native adapter,
with ordinary mouse-up distinguished from cancellation and no global input hook.
Cancellation retires framework capture/button bookkeeping through the public
`DisconnectComposition` API, without synthetic clicks or focus restoration
during routed focus transfer, disabling or destruction.
Acceptance must cover subsequent clicks after cancellation, not just a cleared
drag flag. Full details and numeric/capture boundaries are in
[GacUI Waveform and Timing Drafts](gacui-waveform.md).

The dedicated `gacui_waveform_smoke` passed these seven named checks in its final
`RelWithDebInfo` run:

| Named check | Acceptance boundary exercised |
| --- | --- |
| `WaveformSessionUsesSharedSummariesForRealPcmSignals` | Real PCM, silence/peaks/averages, transient preservation, global viewport/zoom, EOF and invalid request isolation. |
| `WaveformSessionSeparatesReadyBlocksFromUnknownAudio` | Exact partial-decoding frontiers, unknown versus zero, final tail and worker-owned provider access. |
| `WaveformSessionRejectsStaleRequestsSourcesAndDestroyedCallbacks` | Supersession, queued cancellation, retained prefixes, source replacement, display-error isolation/recovery and shutdown. |
| `WaveformControlDrawsSignalSilenceUnknownAndTimelineMarkers` | D2D pixel distinctions, viewport/range/cursor mapping and local mouse/capture cancellation. |
| `WaveformPointerStagesPreservedDraftAndCommitsOneSharedHistoryEntry` | Body/caret preservation, timing staging/rejection, atomic history and save/discard workflow. |
| `WaveformRefreshPreservesPlaybackAuthorityAndAppliedAudition` | Playback-safe view updates and separation of committed-line versus draft-selection audition. |
| `WaveformWindowBoundsLongRecordingQueriesAndRecoversExplicitly` | Exact safe 64-bit duration, far-end one-sample column rejection, no automatic invalid-query retries and explicit viewport recovery. |

Evidence status for `RelWithDebInfo`, under `build-dir/artifacts/gacui-waveform`:

- **Executed:** `full-cpp-final.log` and `full-cpp-final.result.txt` record
  `cmake --build build-dir --config RelWithDebInfo --target Aegisub test-aegisub --parallel`.
  wx `Aegisub` built; 2,638 tests ran in 269 suites, with 2,602 passed,
  36 existing skips and zero failures. Exit zero in 59.389 seconds, no timeout,
  under a 300-second hidden-process supervisor. Existing configuration, empty
  build-time clang-tidy setting and `VCPKG_MANIFEST_INSTALL=OFF` were preserved.
- **Executed:** `build-final.log` records both GacUI entries and all ten GacUI
  smoke executables built, exit zero. `tests-final.log` records **16/16 selected
  CTests passed**, exit zero in 24.85 seconds: 11 GacUI process cases and five
  core/facade/C API/provider checks. The waveform CTest took 2.17 seconds.
  Its final named-check report is
  `build-gacui/artifacts/gacui-waveform-e5c9b8efabf344d5b4d7fab89a165c2a/waveform-result.txt`:
  seven PASS entries and `STATUS passed`. The waveform process supervisor has a
  120-second deadline and its CTest has a 135-second deadline.
- **Executed:** `main-process/final-run/lifecycle.txt` records actual
  `AegisubGac` main-window discovery after 194 ms, an 8.0427 ms responsiveness
  probe and normal close with exit zero on an isolated desktop. Global input and
  desktop switching were both false. Its 820 x 840 **physical** resize checks
  native lifecycle, not the declared logical minimum's layout or final pixels.
- Changed-source clang-tidy logs are retained in this directory; no new
  modernize/performance warnings were reported for the final changed sources.

This increment does not close spectrum/multichannel parity, audible-content or
perceptual synchronization, the two user-reported seek defects, other platform
and recovery gates, or the full migration goal.

### Document and initial row-operation increment (`a6e0543ec`)

The host now exposes guarded New, Insert before, Insert after and Delete lines.
New prepares fresh application defaults and resets document-local history only
after the unsaved-change decision. Insert/Delete refuse both text and timing
drafts rather than silently applying or discarding them. Explicit Save retains
the established Apply-before-I/O semantics: if a valid draft is applied and the
write then fails, New is cancelled and those edits remain in the original dirty
document/history. Cancelled Save As and invalid drafts do not apply changes.

Deletion mutation and successor/default-row policy are extracted from the wx
command into `subtitle_editor_ops::DeleteSelectedLines`, with removed objects
retained through observer callbacks. Insertion reuses the existing shared timing
helpers. GacUI rebuilds borrowed rows and selection before recording a structural
commit, and informs the native arranger of row-count changes before refreshing
realized properties. Undo/Redo follows the same count-change path.

The new actions fit the existing minimum without adding another toolbar row.
Existing document notifications feed libass/media updates; the single-parent
composition invariant remains unchanged. Detailed contracts and evidence are in
[Document and Row Operations](gacui-document-operations.md).

Final evidence, all `RelWithDebInfo`, is retained under
`build-dir/artifacts/gacui-document-ops`:

- `build-all-final.log`: both GacUI entries, all eleven GacUI smoke executables
  and the five core smoke targets built successfully.
- `tests-all-final.log`: **17/17 selected CTests passed** in 27.07 seconds,
  including the nine-check document-operations suite in 2.13 seconds. Its native
  row checks read actual cell text/timing/style and highlights, not just IDs
  derived from the document. Pixel checks cover live subtitle changes.
- `full-cpp-final.log` and `full-cpp-final.result.txt`: wx `Aegisub` built and
  `test-aegisub` ran **2,644 tests / 269 suites; 2,608 passed, 36 existing skips,
  zero failures**, exit zero in 61.611 seconds under the 300-second supervisor.
  This includes six new shared-deletion cases. Existing configuration and
  disabled manifest installation were preserved.
- `main-process/validated-run/lifecycle.txt`: actual `AegisubGac` startup,
  responsiveness and normal close passed on an isolated desktop, with no global
  input or desktop switch. Its physical resize is not logical layout or final
  presented-pixel evidence; logical bounds/overlap are checked in the new smoke.

These records establish the narrow New/Insert/Delete workflow, not the remaining
row operations, actual-host wx parity, either reported video defect, real IME,
platform/recovery obligations or complete host migration.

### Established duplicate, move and sort increment (`3e9156999`)

The existing document adapter now delegates duplication to the same extracted
`subtitle_editor_ops::DuplicateLines` used by wx duplication/frame splitting.
Each contiguous selected run is copied after its originals with fresh dialogue
IDs. Complete copied fold groups receive fresh group IDs, partial copied fold
markers are stripped, and unrelated extradata is retained. GacUI selects the
copies, makes the first copy active and records `COMMIT_DIAG_ADDREM`; the helper
does not own history or host selection.

Move delegates to existing shared Up/Down operations. Sort delegates to the six
existing `AssFile` comparators, either across all lines or independently within
each contiguous selected block. Order-only changes use `COMMIT_ORDER`, preserve
active/selected IDs and text caret, and rebuild the borrowed index before commit
observers. Empty selected scopes, boundary moves and already sorted scopes do
not alter history, dirty state or revision. A live reorder also remaps the
Shift-selection anchor by dialogue identity. The existing history bookmark does
not store that separate anchor: Undo/Redo still falls back to the active row.

The **Rows** dropdown uses the existing top-toolbar space, with no additional
toolbar row or increased minimum. Actions refuse pending loads and unapplied
text/timing drafts at both the UI and method boundary. Native cells refresh on
same-count reorders; duplicate uses the established count-change path. Existing
media sources and the parent-composited video path are unchanged. Preservation
of fold metadata is not acceptance of folding UI or display-row parity.

The document-operation smoke adds five checks to the earlier nine:

1. `DocumentDuplicateUsesFreshRunCopiesAndSharedHistory`
2. `DocumentMovePreservesIdentityBookmarksAndBoundaryNoOps`
3. `DocumentSortUsesStableKeysAndSelectedRunScope`
4. `DocumentRowsMenuRoutesCommandsAndPreservesDraftGuards`
5. `DocumentReorderRefreshesNativeCellsAndLiveOverlay`

These include independent permutations for every comparator and selected-block
scope, stable ties, live next-Shift behavior, fresh copied/fold identities,
actual native row labels/highlights and same-layer drawing-order pixels. Empty
selection is exercised on an empty-event document; the public policy prevents
deselecting the final selected row of a nonempty document. Native popup closure
is checked after bounded, targeted dispatch of the owned windows' posted
`WM_CLOSE` messages, not a general queue pump or synthetic global input.

Final evidence, all `RelWithDebInfo`, is under
`build-dir/artifacts/gacui-row-order`:

- `build-all-final.log`: both GacUI entries, all eleven GacUI smoke executables
  and the five core smoke targets rebuilt successfully.
- `tests-all-final.log`: **17/17 selected CTests passed** in **28.03 seconds**,
  exit zero; the expanded fourteen-group document case took **2.48 seconds**.
  Its named report is
  `build-gacui/artifacts/gacui-document-ops-5513d313487e4ee9a8493934a5388bff/document-ops-result.txt`.
  The exact-source narrow run also passed 1/1 CTest, fourteen groups, in
  2.65 seconds (2.66 total), recorded in `build-final.log` and `test-final.log`.
- `full-cpp-final.log` / `full-cpp-final.result.txt`: wx `Aegisub` built and
  `test-aegisub` ran **2,651 tests / 269 suites; 2,615 passed, 36 existing skips,
  zero failures**, exit zero in **48.619 seconds**, no timeout under the
  300-second supervisor. All seven new shared duplicate regressions passed.
  Existing build configuration and disabled manifest installation were retained.
- `main-process/final-run/lifecycle.txt`: latest actual `AegisubGac` discovery
  after 215 ms, responsiveness in 5.6174 ms, resize and normal close with exit
  zero. The isolated-desktop check used no global input or desktop switch;
  physical resize remains lifecycle rather than logical-layout/scan-out proof.

These records supersede pending acceptance for this narrow increment without
rewriting the historical `a6e0543ec` evidence. The detailed current contracts and
evidence boundaries are in
[Document and Row Operations](gacui-document-operations.md). Framework-event
native popup checks and retained GL readback do not establish physical input or
scan-out. Clipboard/script operations, historical range-anchor parity, actual-host
wx parity, real IME/accessibility, both reported seek defects, platform/recovery
obligations and the complete migration goal remain open.

### Explicit row clipboard increment (`0cce831b6`): partial, native prerequisite unmet

The Rows menu now offers Copy selected lines, Cut selected lines and Paste lines
through an injected `RowClipboard` transport. Shared `subtitle_clipboard` codec
logic is extracted from wx: ordinary ASS output keeps legacy projected times;
the existing private exact payload retains milliseconds and separate fold data
describes complete copied groups. Exact parsing falls back to the existing
explicit-row ASS/plain-text behavior. Paste prepares fresh-ID owned rows before
history, then inserts before active (or into an empty loaded event list), restores
valid complete groups with fresh IDs, and publishes coherent rows/selection.

GacUI opts into preserving empty event baselines in shared history so first
Paste/Undo does not synthesize a row. Existing wx callers retain default-row
normalization. Cut writes successfully before shared deletion. Draft/loading
guards and post-native-call revision checks prevent stale-intent mutation.
Multi-format clipboard publication is not atomic, so partial native publication
still reports failure and leaves cut rows intact. Refresh does not poll the
clipboard, and ordinary text-box shortcuts remain separate.

Clipboard V1 retains unrelated **numeric extradata references only**, not source
definitions or an ID remapping table. Destination collisions and unknown IDs
retain existing behavior; successful row transfer is not cross-document metadata
equivalence. The format does not import style/font/attachment resources. At this
clipboard baseline, Paste Over UI, row hotkeys, script mutations and folding UI
parity remained open. The later increment below adds guarded Paste Over, without
closing those other gates.

Host workflow tests inject an in-memory clipboard. The native probe is a separate
plain Win32 process on a fresh private window station/desktop, independently
rejecting `WinSta0` and mismatched identities before any clipboard access. Its
lock-holder child repeats that verification. The supervisor performs no clipboard
operations, keeps the private object handles alive through cleanup and starts
the probe suspended before assigning its kill-on-close job. It never switches
the visible desktop or injects global input; every process wait is bounded.

The initial native CTest failed before launching its executable: uniquely named
station creation returned **`ERROR_ACCESS_DENIED` (5)** under this non-elevated
token. Named station creation requires authority documented by
[CreateWindowStationW](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-createwindowstationw).
A clipboard-free same-token automatic-name `CWF_CREATE_ONLY` diagnostic found
an existing station and returned **`ERROR_ALREADY_EXISTS` (183)**; it was not
reopened or reused. The supervisor keeps named `CWF_CREATE_ONLY`, rich native
error diagnostics, and the same isolation contract. No elevation, alternate
token, shared-station or interactive-clipboard fallback is attempted.

Current narrow evidence, `RelWithDebInfo`, under
`build-dir/artifacts/gacui-clipboard`:

- `build-all-final.log`: both GacUI entries, all thirteen GacUI smoke executables,
  five core smoke targets and the whole-archive audit target built.
- `tests-all-final.log`: **18/19 passed; 1 failed**, **31.89 seconds**, CTest exit
  **8**. The enabled native test failed station creation in 1.36 seconds; all
  other selected cases passed. Injected clipboard passed six groups in
  **2.16 seconds**; document operations passed fourteen groups in **2.71 seconds**.
  The failing case was not disabled, removed or converted to a skip.
- `test-first.log`: the injected GUI clipboard smoke passed **six named groups**
  in **2.31 seconds**, while the native supervisor failed its prerequisite.
  This paired run was **1 passed / 1 failed**, not complete clipboard acceptance.
- `full-cpp-final.log` / `full-cpp-final.result.txt`: wx `Aegisub` built and
  `test-aegisub` completed **2,663 tests / 270 suites; 2,627 passed, 36 existing
  skips, zero failures**, exit zero in **77.873 seconds** under the 300-second
  supervisor deadline. This includes eleven shared-codec regressions and the
  new opt-in empty-baseline history case.
- `focused.stdout.log`: the codec/history tests and fixture passed **13/13** in
  **3.73 seconds**.
- `core-link-audit.log`: the whole-archive core audit was executed, exit zero.
- `main-process/final-run/lifecycle.txt`: latest main discovery after 201 ms,
  responsiveness in 7.5478 ms and normal close with exit zero, with no global
  input or desktop switch. Lifecycle does not establish native clipboard use.

The native clipboard test **body has not run**; its enabled CTest remains a
visible environment-prerequisite failure, not a pass or skip. The final inner
exception is retained in
`build-gacui/artifacts/gacui-native-clipboard-af3911be6598479c808de16c36352b77/native-supervisor-error.txt`.
A separate bounded invocation verified only the early refusal of explicit
`WinSta0`, with expected exit 1 before clipboard APIs; see
`native-guard/guard-result.txt`. This is safety-gate evidence, not adapter
acceptance. An all-smokes-passing result is not claimed. A
supported environment able to create a fresh private station is still needed.
GUI tests do not read/write interactive clipboard contents; ordinary GacUI
format/listener registration is not claimed absent. Details and the six named
GUI checks are in [Document and Row Operations](gacui-document-operations.md).
This partial evidence does not close actual cross-application wx/GacUI clipboard
parity, broader editing/media gates, real IME/accessibility, reported seek defects,
platform/recovery or migration.

### Field-selective Paste Over increment: bounded host acceptance

The model adds `PreviewPasteOver(source_count)` and `PasteOverLines(data, fields)`
through shared `paste_over_policy::BuildPlan` and `ApplyFields`. A single selected
row targets downward from active (even active outside selection); multiple rows
target only the sorted selection. The plan exposes capacity and confirmation
needs: single-selection overflow, or any multi-selection count mismatch. Empty
input has no targets. Accepted mismatch uses only the available source/target
pairs and leaves unmatched destination rows untouched.

The shared mask retains the eleven wx fields and legacy-mask normalization.
Time change detection compares exact milliseconds. The document prepares target
value payloads before history and edits existing rows in place, preserving IDs,
order, row count, extradata, selected/active identities and live range anchor.
No fields, targets or changed values is a true history/revision/dirty no-op.
One accepted operation records `COMMIT_DIAG_FULL`; only a changed active body
clears the text caret. Fold restoration is disabled and no style/font/attachment
resources are imported from clipboard rows.

The Rows menu now opens a guarded native GacUI field chooser with eleven fields,
All/None/Times/Text presets and accepted-mask persistence. The 400 by 500 client
minimum accounts for GacUI's custom title bar; acceptance inspects all eighteen
actual child-control bounds for fit and nonoverlap. The host retains captured
data/revision across mismatch and field choice, rejects stale document/selection/
load/draft intent and never rereads on Apply/Redo. Modal completion is queued
until the owner has been restored, with duplicate/normal-close guards while
pending and lifetime rejection after editor destruction. Parent-owned composited
video presentation is unchanged; no new provider access on paint or Present.

Final `RelWithDebInfo` evidence under
`build-dir/artifacts/gacui-paste-over/`, preserving existing configuration and
`VCPKG_MANIFEST_INSTALL=OFF`:

- `test-final.log`: the final `gacui_paste_over_smoke` passed 1/1 in 2.43 seconds,
  emitting seven required groups and `STATUS passed`. The timeout is 120 seconds
  in the supervisor, 135 seconds in CTest. Independent row expectations,
  noncontiguous targets, mismatch decisions, saved history, native labels and
  actual libass pixels are checked. Captured clipboard replacement, independent
  timing-draft blocking, no-op frame/history behavior and both queued/open-dialog
  destruction paths are covered. Exact group names and details are recorded in
  [Document and Row Operations](gacui-document-operations.md).
- `tests-regression-final.log`: the explicitly selected non-native-clipboard
  GacUI/core subset passed **19/19 in 32.43 seconds**, exit zero. Paste Over
  passed again in 2.39 seconds. `gacui_native_clipboard_smoke` was explicitly
  excluded from this invocation; this is not an all-native or 20/20 result.
- `testagent-core/focused.stdout.log`: twelve shared policy cases plus setup
  passed **13/13 in 1.52 seconds**, including each independently selected field
  and sub-centisecond time differences.
- `full-cpp-final.log` and `.result.txt`: wx `Aegisub` and `test-aegisub` built;
  the complete C++ suite ran **2,670 tests in 270 suites, 2,634 passed, 36 existing
  skips, zero failed**, exit zero in **40.173 seconds**, with a 300-second bound.
- `core-link-audit.log`: whole-archive core audit executable ran, exit zero,
  0.122 seconds under a 30-second bound.
- `main-process/final-run/lifecycle.txt` and `supervisor.result.txt`: latest
  actual-main discovery in 253 ms, responsiveness in 3.9091 ms and normal close
  with exit zero. Supervisor exit zero in 1.609 seconds under a 90-second bound;
  no global input or desktop switch. This remains lifecycle-only evidence.

The native clipboard test remains registered and enabled. Its earlier
environment-prerequisite failure is unchanged and was not rerun for this
increment; no elevation, shared-station fallback or silent gate closure is
implied. The successful GUI checks use an injected clipboard, framework events
and isolated owned surfaces, not native clipboard contents or global input.
Actual wx/GacUI interaction parity, row hotkeys, script mutations, portable V1
extradata, native clipboard acceptance and other migration obligations remain
open.

### Shared hotkey configuration and editor-command routing

The wx hotkey loader, migration sequence and chord formatter now live in the
wx-free application runtime. Both hosts retain authoritative user maps, existing
context/key conflict rules, legacy backups and migration stamps. GacUI constructs
its own extended default bytes for Apply and the redo alias without adding
unknown commands to wx defaults or overlaying existing valid user files.

Editor menus/buttons and keyboard now share an actual-command dispatcher. The
pinned framework runs `previewKey` on both down and up, so host commands instead
use a key-down-only shortcut manager, with prior-manager delegation/restoration.
Enabled `Always`, focused context and `Default` matching retain their existing
priority. The exact host context is used only when no shared command matched;
unsupported commands are not replaced with approximate operations. In
particular, default Ctrl-D remains the migrated split-before command rather than
being relabeled as plain Duplicate.

Recognized disabled/repeated/modal-blocked actions do not mutate state. Keyboard
row actions require grid focus. Text controls retain ordinary editing, clipboard
and navigation, including Ctrl-Shift-V and Ctrl+Alt/AltGr ambiguity. Neither an
active row nor an entire media panel is used to invent a keyboard context.
The owner rejects chooser-open and queued-completion commands, and editor
teardown detaches its manager before destroying its callbacks.

The dedicated smoke requires these six groups:

1. `HotkeysLoadAuthoritativeConfigAndDispatchKeyDownOnlyOnce`
2. `HotkeysRespectSharedContextAlwaysAndLiveRemapping`
3. `HotkeysConsumeDisabledCommandsAndRestrictRowEditsToGrid`
4. `HotkeysLeaveNativeTextInputAndClipboardShortcutsUntouched`
5. `HotkeysRetainGridNavigationAndSharedRowHistory`
6. `HotkeysRejectModalPendingAndDestroyedEditorCommands`

Native IO is restricted to the supervisor's noninteractive private desktop and
bounded native async completion. Text clipboard checks stop at a control
preview sentinel before native content access. The existing editor Unicode/
reverse-bookmark and document New-key tests now exercise real native down/up
routing rather than manually executing a single preview event. These checks do
not establish physical input, real IME, non-US layout or native clipboard parity.
Detailed configuration, command names and timing/ownership rules are in
[Shared Hotkeys and Editor Commands](gacui-hotkeys.md).

Final evidence under `build-dir/artifacts/gacui-hotkeys`, using the preserved
`RelWithDebInfo` configurations and `VCPKG_MANIFEST_INSTALL=OFF`:

- `build-final.log`, `build-regression.log` and `build-io-correction.log`: both
  GacUI entries, all fourteen non-native-clipboard GacUI smoke targets, five core
  smoke targets and the whole-archive audit target built. The audit target also
  executed its whole-archive binary successfully, not just its linker.
- `tests-regression-final.log`: **20/20 explicitly selected GacUI/core CTests
  passed in 35.12 seconds**, exit zero. `gacui_hotkey_smoke` passed its six groups
  in **1.80 seconds** under the 120-second supervisor/135-second CTest bounds.
  The native clipboard test was explicitly excluded, remains enabled, and is
  not included in this total.
- `test-io-correction.log`: the changed hotkey/editor/document-operation group
  passed **3/3 in 6.32 seconds**. The preceding integrated attempt was 19/20:
  the native IO syntax rejected the transport fixture's F24 key name. Its
  previous-manager sentinel now uses supported F1 while the direct F24
  conversion assertion remains; the character-phase and state assertions were
  not removed. Diagnostic output and the earlier failure are retained in
  `test-io-diagnostic.log` and `tests-regression-before-io-correction.log`.
- `build-wx-full-tests-final.out.log`: wx `Aegisub` and `test-aegisub` built;
  the complete suite ran **2,682 tests in 272 suites, 2,646 passed, 36 existing
  skips, zero failed**, exit zero. The suite itself took **27.748 seconds**.
  The final tidy/build/focused-test chain finished within its 300-second bound.
- `ctest-hotkeys-final.out.log`: **26/26** focused factory/chord/existing hotkey
  and migration CTests passed in **3.11 seconds**, including fixture setup and
  the twelve newly added tests. Existing skip reasons are retained in the full
  log; no test was deleted or relaxed to obtain the result.
- `compile-boundary-audit.json`: the new shared factory has only its runtime
  entry, the keyboard adapter has only its host entry, and none of the 188 core
  compilation entries has wx/GacUI usage flags. The executable static-import
  audit also found no wx imports; this is not a clean dependency installation
  or proof about arbitrary later dynamic loading.
- `main-process/final-run/lifecycle.txt` and `supervisor.result.txt`: actual
  `AegisubGac` discovery after **257 ms**, responsiveness **9.0326 ms** and normal
  close with exit zero. The isolated supervisor finished in **1.672 seconds**
  under a 90-second bound, without global input or desktop switching. This
  remains lifecycle rather than full interaction or presented-pixel evidence.

Changed C++ sources were checked against the separate `build-tidy` database.
New code has no new modernize/performance warnings; other existing diagnostics
remain. The native clipboard station-creation prerequisite, both deferred seek
issues, real IME/accessibility/non-US input, remaining command/media/mouse
bindings and preference UI, scripts and wider migration gates remain open.
The goal is not complete on the strength of this editor-command increment.

### Cancellable background tasks and read-only font checking

The editor now supplies the existing `BackgroundRunnerFactory`,
`BackgroundRunner` and `ProgressSink` interfaces through a contextual GacUI
service. UI and worker callers use the real main queue; work runs on a joined
background thread. The dialog coalesces progress, retains selectable Unicode
logs, closes successful no-log work automatically, and requires acknowledgement
for completed reports. Cancel, Escape and native close request cooperative
cancellation without destroying an active worker's sink. Original exceptions
survive cleanup and take precedence over a simultaneous cancel.

The modal uses the framework's `ShowModal`/`RunOneCycle` pattern. Task captures
are released before publishing completion because their finalizers can invoke
the UI. Disabled owners reject close before joining loaders. Expired lifetimes
and native quit drain already accepted callbacks while joining, finish owned
modal cleanup and preserve outer-loop shutdown. Cancellation is cooperative,
not a claim that arbitrary native work finishes within a deadline. Existing
audio/video opening runners keep their separate asynchronous ownership contract.

The real consumer is **Tools > Check fonts...**, using the host-only command
`gacui/tool/check-fonts`, not the full wx font-collector command. It resolves
fonts from a detached applied `AssFile` snapshot with a per-run platform
`FontCollectorSession`, preserving document/history/selection/caret/file state.
The report includes missing styles/fonts, usage, synthetic styling and missing
glyph codepoints. No fonts are copied or packaged; neither the full collector
UI nor other tools/scripts become implemented merely by adding this consumer.
See [Background Tasks and Font Checking](gacui-background-tasks.md).

The new progress smoke requires eight groups:

1. `ProgressRunsWorkerAndDisplaysNativeStateThroughRuntime`
2. `ProgressRetainsCompletedLogsUntilAcknowledgedAndResetsReuse`
3. `ProgressCancelAndWindowCloseWaitForWorkerExit`
4. `ProgressPreservesWorkerErrorsAndErrorWinsCancellation`
5. `ProgressFactoryMarshalsWorkerCallersAndRejectsUnavailableOwners`
6. `ProgressRejectsReentrancyAndDrainsLifetimeCallbacks`
7. `ProgressDefaultEditorFactoryRunsReadOnlyFontConsumer`
8. `ProgressShutdownDrainsAcceptedCallbacksAndRepostsQuit`

The factory test exposed a real pinned-runtime defect: `ExecuteAsyncTasks`
removed due timers into an outer stack-local list before ordinary callbacks.
A callback entering a modal loop stranded those timers until the worker's gate
expired. `cmake/GacuiAsyncDelay.cmake` now produces a fingerprint-checked
build-local source copy that leaves due timers pending until each actual claim.
Claims recheck cancellation, rescheduling and nested execution, while preserving
bounded entry snapshots and reverse-registration order. The vendor submodule
and gitlink remain unchanged. Two runtime-smoke groups cover seven finite,
sleep-free native-service scenarios:

- `NativeAsyncNestedDrainsExecuteDueTimersExactlyOnce`
- `NativeAsyncPendingDelaysRespectCancellationRescheduleAndEntrySnapshot`

Evidence is retained under `build-dir/artifacts/gacui-progress`, preserving the
existing `RelWithDebInfo` configurations and `VCPKG_MANIFEST_INSTALL=OFF`:

- `build-regression-final.log`: both GacUI entry targets, all sixteen GacUI
  smoke targets (including the registered native-clipboard binary), the five
  core/facade/provider smoke targets and whole-archive audit target built.
- `build-ack-final.log` and `test-ack-final.log`: the final progress smoke was
  rebuilt, then passed **five consecutive executions in 15.47 seconds** with
  `until-fail:5`, not retry-until-pass. Each requires all eight groups and
  `STATUS passed`, with a 120-second supervisor/135-second CTest bound.
- `tests-regression-final.log`: the final explicitly selected non-native-
  clipboard GacUI/core subset passed **21/21 in 39.17 seconds**, exit zero.
  Progress passed in **3.28 seconds** and runtime in **1.79 seconds**. The
  native-clipboard test remains registered/enabled but is explicitly excluded;
  this total does not claim all native acceptance passed.
- `wx-regression-summary.json` and `wx-regression-full.out.log`: wx `Aegisub`
  and `test-aegisub` built; the full C++ suite ran **2,682 tests in 272 suites,
  2,646 passed, 36 existing skips, zero failed**, exit zero. The suite took
  **31.260 seconds**; the command finished in **60.800 seconds** under its
  300-second supervisor. Later corrections touched only GacUI adaptation and
  host tests, not the shared/wx sources exercised by this run.
- `core-link-audit-final.summary.json`: the actual whole-archive executable
  ran successfully, exit zero in **128 ms**, under a 30-second bound.
- `build-boundary-audit.json`: each new production source has only a host
  compile entry; the adapted runtime has one generated-source entry and no
  direct original-source entry. The 188 core, 64 libaegisub, 10 AppRuntime and
  one font-collector entries have no GacUI/wx usage flags. The submodule and
  gitlink retain `3f8b914a8f23d316314522871fa52cb532144e05` unchanged. This is
  a compile-boundary check, not a clean dependency installation.
- `main-process/run-39af9ff23a7a4ddc8ffad5c65a42a04e`: the actual main window
  was identified after **208 ms**, resized to verified **1000 x 900** and
  **1200 x 1060** bounds, responded in **0.3503/0.3129 ms**, and exited zero
  through normal close. Its isolated supervisor finished in **1.855 seconds**
  under a 90-second bound. This is lifecycle, not full interaction evidence.

Changed handwritten C++ files completed clang-tidy against `build-tidy`, with
no new modernize/performance diagnostics. The generated amalgamation's default
full-check pass exceeded its 180-second bound and was terminated; it is **not**
reported as passed. A separate explicit compiler/modernize/performance check
finished in **4.66 seconds**, exit zero, with no such warning in added statements;
the original upstream range-copy warning remains on an unchanged context line.
The default timeout and scoped result are both retained in
`gacui-async-delay-tidy.log` and `gacui-async-delay-scoped-tidy.log`.

The intermediate failures remain in the artifacts rather than being erased:

- `test-factory-diagnostic.log` and its `progress-factory-diagnostic.txt` show
  the original ten-second delayed observer, before the native-service fix.
- `test-patched.log` preserves the subsequent font-fixture failure. Changing
  an `AssStyle` field did not update its cached serialized entry; the fixture
  now calls `UpdateData()` and asserts both the serialized missing family and
  the loaded active-line style before requiring the exact missing-font report.
- `tests-regression-before-ack-fix.log` records a 20/21 run: a repeating test
  observer reused its pre-acknowledgement invariant after requesting Close.
  The framework dispatches close and restores the owner before draining due
  observers in the same native cycle. The diagnostic-only bounded five-run
  experiment in `test-ack-diagnostic.log` did not reproduce that intermittent
  failure; it does not replace the source-order finding. Final observers use
  a one-shot acknowledgement phase. The retained-log case verifies its completed
  modal/log state on two separate timer ticks before its single Close action;
  no original pre-acknowledgement assertion or failure scenario was removed.

The native clipboard environment prerequisite remains open and was not retried
or bypassed. Isolated test surfaces, framework events and owned native messages
do not touch global input or the interactive clipboard. This increment does not
close the deferred seek defects, actual IME/accessibility, full tool/script UI,
font copying/packaging, wider media/device/platform/recovery or release gates.

### Existing Skia audio backend in a composited GacUI surface

This first bounded experiment extracts a behavior-preserving build target for
the existing wx-free Skia audio backend, without moving or editing its source
algorithms. The wx wrapper and its existing smoke link the same target.
At this stage, `WITH_GACUI_SKIA_AUDIO` defaulted to OFF and added a separate
GacUI surface and process smoke. The [main audio panel](gacui-audio-panel.md)
now includes and selects Skia by default.

The accepted hidden-context video host now supplies `CompositedGlSurface` to
both the existing video renderer and the original Skia audio `Presenter`.
All visible output remains in the parent D2D composition; there is no visible
GL child, independent swap or normal-path GPU readback. Resize releases the
presenter's retained FBO wrappers while GL owns the old shared output, before
deleting or reusing its framebuffer name. Unsafe context/interop retirement
abandons client resources rather than flushing to an unavailable target.
See [Composited Skia Audio Experiment](gacui-skia-audio.md) for the contracts.

The new smoke opens deterministic WAV fixtures through the existing PCM provider,
uses the original `ContentWorker` and FFT/waveform analysis, and verifies known
sample envelopes, 512/2048-Hz frequency bins, payload uploads and actual GL/D2D
pixels. Its seven required groups are:

1. `SkiaAudioRealPcmWorkerWaveformReachesParentD2D`
2. `SkiaAudioRealPcmWorkerSpectrumReachesParentD2D`
3. `SkiaAudioClearsAndEmptyFramesRemoveRetainedContent`
4. `SkiaAudioResizeRebuildsTargetAndContentGeometry`
5. `SkiaAudioRestoresForeignGlContext`
6. `SkiaAudioReleasesBothDestructionOrders`
7. `SkiaAudioRejectsDestroyedNativeOwner`

The smoke uses the existing private-desktop supervisor with a 120-second total
bound and a 135-second CTest bound. It performs no global input, desktop switch,
audio playback or interactive clipboard access. The pixel checks use an
independent D2D target on the parent's device, not a claim about physical scan-out.
This rendering-only experiment does not introduce another GUI input framework;
later keyboard/popup/modal scenarios still use pinned GacUI native automation.

The first execution rejected the test's waveform request because the fixture
mistakenly supplied spectrum-only derivation fields. The fixture now sets those
fields only for Spectrum and asserts both configuration validity and request
acceptance. No backend logic, timeout or pixel expectation was relaxed. The
earlier compile attempt also exposed a missing direct GL header in the extracted
host surface; that dependency is now explicit. Failed attempts are retained in
`build-dir/artifacts/gacui-skia-audio/build-surfaces-first.log` and
`test-focused.log`, separate from final validation.

Final evidence under `build-dir/artifacts/gacui-skia-audio`, preserving the
existing `RelWithDebInfo` configurations and `VCPKG_MANIFEST_INSTALL=OFF`:

- `build-regression-final.log`: both GacUI entries, all seventeen GacUI smoke
  binaries, five core/facade/provider smokes and the whole-archive audit target
  built. The whole-archive executable also ran successfully.
- `tests-regression-final.log`: **22/22 selected GacUI/core CTests passed in
  39.78 seconds**, exit zero. The new `gacui_skia_audio_smoke` passed in
  **2.14 seconds**, with all seven required groups; both video pipelines and
  the existing audio/playback/workspace checks passed after surface extraction.
  The enabled native-clipboard test was explicitly excluded because its known
  private-station prerequisite is still unavailable; it was not retried or
  bypassed and is not counted as passed.
- `wx-build-and-unit.stdout.log` and `wx-validation-summary.json`: wx `Aegisub`,
  `test-aegisub` and `skia-audio-display-smoke` built. The full C++ suite ran
  **2,682 tests in 272 suites, 2,646 passed, 36 existing skips, zero failed**,
  exit zero, with **29.167 seconds** in the suite. Existing skip reasons are
  retained in `wx-skip-reasons.json`.
- `wx-skia-audio-smoke.stdout.log`: the existing WGL/Ganesh smoke actually ran
  and passed with two submits, two waveform uploads, one waveform eviction,
  two spectrum uploads and two palette uploads. The wx build/unit/smoke chain
  finished in **81.113 seconds** under its 300-second total bound.
- `wx-build-boundary-audit.json`: all twelve shared backend compilation entries
  have no wx/GacUI usage; the 188 core entries have no wx/GacUI/Skia usage.
  The new smoke imports Skia but not wx; the actual main executable imports
  neither and does not link the new audio adapter. This is a compile/link
  boundary check, not a clean-dependency install or proof about dynamic loading.
- `main-process/run-832c980c1c7e4c399ea4fbdaf3bcb3e6`: the actual `AegisubGac`
  main window was found after **194 ms**, resized to verified **1000 x 900**
  and **1200 x 1060** bounds, responded in **0.2288/0.0842 ms**, and closed
  normally with exit zero. The isolated supervisor finished in **1.740 seconds**
  under a 90-second bound, without global input or desktop switching. This is
  lifecycle evidence, not audio-panel or physical-presentation acceptance.

All four changed C++ translation units completed clang-tidy against the separate
`build-tidy` database, with no new modernize/performance diagnostics in changed
code. Existing header/readability diagnostics remain; this is not warning-free
certification. New C++ files also passed the repository clang-format dry check.

The next increment binds this same worker to the main `AudioSession`'s provider
lifetime, joining work before source retirement and delivering generation-checked
immutable content to the UI. Main-panel switching, settings/input parity and
full A/V quality remain open. Shared media bugs still belong on `exp`; this
experiment does not close the two reported seek defects, IME/native clipboard,
non-Windows, other GPU/RDP/VM, device recovery or release gates.

### Main AudioSession ownership of existing content analysis

The session now exposes `RequestContent`, `CancelContent`, `ContentSnapshot`
and `on_content_changed`, using the original CPU ContentWorker and immutable
upload payloads. `aegisub_audio_content` separates seven existing CPU sources
from the opt-in GPU backend without moving files or changing shared algorithms.
GacUI sessions therefore do not require `WITH_GACUI_SKIA_AUDIO=ON` or Skia GPU
imports to analyze content. Main-panel rendering remains unchanged.

The accepted source lazily owns the worker bridge. Open/Close revoke and clear
old UI content, while cancelled/failed opening retains the old provider for a
fresh request. Cancel revokes publication immediately, retains ready payloads
and joins asynchronously on the session worker. Source retirement joins content
before destroying its provider, without holding callback mutexes. In a batch
containing Stop/Open/Close, output stopping/retirement precedes a potentially
blocking analysis join. An uninterruptible read can still delay later commands
already queued behind such a join; no hard real-time cancellation is claimed.

Play/Stop retain the independent content identity. Analysis failures affect only
content, not the player or successful audio open. Ready/error notifications wake
the owner without synchronously invoking UI. The owner checks the current
visible keys and worker failure serial; UI delivery additionally checks the
session source generation and request ID. This also covers worker recreation
reusing internal generation numbers. The eventual GPU consumer must clear old
presenter content on session source changes rather than trusting those internal
numbers alone.

Progressive decoding uses the existing owner poll. A pending viewport is
resubmitted only when its decoded frontier changed and the worker is idle, after
draining current failure delivery. That order prevents progress refresh from
silently superseding a genuine in-flight read error. Missing payloads remain
missing, not synthetic silence. See [AudioSession ContentWorker Integration](gacui-audio-content.md).

The dedicated smoke requires eight groups:

1. `AudioContentRealPcmPublishesWaveformAndSpectrumPayloads`
2. `AudioContentRejectsInvalidRequestsWithoutChangingSnapshot`
3. `AudioContentCompletesProgressiveDecodeWithoutReadingUnknownSamples`
4. `AudioContentSupersedesQueuedAndInFlightReadyAndErrors`
5. `AudioContentFailurePreservesPlayerAndNewRequestRecovers`
6. `AudioContentCancelRevokesPendingButRetainsReadyTiles`
7. `AudioContentFailedAndCancelledOpenRetainsReusableSource`
8. `AudioContentReplacementCloseAndShutdownJoinBeforeProviderDestruction`

These are actual AudioSession/runtime-queue checks with the default PCM factory
and controlled provider/silent-player collaborators. They do not use global
input, the interactive clipboard or audible output. Existing GacUI runtime
facilities and isolated process supervision are reused, not another GUI input
framework. Renderer switching and full keyboard/popup/media interaction remain
the next increments, with shared media defects still assigned to `exp`.

Final evidence under `build-dir/artifacts/gacui-audio-content`, using preserved
`RelWithDebInfo` configurations and `VCPKG_MANIFEST_INSTALL=OFF`:

- `build-regression-final.log` and `build-content-failure-contract.log`: both
  GacUI entry targets, all eighteen GacUI smoke binaries, five core/facade/
  provider smoke targets and the whole-archive audit target built. The audit
  executable actually ran successfully, not just its linker.
- `tests-regression-final.log`: **23/23 selected GacUI/core CTests passed in
  43.30 seconds**, exit zero, including **3.05 seconds** for the new content
  smoke and **2.24 seconds** for the earlier GPU pixel experiment. Native
  clipboard remains enabled but explicitly excluded because of its known
  private-station prerequisite; it was neither retried nor counted as passed.
- `test-content-repeat.log`: a fixed **three consecutive content-smoke runs
  passed in 9.28 seconds**, using `until-fail:3`, not retry-until-pass. Each
  required all eight groups and retained the 120-second supervisor/135-second
  CTest bounds. The preceding corrected narrow run also passed in 3.25 seconds.
- `wx-build-and-unit.stdout.log` and `wx-validation-summary.json`: wx `Aegisub`,
  `test-aegisub` and the old `skia-audio-display-smoke` built. The full C++ suite
  ran **2,682 tests in 272 suites: 2,646 passed, 36 existing skips, zero failed**,
  exit zero, in **27.892 seconds**. The old WGL/Ganesh smoke also ran and passed
  with two submits, two waveform uploads, one waveform eviction, two spectrum
  uploads and two palette uploads. The whole wx chain finished in **41.789
  seconds** under its 300-second bound.
- `wx-final-build-boundary-audit.json`: all seven CPU content entries have no
  wx/GacUI/Skia usage and retain the core's FFTW/PFFFT definitions. The 188 core
  entries have no host/GPU usage or reverse dependency on content/Gac targets.
  `wx-final-executable-imports.json` records no wx/Skia imports in the main or
  final content-smoke executable. This is a compile/link audit, not a clean
  dependency installation or arbitrary dynamic-loading guarantee.
- `main-process/run-f5f4d55972cd4e1cbaced0807cc893c9`: actual `AegisubGac` was
  identified after **208 ms**, resized to verified **1000 x 900** and **1200 x
  1060** bounds, responded in **0.2599/0.4086 ms**, and closed normally with exit
  zero. The isolated supervisor finished in **1.734 seconds** under 90 seconds,
  with no global input or desktop switch. This is lifecycle-only evidence.

The three changed C++ translation units completed clang-tidy against the
separate `build-tidy` database, with no new modernize/performance diagnostics in
changed code; existing header/readability diagnostics remain. New C++ files
passed the repository clang-format dry check.

Earlier failures remain recorded separately:

- `first/` retains the wx test run that rejected a changed literal CMake runtime
  dependency line. Keeping that original line and adding CPU linkage separately
  satisfied the existing boundary contract; no assertion was relaxed.
- `test-content-first.log` retains the fixture's incorrect original-rate FFT
  assumption. The production factory accepted the 8192-Hz WAV as 32768-Hz audio;
  the corrected fixture uses session metadata. `audio-content-spectrum.txt` in
  successful run artifacts records frequency-band powers **1.58799 / 0 /
  1.50989 / 0** for the known 512/2048-Hz signals.
- `test-content-metadata.log` retains the terminal-error fixture timeout: the
  shared display source's existing single checked-read retry correctly recovered
  its one injected failure. The final fixture injects exactly two failures and
  asserts that both occurred, including stale-error scenarios. No production
  retry, timeout or numeric expectation was changed to obtain the passing run.

### Main audio panel: configured Skia waveform and spectrum

`WITH_GACUI_SKIA_AUDIO=ON` now selects the existing Skia audio presenter in the
main `AudioWindow`, not only a separate surface smoke. `AudioWaveform` continues
to own input, timing drafts, capture, pan/zoom and selection. The Skia view
consumes AudioSession's immutable payloads, shares the composited GL/D2D output
with the video design, and binds the original palette, spectrum settings,
vertical amplitude and cursor/boundary colors. OFF remains the default; explicit
Legacy selection preserves the earlier mono acceptance path, not a runtime GPU
fallback. See [main-panel design and ownership](gacui-audio-panel.md).

The panel uses exact physical viewport dimensions and nonzero time origins for
content, Primary fill, markers and cursor. Source replacement and revoked
requests retire the GPU cache even when a recreated worker reuses internal
generations for the same accepted source. Cursor-only clock updates use the
original Presenter retained layers without restarting analysis or repainting
the static tiles. `AudioColorPalette` is a behavior-preserving extraction of the
wx palette; provider, playback, FFT and shared cache algorithms are unchanged.

The main-panel smoke requires all seven named groups, in order:

| Behavior | Exact check |
| --- | --- |
| Real PCM waveform, default configured view, opaque parent-composited pixels | `SkiaAudioWindowDefaultPcmWaveformReachesParentD2D` |
| Native mode button, independently known frequency bands and return-to-waveform pixels, same source/player | `SkiaAudioWindowNativeModeSwitchRendersSpectrumAndReusesSource` |
| Replacement, failed/cancelled open and close revoke stale source/request/GPU identities and pixels | `SkiaAudioWindowReplacementFailureCancelAndCloseRevokeGpuIdentity` |
| Real resize and fractional DPI use independently truncated physical edges and matching payload geometry | `SkiaAudioWindowResizeAndFractionalDpiUsePhysicalViewport` |
| Official native drag, capture loss and Escape, exact draft/Apply/Undo history, panned Primary/marker pixels | `SkiaAudioWindowOwnedInputStagesDraftAndPreservesSharedHistory` |
| Acknowledged silent-player clock moves actual cursor pixels, reuses retained layers and leaves content unchanged | `SkiaAudioWindowPlaybackMovesCursorWithoutRestartingAnalysis` |
| Terminal content-read error reaches the visible activity label without discarding playback; explicit display request recovers | `SkiaAudioWindowContentFailureIsVisibleAndExplicitRequestRecovers` |

The owned IO scenarios exposed a host cancellation ordering defect: pinned
GacUI releases capture before routing MouseUp, while official IO bypasses the
outer Win32 WM_LBUTTONUP that the old guard assumed. Null-owner loss now waits
until that dispatch completes; routed MouseUp revokes it. Capture theft and
CancelMode remain synchronous, and later native input cancels a pending loss
before routing. The legacy suite retains its previous state assertions after
one deterministic queue flush and adds a no-pump late physical release case;
that release must not commit a lost drag or cause duplicate cancellation.

Evidence is under `build-dir/artifacts/gacui-audio-panel`, preserving
`RelWithDebInfo`, the existing dependency installation and
`VCPKG_MANIFEST_INSTALL=OFF`:

- `build-regression-terminal.log`: both GacUI entries, all nineteen currently
  declared GacUI smoke binaries, five core/facade/provider smoke targets and the
  whole-archive audit target built. `link-audit-run-final.log` records actual
  successful execution of the whole-archive binary.
- `tests-regression-final.log`: **24/24 selected CTests passed in 51.54
  seconds**, exit zero, including **3.79 seconds** for the main-panel smoke and
  **4.06 seconds** for combined playback with the native-owner failure check.
  Native clipboard remained explicitly excluded, not counted as passed.
- `test-window-repeat.log`: a fixed **three consecutive main-panel runs**
  passed in **11.25 seconds** with `until-fail:3`, not retry-until-pass. These
  verify the new dispatch/cursor/lifetime paths with unchanged finite bounds.
- `test-window-dpi.log`: the corrected narrow main-panel CTest passed in
  **3.98 seconds**, requiring all seven groups and exit zero. Each supervisor
  has a 120-second total bound; CTest has 135 seconds. Official native IO runs
  on a private desktop with no global input, desktop switch or audible fixture.
- `final-wx-build-and-unit.stdout.log` and `final-wx-validation-summary.json`:
  wx `Aegisub`, `test-aegisub` and `skia-audio-display-smoke` built; the full
  C++ suite ran **2,690 tests / 273 suites: 2,654 passed, 36 existing skips,
  zero failed**, in **30.659 seconds**, including the eight palette tests.
  The old WGL/Ganesh content smoke independently exited zero. The whole chain
  finished in **63.651 seconds** under a 300-second total bound.
- `wx-final-build-boundary-audit.json`: thirteen checks pass for the generated
  acyclic graph, consistent PUBLIC host-layout macro and PRIVATE FFT features.
  The seven CPU-content, 188 core and eleven app-runtime compile entries remain
  free of host/GPU usage; the palette has one app-runtime compilation. ON main
  now intentionally links Skia. Explicit Legacy in an ON build is not proof of
  a fresh OFF build, and this audit is not a clean dependency installation.
  `wx-final-executable-imports.json` confirms the final main imports Skia and
  no wx DLL, while the video probe and CPU-content smoke import neither.
- `main-process/run-f67837826f414ffa870204a83f1b05b2`: the actual final
  `AegisubGac` window was identified after **250 ms**, resized to verified
  **1000 x 900** and **1200 x 1060** bounds, responded in **25.8756 / 0.1883 ms**,
  and closed normally with exit zero. Its isolated supervisor finished in
  **2.197 seconds** under 90 seconds, with profile redirection, no global input
  and no desktop switch. This is lifecycle-only evidence, not loaded-media
  smoothness or physical A/V acceptance.

All thirteen changed/new C++ translation units completed clang-tidy against the
separate `build-tidy` database; no new modernize/performance diagnostics remain
in changed code. Existing header/readability warnings remain non-blocking.
New C++ files passed clang-format's dry check, existing files were formatted only
in changed ranges, and added code/documentation contains no local real paths.

Intermediate failures are retained, not counted as successful acceptance:

- `test-window-first.log` records the native-IO capture cancellation defect.
- `test-window-capture.log` records the next exact timing assertion: the input
  was staged with correct text/caret/history, but the fixture omitted the
  framework's integer native-pixel round trip at fractional DPI. Corrected
  expectations use that conversion and still assert the exact **250..749 ms**
  result rather than a widened tolerance or a conveniently aligned fixture.
- `build-regression.log` records a build-target inventory error: enumerating
  old generated project files also selected a retired scratch overlay from
  earlier artifacts. The final target list is derived from current source
  declarations instead; no tracked code or failing test was removed.
- `tests-regression-before-terminal.log` records the combined-playback
  destroyed-native-owner failure. Synchronous audio-view invalidation originally
  escaped into the workspace's exception channel rather than its terminal
  display state. Both synchronous invalidation and asynchronous render failure
  now publish that same terminal state and cancel content. The existing
  `PlaybackControlsBoundSeekBurstsAndInvalidateStopReplacementErrorAndShutdown`
  scenario adds explicit failed-surface/native-owner-error/revoked-content
  assertions while retaining the original zero-unexpected-errors guard.
  `test-terminal.log` then passed both panel and playback CTests in **7.72
  seconds**; no fake-source rate or Legacy override was used to bypass it.

Native clipboard is still excluded for its recorded private-station prerequisite,
not passed or silently retried. Full audio-tool/settings/multichannel parity,
complete media-hotkey and popup parity, the two reported seek defects, IME, physical
A/V quality and other GPUs/RDP/VM/device recovery remain open. Shared-media bugs
still belong on `exp`, not this integration worktree.

### Workspace media commands, native menus and focus protection

The workspace now routes implemented media commands through the editor's
existing single hotkey scan, preserving current profiles and live remapping.
The exact waveform/video composition selects Audio/Video context; text fields,
provider combos, buttons and sliders retain native editing/navigation. The new
native Audio/Video menus expose 23 actions over existing controllers, with live
enabled/checked state and an execution-time recheck. No provider, decoder,
playback clock, FFT or shared cache behavior changes in this increment. See
[command semantics and boundaries](gacui-media-commands.md).

Audio draft audition is deliberately distinct from applied-line audition. Media
actions do not apply or discard drafts or add document history. Frame-step
commands use requested-frame authority and are disabled during coordinated
playback; the video play command toggles waiting and acknowledged playback.
Only frame steps and viewport pan/zoom accept repeat. Dynamic-end audio
selection/toggle, karaoke and wx center/scroll commands are not aliased to
non-equivalent probe actions.

The seven media-command groups are required exactly once, in order:

| Requirement | Exact check |
| --- | --- |
| One shared context/Always/Default resolution, unsupported match, live remap and authoritative empty map | `MediaCommandsResolveOneSharedContextAndLiveRemapping` |
| Native body/timing editing, Ctrl-Space/AltGr, button activation, provider dropdown and volume/seek navigation | `MediaCommandsPreserveTextAndNativeControlFocus` |
| Exact draft/applied sample ranges, frame boundaries and pixels, repeat rejection, waiting/Playing toggle and unchanged draft/history | `MediaCommandsExecuteDraftAppliedAudioAndVideoStepsOnce` |
| Real root/leaf popup input, no-source/loaded state, checked mode and stale-enabled execution recheck | `MediaMenusOpenNativePopupsAndRecheckLiveState` |
| First owner-window Alt access without prewarming, Escape, retained focus, no shortcut/character leakage | `MediaPopupsUseOwnerAltKeysEscapeAndRestoreFocus` |
| Actual modal and queued completion, invalid timing, asynchronous open/cancel and retained source | `MediaCommandsRejectModalPendingAndOpeningActions` |
| Popup closure, prior-manager restoration, drained media ownership and revoked callbacks after destruction | `MediaCommandsRestoreManagersAndRevokeDestroyedOwners` |

Acceptance uses pinned GacUI native IO on the existing private-desktop
supervisor, controlled video pixels, silent worker-owned audio and real shared
document/history. The supervisor has a 120-second total bound and CTest has
135 seconds. No global input, desktop switching, interactive clipboard or
audible fixture is used. Official IO rejects a second Down on a held key, so
direct repeat-flag checks supplement real native down/up gestures.

Final evidence is under `build-dir/artifacts/gacui-media-commands`, preserving
`RelWithDebInfo`, Skia audio ON in `build-gacui`, the wx configuration in
`build-dir`, and `VCPKG_MANIFEST_INSTALL=OFF`:

- `build-regression-final.log`: both main entries, all twenty current-source
  GacUI smoke binaries, five core/facade/provider smoke targets and
  `aegisub_core_link_audit` built successfully. The target list comes from
  current CMake source declarations, not leftover generated project files.
- `tests-regression-final.log`: **25/25 selected CTests passed in 49.66
  seconds**, exit zero. The new media command smoke passed in **3.21 seconds**,
  including owner Alt input after workspace destruction. Document operations
  and workspace glyph/history smokes passed in **2.52 / 2.07 seconds**.
  `gacui_native_clipboard_smoke` remained explicitly excluded, not passed.
- `test-media-repeat-final.log`: the final media command smoke passed a fixed
  **three consecutive runs**, **3.18 / 3.16 / 3.18 seconds**, **9.53 seconds**
  total, with `--repeat until-fail:3`. This is not retry-until-pass; each run
  requires the same seven exact groups and process exit zero.
- `wx-validation-summary.json` and `wx-build-and-unit.stdout.log`: wx
  `Aegisub`, `test-aegisub` and `skia-audio-display-smoke` built. The complete
  C++ suite ran **2,690 tests / 273 suites: 2,654 passed, 36 existing skips,
  zero failed**, in **29.741 seconds**. The old WGL/Ganesh smoke separately
  exited zero, including its diagnostic-capture-disabled assertion. The full
  chain finished in **61.449 seconds** under a 300-second total deadline.
- `link-audit-run-final.log`: the final whole-archive binary actually ran and
  exited zero under a 30-second bound; building it alone is not this evidence.
- `final-read-only-audit-summary.json`: thirteen generated-graph checks pass;
  the 188 core, seven CPU-content and eleven app-runtime compilation entries
  remain host/GPU-free. The new command adapter has one video-surface compile
  owner. Fresh import checks show no wx DLL imports in main, video probe,
  CPU-content smoke or media-command smoke. Main and media-command smoke
  intentionally import Skia; video probe and CPU-content smoke do not.
  This is not a fresh OFF build, clean dependency install or dynamic-load audit.
- `main-process/run-a0e7e6bf1128473b9a86d32255d01530`: the actual final main
  window was found after **257 ms**, reached verified **1000 x 900** and
  **1200 x 1060** bounds, responded in **0.2578 / 0.089 ms**, and closed with
  exit zero. Its isolated supervisor completed in **1.833 seconds** under
  90 seconds, with profile redirection and no global input/desktop switch.
  This proves lifecycle only, not loaded-media smoothness or physical A/V.

All seven modified/new C++ translation units completed clang-tidy against the
separate `build-tidy` database, with no new modernize/performance warnings in
changed code. New C++ files passed clang-format dry checks; existing files were
formatted only in changed ranges. PowerShell parsing, diff checks and added
source/document privacy checks passed. Native clipboard/IME and unavailable
device environments are not silently counted as successful tests.

Failures exposed during the increment remain recorded:

- `test-media-first.log`: the first four groups passed, but first owner Alt
  access failed. GacUI collects enabled Alt actions before its menu-open event;
  the menu roots now refresh before native Alt-host collection, while keeping
  the mouse-open refresh. No mouse prewarming or direct popup-key bypass was
  added to the test. Root/leaf access keys also avoid an `A` collision, and
  teardown clears the borrowed root preparation callbacks before controllers.
- `tests-regression-first.log`: the new fixed 36-unit menu row collapsed the
  minimum-window grid. The row now uses the skin's intrinsic size;
  `DocumentWorkspaceStructuralEditsRefreshGridAndLiveMedia` retains its original
  820 x 840 bounds, positive-size, containment and non-overlap assertions.
- The same regression run exposed an undersized glyph-test fixture, not stale
  rendered text. `workspace-pixel-diagnostic.txt` in the owned run records a
  1328 x 48 surface, an 85 x 48 letterboxed video viewport, 140 initial lit
  pixels and 14 replacement lit pixels, with unequal images. The fixture now
  uses the real main window's 1100 x 1040 startup size instead of 1100 x 900.
  All original lit-pixel thresholds, distinct-image checks, exact Undo/restore
  checks and workflow cases remain intact; temporary diagnostic code was
  removed. Minimum-window layout remains independently exercised above.

This establishes only the implemented command/menu slice. Full arrow-menu
navigation, dynamic audio timing, karaoke, native clipboard/IME, physical A/V
quality, the two reported real-video seek defects, fresh OFF/clean-dependency
builds and other GPU/RDP/VM/device-recovery environments remain open. Confirmed
shared-media defects still belong on `exp`, not this integration worktree.

### Real compressed-media workspace workflow

This acceptance slice combines the workspace over a single compressed A/V
file instead of injecting video frames or PCM. The two owned FFV1/FLAC fixtures
have independent frame-color and sample-value formulas and identical metadata
but different content. This exposes stale frame/source identity across real
FFmpegSource and LsmasNative selection, asynchronous seek, subtitle history,
waveform timing and coordinated playback. The repository's normal RAM audio
cache remains enabled. Only the audio output device and clock progression are
controlled, so no hardware audio is played. See
[real-media workflow scope](gacui-media-workflow.md).

The dedicated suite requires these five groups, in order:

| Workflow requirement | Exact check |
| --- | --- |
| Same compressed file through actual video/audio factories, selected-provider reports, decoded PCM and displayed content | `RealWorkflowOpensSameMediaWithRealProvidersAndDecodedPcm` |
| Native row selection/Next reach distinct asynchronous frame pixels; Apply/Undo/Redo retain document identity and exact subtitle overlays | `RealWorkflowRowSelectionAndAppliedEditsReachAsyncPixels` |
| Native timing preview/release, draft/applied PCM ranges, one shared Apply/Undo, authorized audio position reaches real video pixels | `RealWorkflowNativeRangeDraftAuditionsRealPcmBeforeApply` |
| Playing-source replacement, picker cancellation, prepared-real-provider cancellation and actual invalid-container failure retain accepted state and edits | `RealWorkflowPlaybackReplacementCancelAndFailurePreserveEdits` |
| Identified queued PCM-worker publication, pending video work, worker/output retirement and post-destruction callback rejection | `RealWorkflowShutdownRevokesQueuedRealMediaCallbacks` |

Prepared-open gates wrap a completed real factory call and prove host acceptance
ordering, not immediate interruption of a native codec. Shutdown identifies the
actual PCM worker's queued publication while its start acknowledgement has not
reached the UI; pending video seek/open work is not mislabeled as an already
queued frame/open completion. Native input uses the existing owned GacUI IO on
a private desktop, not global keyboard/mouse injection. File choices are supplied
by an injected chooser; OS file-picker interactions remain a separate gate.

The test requires Skia audio and both decoder capabilities instead of silently
skipping unavailable groups. CTest passes a repository-relative fixture path;
the supervisor stages exactly two files inside its worker deadline, leaving
decoder indexes/caches in the owned run/profile rather than modifying committed
fixtures. The total bounds remain 120 seconds for the supervisor and 135 seconds
for CTest. The new runner branch also has explicit absolute-path, parent-escape
and missing-file rejection checks; all three ran with a 20-second process bound
and failed at the expected staging boundary without timing out.

Final evidence is under `build-dir/artifacts/gacui-media-workflow`, using
`RelWithDebInfo`, Skia audio ON in `build-gacui`, the existing wx configuration
in `build-dir`, and `VCPKG_MANIFEST_INSTALL=OFF` throughout:

- `build-regression-final.log`: **29 targets** built, comprising both main
  entries, all twenty-one current-source GacUI smoke binaries, five
  core/facade/provider targets and the whole-archive audit. The independent
  resize-driver correction below was then rebuilt in `build-resize-final.log`.
- `tests-regression-final.log`: **26/26 selected CTests passed in 61.74
  seconds**, exit zero. The new `gacui_media_workflow_smoke` passed all five
  required groups in **2.89 seconds**. `gacui_native_clipboard_smoke` remains
  explicitly excluded, not passed.
- `test-workflow-repeat-final.log`: the final workflow smoke separately passed
  **three consecutive runs**, **3.32 / 3.07 / 3.11 seconds**, **9.51 seconds**
  total, using `--repeat until-fail:3`, not retry-until-pass.
- `test-resize-repeat-final.log`: both `gacui_video_default_smoke` and
  `gacui_video_compatibility_smoke` passed **three consecutive runs each** after
  the driver correction, **15.40 seconds** total. The final full regression
  also passed both paths in **3.01 / 2.49 seconds**.
- `wx-validation-summary.json` and `wx-build-and-unit.stdout.log`: wx
  `Aegisub`, `test-aegisub` and `skia-audio-display-smoke` built. The complete
  C++ suite ran **2,690 tests / 273 suites: 2,654 passed, 36 existing skips,
  zero failed**, in **33.429 seconds**. The old WGL/Ganesh smoke separately
  exited zero, including its diagnostic-capture-disabled assertion. The full
  chain completed in **263.255 seconds** under a 300-second deadline. These
  final results follow a rebuild after an external shared-dependency timestamp
  refresh; earlier results are retained with `before-shared-refresh-` names.
  This work did not install or change shared dependencies.
- `link-audit-run-final.log`: the whole-archive binary actually ran and exited
  zero under a 30-second bound.
- `final-read-only-audit-summary.json`: thirteen generated-graph checks pass;
  the 188 core, seven CPU-content and eleven app-runtime compilation entries
  remain host/GPU-free. All four audited binaries have no wx DLL imports.
  Main and workflow smoke intentionally import Skia; video probe and
  CPU-content smoke do not. This is not a fresh OFF build or dynamic-load audit.
- `main-process/run-9043cb1b295b461599fd2a7f5f2dba2e`: the actual main window
  was found after **260 ms**, reached verified **1000 x 900** and **1200 x 1060**
  bounds, responded in **27.0917 / 0.0658 ms**, and closed with exit zero.
  The isolated supervisor completed in **2.259 seconds** under 90 seconds,
  with profile redirection and no global input or desktop switch. This is a
  lifecycle check, not loaded-media smoothness or physical A/V acceptance.
- `fixtures/validation.json`: each committed fixture was independently decoded
  and checked at all **50 frames / 2,880,000 pixels / 96,000 PCM samples**,
  including exact timestamps and opaque alpha. Repeated generation retained
  the documented hashes. Runtime tests do not require regeneration tools.

Both changed C++ translation units completed clang-tidy against the separate
`build-tidy` database without new modernize/performance warnings in changed
code; existing/readability warnings are not represented as a warning-free run.
New-file and changed-range clang-format checks, PowerShell/Python parsing,
diff checks, fixture hashes and source/document/media-metadata privacy review
passed. No production source was changed in this acceptance increment.

Failures and their resolutions remain recorded rather than hidden by retries:

- `test-workflow-first.log`: native row selection correctly increments the
  shared document revision for selection/bookmark changes. The initial test
  incorrectly required no revision change. The corrected oracle pins exact
  Down/Down/Up increments while retaining unchanged rows, undo/redo and modified
  state checks; no direct seek was added to bypass native selection.
- `test-workflow-second.log` and `test-workflow-diagnostic.log`: invalid media
  open errors are delivered to the session snapshot and visible activity label,
  not the outer exception callback. The corrected check verifies that actual
  error channel, unsuccessful factory attempt and retained accepted source;
  the outer error collection must remain empty. Production error behavior was
  not modified to match the initial test assumption.
- `tests-regression-first.log`: the old compatibility resize test verified all
  three sizes and parent/video draws, then lost native capture before a fourth
  timer could set its completion flag. Completion now follows the third
  verified draw within the existing deadline, posting `WM_CANCELMODE` so the
  render stack can unwind without synchronous reentry. All native-active,
  size, parent/video-presentation and enter/exit/count assertions remain.
  This log demonstrates a test-driver completion race, not a reproduced
  production disappearance or transparency defect.

Lossless intra-frame files are not evidence for long-GOP, VFR, lossy-audio
priming/preroll, arbitrary user media or physical A/V synchronization. The
reported real-video seek defects remain open despite narrower native Next/row
checks. Native clipboard/IME, new device/session environments, clean dependency
and fresh OFF builds remain separate acceptance obligations. Shared-media
defects still belong on `exp`; this integration work does not change their
algorithms merely to satisfy a test.

### Complex-media seek acceptance: video passed, Opus timing gate failed

This slice extends the lossless workspace baseline with actual long-GOP
H.264, integer-millisecond VFR timestamps, AAC/Opus delay/preroll and controlled
overlapping seeks/source replacement. It adds tests, owned fixtures and runner
registration, plus a GacUI-only track-click adapter correction. It does not change
production decoder, cache, clock or presentation behavior.
See [complex-media seek scope](gacui-media-seek.md).

The new `gacui-media-seek-smoke` target and `gacui_media_seek_smoke` CTest require
the following exact groups in order:

| Requested gate | Exact check | Current status |
| --- | --- | --- |
| Real long-GOP/keyframe/B-frame seeking reaches independent decoded output | `ComplexMediaLongGopSeeksReachDecodedPixels` | Passed for both real providers |
| Irregular timestamp boundaries retain START seek and EXACT running-clock conventions | `ComplexMediaVfrTimeSeeksRespectIrregularBoundaries` | Passed for both real providers |
| Lossy-audio delay/preroll is checked through uncached decoding and default RAM-backed audition separately | `ComplexMediaLossyAudioDelayAndPrerollMatchReference` | AAC passes both paths/providers; Opus fails uncached timeline metadata before cached audition |
| Native input, rapid seek supersession and replacement reject obsolete real-decoder publications | `ComplexMediaRapidSeeksAndReplacementRejectStaleFrames` | Passed for both real providers after the track-click correction |

Every relevant gate runs both `FFmpegSource` and `LsmasNative`, verifying actual
selection rather than accepting fallback as evidence. The video wrapper retains
the real provider's native-frame/color/geometry/cache behavior and gates only
after decoding; it cannot manufacture a passing image. Integer PTS, known
keyframes at 0/48, per-frame luminance barcodes and a separate source stripe
provide independent identity checks on composited pixels.

Each audio fixture supplies eight 960-sample blocks from an independent FFmpeg
timeline decode. Direct, nonmonotone uncached provider reads use a normalized
RMS bound of **0.01** after one two-LSB quantization allowance, fixed before
project-provider PCM measurement, with exact silence and
complete-write checks. A separate normal host open preserves the default RAM
cache and compares actual silent-sink audition PCM with the same reference at
the fixed **two-LSB** bound after the decoded frontier is ready. These checks
must not be conflated: RAM slicing does not establish codec seek/preroll
correctness, and lossy uncached reads are not asserted bit-identical to a
continuous decode. No physical audio device is used.

The runner stages exactly `cfr-aac.mp4`, `vfr-opus.mkv` and `reference.txt` from
the repository-relative fixture directory inside its supervised worker deadline.
It reuses the private desktop and owned GacUI input with no global input or
focus theft. The gate requires Skia audio and both decoder capabilities, retains
120/135-second supervisor/CTest bounds and runs serially. Existing suite
PASS/STATUS contracts remain unchanged.

Final evidence in `build-dir/artifacts/gacui-media-seek`, preserving existing
`RelWithDebInfo` build configurations and `VCPKG_MANIFEST_INSTALL=OFF`:

- `build-regression-final.log`: **30 targets** built, including both GacUI
  entries, twenty-two current-source GacUI smoke binaries, five core/facade/
  provider targets and the whole-archive target. This is build evidence, not
  a claim that the whole-archive binary was executed in this increment.
- `tests-regression-final.log`: **26 passed / 1 failed out of 27** selected
  CTests, **59.91 seconds**, exit 8. The sole failure is the new
  `gacui_media_seek_smoke` (**3.28 seconds**), retaining its Opus metadata
  assertions. It reports the three successful video groups and `STATUS failed`.
  Native clipboard remains explicitly excluded, not counted as passed.
- `test-host-and-complex.log`: the affected `gacui_video_session_smoke` passed
  in **2.17 seconds**, while the complete complex-media smoke still failed its
  independent Opus gate. This mixed run is not reported as successful.
- `test-slider-repeat-final.log`: `gacui_video_session_smoke` separately passed
  **three consecutive runs**, **2.19 / 1.97 / 1.92 seconds**, **6.08 seconds**
  total, using fixed `--repeat until-fail:3`, not retry-until-pass.
  `VideoWindowControlsOpenSelectProviderSeekAndCloseRealMedia` now checks native
  midpoint/endpoints, Home, ignored right-click and preserved thumb dragging,
  with actual decoded black/white/blue output, not just changed frame numbers.
- `wx-validation-summary.json`: wx `Aegisub`, `test-aegisub` and
  `skia-audio-display-smoke` built. **2,690 tests / 273 suites** ran:
  **2,654 passed / 36 existing skips / zero failed**, **33.167 seconds**.
  The old WGL/Ganesh smoke separately exited zero, including diagnostic-capture
  disabled behavior. The full chain took **233.002 seconds** under 300 seconds.
- `tidy-current.log` and `tidy-slider.log`: new acceptance code/helper and both
  changed host/regression translation units completed clang-tidy with exit zero
  and no new modernize/performance diagnostics in changed code. Formatting,
  script AST, fixture hashes and privacy/diff checks also passed. Existing
  readability/vendor warnings are not represented as a warning-free run.
- `fixtures/validation.json`: all 144 video frame timestamps/barcodes, real B
  frames/keyframes, codec delay/preroll and independent PCM references were
  validated. Fresh independent FFmpeg seeks and wrong-shift/silent/truncated/
  stale-source mutation checks use the frozen residual predicate; media hashes
  are unchanged. Normal tests do not require FFmpeg/Python.

The failure history is retained. The first test assumed raw FFMS audio was
signed16; it actually supplies float32, so both uncached and silent-sink reads
now use the existing checked mono conversion. The initial unquantized RMS
binary was also superseded by the independently approved two-LSB residual
predicate; that decision predates project-provider PCM measurement, not a
post-failure tolerance increase. Review corrected EOF-clipped host range
assertions and retained only one identified decoder publication, rather than
indefinitely blocking a shared-pool thread. No media algorithm was changed.

Actual Opus source counts/onsets are **164496 / 10896** for FFmpegSource and
**164808 / 11208** for LsmasNative, versus **164832 / 11232** from the raw
container-derived reference. The corresponding advances are **7 ms / 0.5 ms**.
The raw EBML, CodecDelay/pre-skip calculation and fixed-shift diagnostic are
recorded in [the shared Opus reproduction](gacui-opus-timing-repro.md). All seven
nonzero captured blocks align within one LSB only after those diagnostic shifts;
the test never applies them. The failure already exists before the GacUI
session/cache. It is routed to `exp`, not patched or skipped here. AAC uncached
and cached ranges pass for both providers; that does not certify Opus preroll.

The original track-click gap was independently reproduced: the pinned HTracker
skin binds thumb dragging, not blank-track clicking. The host now maps an
unhandled left track click through its existing position/seek event and leaves
nested button/thumb input alone. The new complex test also passes native Next
bursts and three bounded 48-request batches per provider, followed by controlled
old-publication/new-source replacement and draft/history preservation.

The atomic track-click production fix and its existing direct regression are
committed as `a7c972217` (`gacui: Seek when clicking the video track`). The new complex suite, registration, fixtures and
notes remain **uncommitted acceptance work** while the shared Opus gate fails;
no known-failing combined suite is labeled complete or silently disabled.

`GAC-VIDEO-001` now has a reproduced and corrected track-click integration
cause with real native pixel regression evidence. User acceptance on the
original media remains outstanding. `GAC-VIDEO-002` remains open: the new
long-GOP native Next burst is narrower evidence, not a claimed repair of every
previously reported sustained-seek condition. Physical A/V quality, arbitrary media,
GPU/RDP/VM/device recovery, native clipboard/IME and the wider migration gates
remain separate obligations. Shared-media fixes still belong on `exp` and
must be integrated deliberately; this increment does not authorize production
algorithm changes to satisfy its new tests.

### Completion checklist

Before declaring completion:

- [ ] Close reported defects with output-level evidence, not only state changes.
- [ ] Run the affected targets and direct tests on the final code; run the full
  C++ suite for shared infrastructure/runtime/cross-module changes and retain
  actual configuration, named checks, skips and finite timeout results.
- [ ] Revalidate integrated editing/media/open/cancel/error/close flows while
  preserving unsaved data and draining workers before runtime teardown.
- [ ] Keep automation on owned/inactive test surfaces or framework event APIs;
  do not move the user's mouse, steal keyboard focus or switch the desktop.
- [ ] For device/platform/IME/accessibility gaps that this environment cannot
  test, retain an explicit outstanding gate and report the required environment
  or user acceptance. Absence of evidence is not a successful result.
- [ ] Reconcile this tracker with the complete requested scope. Do not mark the
  active goal complete while an applicable required gate remains open, and do
  not claim full migration or remove wx based only on the probe's passing tests.

The original local `gacui-host-probe.md` is intentionally not edited or committed.
This tracker does not replace the source migration plan; it makes its outstanding
requirements and the limits of current evidence reviewable.
