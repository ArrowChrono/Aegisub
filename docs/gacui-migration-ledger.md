# GacUI migration ledger

## Scope and status

This is the **current feature inventory and planning index**, reconciled on
2026-10-20 against Gac source `a69b80fc5`. It includes older unfinished wx-to-Gac
work as well as the exp integration `a953b8c9e` (Gac parent `d216071aa`, exp tip
`ee5e16ce8`). The imported range contains 96 commits, not 96 new features.

This update is a source/document audit. **No application, build or test was run
for this reconciliation.** A source implementation and a retained focused pass
are different facts. Linked topic documents own their exact scenarios, source
versions, configurations, failures and coverage limits; this ledger does not
renew their acceptance or turn historical failures into passes.

The subsequent [core structural-editing batch](gacui-structural-editing.md),
based on `1ef4b9d43`, adds the real Join, Swap, whole-document row Select All
and Unicode-whitespace split consumers. Its own source, native workflow and
regression receipts are separate from the source-only reconciliation above.

The audit covers fixed wx menu/command families, current Gac registrations and
native controls, ordinary file workflows, tools, Preferences consumers and
release/platform boundaries. Literal `CMD_NAME` discovery found 293 distinct
names across 14 namespaces; dynamic menus and arbitrary user scripts are not a
fixed command count. Presence in a string scan, shared helper, toolbar slot,
disabled XML template or editable hotkey list is **not** an implemented route.
No completion percentage is derived from those counts.

Use this ledger instead of old unchecked boxes as the current missing-feature
list. [Probe progress](gacui-probe-progress.md) retains integration and historical
evidence; [UI alignment](gacui-ui-alignment.md) retains paired-UI details;
[workflow acceptance](gacui-workflow-acceptance.md) retains composition evidence.
The original six migration increments and later four UI-alignment priorities
reuse stage numbers with different meanings; neither numbering scheme is a
current feature-completion metric.

| Status | Meaning and planning consequence |
| --- | --- |
| **Implemented** | A real Gac operation/consumer exists. Acceptance is only the scope identified by its topic, not full parity. |
| **Partial** | Some behavior or direct UI exists, but a named semantic, default entry or shared-command route is missing. |
| **Missing** | No Gac product operation/consumer was found for the named contract; shared/wx code may already exist. |
| **Acceptance** | Implementation exists, but the identified combination, environment or observed report is not signed off. |
| **Decision** | Ownership, layout, semantics or supported target must be decided before promising a consumer. |
| **Deferred** | Explicitly outside current implementation scope; recorded, not erased or silently promoted to active work. |
| **Host-specific** | Belongs to another host/architecture; do not mechanically create a duplicate Gac port. |
| **Unresolved / unconfirmed** | Preserve the exact evidence or uncertainty. Neither means fixed, absent nor a newly reproduced defect. |

Stable IDs below identify feature families, not atomic commits or percentages.
An implementation batch must select explicit rows and acceptance boundaries;
this inventory does not authorize every listed capability at once.

### Shared native editor direction

The 2026-10-20 shared-editor design selects a
GacUI-native, application-owned editing surface for EDIT-12/13/14 and LUA-03,
with separate ASS/Lua policies and document/history owners. It plans the
relevant PREF-04/05 consumers, performance budgets and native E2E gates.
The default constraint is **no new GacUI source modifications**, including
build-time dependency rewrites; public geometry, IME and accessibility
feasibility must be demonstrated before replacement.

This is a design decision only. It does not implement consumers, enable
Preferences, renew acceptance, or start every deferred editor feature. The
linked phases are future scoped work; existing statuses below remain unchanged.

The later controlled stock-viewer route supersedes the design's blanket
feasibility prerequisite: application policies reuse GuiDocumentViewer and
existing document/history owners. AutomationService workflow acceptance remains
the primary GUI route; dedicated UIA and real-IME work are separate uncovered
scopes, not mandatory gates reopened for each editor increment. See the current
[ASS implementation](gacui-ass-editor-semantics.md).

## Workspace, commands and window behavior

| ID | Capability | Current state and remaining boundary | Source / focused record |
| --- | --- | --- | --- |
| UI-01 | Main panes, XML menus, toolbar/status mounts, splitters, minimum window, native focus | **Implemented; Acceptance** remains for complete paired proportions, focus order and supported DPI transitions. Four status fields exist; range-selection anchor is not wx's explicit pinned anchor. | [Workspace XML](../src/ui/gacui/resources/workspace.xml), [alignment](gacui-ui-alignment.md), [dialogue workspace](gacui-dialogue-workspace.md) |
| UI-02 | Display subtitles / audio+subtitles / video+subtitles / full | **Implemented** exact `app/display/{subs,audio_subs,video_subs,full}`. Gac's availability predicates differ from wx's loaded-media/detached restrictions; parity is not implied by registration. | `WorkspaceWindow::SetDisplayMode`, [media dispatcher](../src/ui/gacui/workspace_media_commands.cpp), [workspace owner](../src/ui/gacui/workspace_window.cpp) |
| UI-03 | Main toolbar, Commands Bar, shared help metadata and Hotkeys editor | **Implemented** runtime consumers and configuration transactions. Unsupported configured commands remain unavailable, not completed features. Actual runtime command guards still apply. | [Toolbar](gacui-main-toolbar.md), [Commands Bar](gacui-commands-bar.md), [Hotkeys](gacui-hotkeys-preferences.md) |
| UI-04 | Toolbar visibility and global timing hotkeys | Visibility works through `App/Show Toolbar`; **Partial** exact `app/toggle/toolbar` route is absent. `app/toggle/global_hotkeys` and Medusa consumers **are implemented**. | [Editor](../src/ui/gacui/editor_window.cpp), [media dispatcher](../src/ui/gacui/workspace_media_commands.cpp), [toolbar preferences](gacui-toolbar-preferences.md) |
| UI-05 | Main-window state restore | **Missing** main maximized/state consumer: entry starts with a fixed requested size and centers. Detached-video Enabled/Maximized/Last X/Y persistence **exists**. Session splitters and manual grid widths are not promised cross-process persistence. | [Entry](../src/ui/gacui/main.cpp), [workspace](../src/ui/gacui/workspace_window.cpp), [detached sizing](gacui-detached-video-sizing.md) |
| UI-06 | Style / Actor / Effect selectors; Layer/margin controls | Style ComboBox and metadata editing **implemented**. **Missing** Actor/Effect document-value dropdowns; they are plain text boxes. Visible numeric arrows are a **Decision**, not absence of keyboard stepping or a reusable NumericSpinner. | [Workspace XML](../src/ui/gacui/resources/workspace.xml), [spin tradeoff](gacui-ui-alignment.md), [margin preferences](gacui-margin-spin-preferences.md) |
| UI-07 | Default menu reachability | **Partial**: `tool/line/select` has a real configurable route/dialog but no default Subtitle menu/toolbar/default chord. `tool/time/postprocess` has a real toolbar route but no default Timing menu item. Join (all four modes), Swap, row Select All and Unicode-whitespace split now have real default Subtitle menu entries. | [Structural editing](gacui-structural-editing.md), [workspace XML](../src/ui/gacui/resources/workspace.xml), [Select Lines](gacui-select-lines-port.md), [processor](gacui-timing-processor-port.md) |
| UI-08 | Language and update actions | Configured-language startup/gettext **implemented**; **Missing** `app/language` selection UI and `app/updates` checker/result operation. Startup updater preview cannot be enabled without its consumer. | [Localization](gacui-localization.md), [service preferences](gacui-service-preferences.md), [app commands](../src/command/app.cpp) |
| UI-09 | About, Log and global Help | About and Log **implemented**. **Missing** global `help/{contents,changelog,video,website,bugs}` routes; per-dialog Help links are not those commands. Forums is an orphan/template entry in the inspected wx menu too, not a proven wx command to port. | [About](gacui-about.md), [Help commands](../src/command/help.cpp), [workspace XML](../src/ui/gacui/resources/workspace.xml) |
| UI-10 | Multiple document windows / New Window | **Missing / ownership Decision** for unconditional wx `app/new_window`. Gac entry owns one local document/window; ordinary New replaces that document rather than opening an independent project. Define document/window/profile, script/media and application-quit lifetimes before adding the entry. This is not a macOS-only command. | [wx application commands](../src/command/app.cpp), [Gac entry](../src/ui/gacui/main.cpp) |

## Editing, grid and selection

### Shared-editor integration (2026-10-22)

The subsequent ASS gesture and dark-editor-default commits are integrated on ec4fdcb13, preserving current media startup, video layout and subtitle state owners. The [formal integration record](gacui-editor-colors.md#正式主树整合2026-10-22) binds six successful Gac target builds, the ordinary-user full C++ suite (2944 passed / 22 skipped / 0 failed), and headless editor/grid colors (8/0/0 and 10/0/0). It also retains the earlier restricted-context 51 failures, incomplete build windows and smoke link failure; no new GUI/IME/UIA or cross-platform acceptance is implied.

Final review aligns this feature on committed c98647073, retaining the c12 recovery and c986 drop contracts and tests; atomic commit 7052bef9c is now merged. The feature excludes the main checkout's dirty project-input/secondary-view/recovery-related work. The aligned tree receives build-only/static checks, not another native run; historical 12/0/0 and full-suite evidence do not imply recovery/drop or dirty-workspace combination acceptance. The completed editor worktrees have since been removed after evidence relocation and recoverable source snapshots; the [evidence owner map](gacui-shared-editor-evidence-archive.md) supersedes old worktree-relative locations without rewriting their results. Full editor/Phase 0 and platform gates remain separate.

The [minimal committed-mainline integration](gacui-shared-editor-integration.md) moves the ASS body to a configured stock GuiDocumentViewer, consumes the existing syntax adapter and adds focused generic text commands without changing subtitle-global command semantics. The product has no new Lua page. Required fresh links and the full C++ suite completed, but the initial Windows integration run recorded **5 passed / 1 failed / 6 NotRun**, exhausting its independent **1/1** budget at a combined ASS Tab assertion. Later menu/soft-wrap/rebind/lifecycle checks were NotRun in that initial run. Details and the confirmed fixture-visibility contract gap are recorded there; implementation is not itself acceptance, and historical experimental 11/0/0 is not a mainline pass. Old failures, independent budgets and artifacts remain unchanged in the attached experiment worktree. The user chose not to migrate the current checkout's uncommitted autosave recovery; its combination is explicitly unverified. Full EDIT-12/13 parity, LUA-03, real IME and non-Windows hosts remain outside this batch.

A subsequent offline-only followup replaces composition-only hiding with two non-focusable control visibility owners in the test fixture and adds independent Tab text/dirty/focus/public-candidate receipts, retaining the exact oracle. Affected builds pass; all six translation units complete parsing across the documented full/subset checks, while two full-configuration timeouts remain explicit rather than being rewritten as a clean run. At that offline checkpoint no application/test launch or new native budget was added; its runtime status remained the original 5/1/6 with the updated candidate NotRun.

A separately authorized corrected-fixture followup now passes the declared Windows combination **12/0/0**, using a new independent **1/1** budget with no retry. Tab text/dirty/focus, generic versus subtitle-global commands, popup actual-close, wide/narrow/restored, rebind and controller retirement all completed on the current committed-mainline runtime profile. The new result (`build-dir/artifacts/shared-editor/integration-fixture-followup/integration-summary.json`) does not overwrite the initial failure or imply full EDIT-12/13 parity, full Phase 0/editor gates, recovery, real IME/UIA or non-Windows acceptance; the two full-configuration static-analysis timeouts remain recorded.

### ASS workflow priorities (2026-10-22; offline audit only)

The [source-backed STC gap plan](gacui-ass-editor-gap-plan.md) prioritizes smart Home/End, context-sensitive pairs and ASS tag/parameter/escape double-click selection as one minimal subtitle editing loop. Existing shared helpers and public viewer input/caret APIs are the implementation basis, not a new editor engine or vendor patch. Automatic syntax foreground is already consumed; additional style attributes and disabled Preferences controls are separate wiring gaps. Markers/swatches/calltips, Alt block movement and text drag are later scopes; autocomplete is not established in the ordinary STC audit path. No implementation, build/test execution, native launch or new budget is included in this planning/cleanup update; Lua Workspace/LSP/Debug remain excluded.

| ID | Capability | Current state and remaining boundary | Source / focused record |
| --- | --- | --- | --- |
| EDIT-01 | Live Unicode body, metadata/timing drafts, formatting, Original actions, Undo/Redo/save checkpoints | **Implemented**, with focused native and real-entry histories. Bold/italic/underline/strikeout, font, four colors and video-pick routes exist. Real OS IME is a separate gate. | [Dialogue workspace](gacui-dialogue-workspace.md), [editor](../src/ui/gacui/editor_window.cpp), [document](../src/ui/gacui/subtitle_document.cpp) |
| EDIT-02 | Insert before/after, Delete, plain Duplicate, Move up/down | **Implemented** through shared history and source identities. Plain Duplicate is not a timing/frame split. | [Document operations](gacui-document-operations.md), [shared operations](../src/subtitle_editor_ops.h) |
| EDIT-03 | Swap and whole-document row selection | **Implemented** `grid/swap` and `subtitle/select/all`, with default menus and grid Ctrl-A for all source rows, including hidden fold members. Native text Ctrl-A remains text selection. Focused source-identity/history and real-entry acceptance is bounded by the linked record. | [Structural editing](gacui-structural-editing.md), [Gac XML](../src/ui/gacui/resources/workspace.xml) |
| EDIT-04 | Existing stable sorting | **Implemented** six keys Start/End/Style/Actor/Effect/Layer, all lines or each contiguous selected block. | [Document sort contract](gacui-document-operations.md#duplicate-move-and-sort-increment), `SubtitleSortKey` in [document header](../src/ui/gacui/subtitle_document.h) |
| EDIT-05 | New text and length sorting | **Implemented** all four shared comparators in all-source and contiguous selected-block scopes, including hidden rows. Stable source IDs/bookmarks, explicit timing-draft refusal, Undo/Redo, Save/restart and sort-to-Recombine/direct-timing composition have bounded native acceptance. Rendered length retains the CPS-style contract. | [Text sorting and evidence](gacui-text-sorting.md), [wx sort commands](../src/command/grid.cpp) |
| EDIT-06 | Join and recombine | **Implemented** all four Join modes and edit/line/recombine through shared algorithms, history and fold repair. Recombine retains surviving source identities and correct changed-body bookmarks; karaoke Join is not a full syllable editor. | [Structural editing](gacui-structural-editing.md), [Recombine](gacui-recombine.md), [combined native workflow](gacui-recombine-timing-workflow.md) |
| EDIT-07 | Split selected lines by Unicode whitespace | **Implemented** Gac route `edit/line/split/by_whitespace` and default Subtitle entry; shared Unicode tokenization preserves timing/metadata, fresh fragment identities and original active identity through one owning history transaction. | [Structural editing](gacui-structural-editing.md), [shared edit operations](../src/subtitle_edit_ops.h), exp `5bce4603b` |
| EDIT-08 | Other cursor/frame/video-time structural operations | **Implemented:** all eight cursor `{estimate,preserve,video}`, current-frame `{before,after}`, video-time insertion `{before,after}` and karaoke routes are mounted through shared policies and owning Gac transactions. The [final family composition](gacui-edit08-family.md) retains all eight results in one session, normal Save, clean Chinese same-profile restart and continued edits; complete source/folds/metadata/history and actually drawn CFR/VFR identities are checked. Accepted on Windows x64 RelWithDebInfo / 125%; other environments remain unrun. | [Cursor](gacui-cursor-splitting.md), [frame](gacui-frame-splitting.md), [video insertion](gacui-video-time-insertion.md), [karaoke](gacui-karaoke-splitting.md), [family acceptance](gacui-edit08-family.md) |
| EDIT-09 | Ordinary selection/navigation and visible-at-video-time selection | **Implemented** native mouse/range/toggle and Up/Down/Home/End/Page navigation; `subtitle/select/visible` selects events at current video time, not uncollapsed grid rows. | [Native grid](../src/ui/gacui/subtitle_grid.cpp), [folded workflow](gacui-folded-grid.md) |
| EDIT-10 | Selection history and explicit pinned anchor | **Implemented** independent stable-ID back/forward and one-shot pin/return/clear, separate from range anchors and content Undo. Exact next/prev navigate visible rows without creation. Native combined acceptance covers branching, sort/delete/Undo, hidden-target reveal, draft refusal, Save and same-profile restart; session navigation is not persisted. | [State boundary, failures and combined acceptance](gacui-selection-navigation.md) |
| GRID-01 | Fold projection, all eight fold commands, gutter option | **Implemented**, accepted by the 14-case/two-process workflow at Windows RelWithDebInfo / 125% only. Source identity remains authoritative. External hidden-active adapters and the exhaustive guard matrix are not all exercised. | [Fold contract and raw-evidence ledger](gacui-folded-grid.md) |
| GRID-02 | Eight adaptive columns, fonts, palette/CPS, manual native resize, bounded realization | **Implemented**, with long-document and real-entry evidence. Other DPI/platforms and measured wx performance remain **Acceptance**. No column-width cross-process persistence is planned. | [Adaptive layout](gacui-grid-column-layout.md), [grid colors](gacui-grid-color-preferences.md) |
| GRID-03 | Override-tag display | **Implemented**: three shared modes, `grid/tag/cycle_hiding`, and fixed radio commands `grid/tags/{hide,show,simplify}`. Combined native acceptance covers draft/history preservation, folded multilingual content, Save and same-profile restart. | [direct-command acceptance](gacui-grid-tag-display.md), [wx grid](../src/command/grid.cpp), [editor](../src/ui/gacui/editor_window.cpp) |
| EDIT-11 | Row Copy/Cut/Paste and field-selective Paste Over | **Implemented** codec/history/dialog routes with focused evidence. Actual cross-application native clipboard transport remains **Acceptance**, distinct from injected service fixtures. | [Clipboard prerequisite and evidence](gacui-document-operations.md#isolated-native-acceptance-prerequisite-and-failed-attempt), [Paste Over](gacui-document-operations.md#field-selective-paste-over-increment-bounded-host-acceptance) |
| EDIT-12 | ASS-aware body input | **Partial implementation; integration acceptance tracked above.** ASS single-paragraph normalization, soft wrap and Shift+Enter source escape are present. The new [ASS semantic-input increment](gacui-ass-editor-semantics.md) implements smart Home/End, brace/parenthesis editing and ASS escape/tag double-click selection on shared helpers; its new GUI scenarios are compile-only/NotRun this batch. Alt block movement and other presentation/assistance remain outside this increment; native generic editing is not full STC parity. | [wx styled editor](../src/subs_edit_ctrl_stc.cpp), [shared primitives](../src/subtitle_edit_ops.h) |
| EDIT-13 | Call tips, inline spelling/thesaurus and marker/error assistance | **Partial implementation; integration acceptance tracked above.** Ordinary-body syntax now consumes the existing tokenizer/palette adapter and option updates. Call tips, inline spelling/thesaurus and marker/error assistance remain missing; separate Spell Checker exists. Fresh-profile dark editor defaults and an explicit pending-only [theme-color restore](gacui-editor-colors.md) are implemented; saved colors are preserved. Individual syntax controls, GUI theme acceptance and full editor parity are not included. | [ASS adapter](gacui-ass-style-projection.md), [remaining preferences](gacui-preferences-remaining.md) |
| EDIT-14 | Alleged autocomplete and ASS text-drag parity | **Unconfirmed / Decision**: no ordinary wx autocomplete implementation was established by this audit; generic old “completion” wording is not enough. ASS text-drag helpers exist, but equivalence of native Gac text dragging needs a focused audit before a definite gap claim. | [wx styled editor](../src/subs_edit_ctrl_stc.cpp), [shared preview helpers](../src/subtitle_edit_ops.h) |
| EDIT-15 | Direct adjoin/continuous timing and combined lead command | **Implemented** time/continuous/{start,end} via shared AdjoinSelection, plus exact sequential time/lead/both through the existing lead adapter. Source-neighbor selection, hidden rows, drafts, Undo/Redo and same-profile Save/restart have combined native acceptance. This is not full karaoke timing-unit behavior. | [Direct timing](gacui-direct-timing.md), [combined native workflow](gacui-recombine-timing-workflow.md) |

## Subtitle files and document lifecycle

| ID | Capability | Current state and remaining boundary | Source / focused record |
| --- | --- | --- | --- |
| FILE-01 | New, ordinary ASS/SSA/SRT Open, Save/Save As, close guards | **Implemented** guarded draft/history/adoption lifecycle. Native window close works; exact shared `subtitle/close` and `app/exit` routes are absent. Window-close versus whole-application exit must stay explicit for UI-10. Successful saves do not close the independent stability issues below. | [Document operations](gacui-document-operations.md), [SRT decisions](gacui-srt-workflow.md), [entry persistence](gacui-entry-persistence.md) |
| FILE-02 | Ordinary TXT, MicroDVD SUB, TTXT, Matroska subtitle input | **Implemented for the accepted input batches**: TXT options, MicroDVD embedded/selected FPS and Matroska ASS/UTF8 text tracks in MKV/MKA/MKS share guarded Open/Recent/startup replacement, cancellation and explicit ASS conversion. Matroska uses owned SRT-default snapshots only for UTF8, embedded ASS metadata otherwise, worker-safe progress and read-only source backup protection. TTXT 1.0/1.1 and ASS/SSA/SRT remain connected. **Verification limits**: Matroska SSA/attachments and legacy-backend runtime are not certified here; header scanning has no bounded cancellation latency. MicroDVD retains midpoint-frame timing and unrelated-SUB rejection. Styles-only import, Manager import and Export are separate consumers; embedded-from-video Open is delivered under FILE-03. Writer-only STL/Encore/TranStation are not missing readers. The inherited multi-character TXT actor-separator defect remains separate. | [Matroska intake and retained failures](gacui-matroska-intake.md), [MicroDVD intake](gacui-microdvd-intake.md), [TXT intake](gacui-txt-intake.md), [TTXT intake](gacui-ttxt-intake.md), [document extension gate](../src/ui/gacui/subtitle_document.cpp), [format registry](../src/subtitle_format.cpp) |
| FILE-03 | Explicit charset / embedded-from-video Open | **Implemented**: ASS/SSA/SRT/TXT/MicroDVD explicit charset shares the existing picker, owned per-request encoding and guarded replacement owner. TXT charset precedes options and accepted owned configuration; MicroDVD charset precedes embedded/selected FPS with an owned video/default seed. `subtitle/open/video` uses cached current-Matroska text availability, owned source identity and shared track/runner/adoption flow; current media is preserved with fresh subtitle UI, unlike reload UI restoration or ordinary linked-file policy. Full text-family, current-video ASS/UTF8, conversion, Recent and saved-ASS/container startups compose across one shared profile and three normal processes. TTXT XML/container encodings are not advertised by the text route. **Verification limits**: native SSA/all-charset conversion, bitmap-only current-video containers, Discord runtime observation and Linux/macOS are not certified. The existing general SRT-default worker snapshot gap remains separate from these delivered consumers. | [Charset intake and all retained failures](gacui-charset-intake.md), [Current-video composition and retained evidence](gacui-current-video-intake.md), [Workspace XML](../src/ui/gacui/resources/workspace.xml), [wx subtitle](../src/command/subtitle.cpp) |
| FILE-04 | Autosave-copy discovery/recovery picker | **Implemented** `subtitle/open/autosave`: owned directory/catalog snapshot, strict local timestamp/mtime ordering, candidate/version selection and modal cancellation. Discovers periodic ASS, recovered ASS and the bounded compatible ASS/SRT/TTXT/TXT/SUB original-copy formats, with source-writer eligibility governing automatic creation, preserving source extension case. Selected paths use the existing dirty/TXT/FPS/worker/backup/adoption/MRU owner; missing/stale/cancelled requests retain the prior document. Real original/periodic writers, recovery categories, conversion, Recent and same-profile restart compose in native acceptance. Writers are unchanged; the catalog is wx-independent, not a wx picker migration or automatic startup/crash-recovery policy. | [Recovery contract, acceptance and retained failures](gacui-autosave-recovery.md), [Autosave consumers](gacui-preferences-port.md), [external changes](../src/ui/gacui/external_file_changes.cpp) |
| FILE-05 | Subtitle recent files | **Implemented** File → Recent and zero-based `recent/subtitle/N`, using the ordinary guarded replacement/adoption owner. Accepted Open/Save promotes actual paths; missing-only pruning, failed/cancelled-owner preservation, Save As index reordering and same-profile restart are certified together. Existing reader/charset limits remain FILE-02/03. | [Subtitle Recent intake and retained failures](gacui-subtitle-recent.md), [media MRU](gacui-media-recent.md) |
| FILE-06 | Startup filename and native file-drop intake | **Complete within the accepted ordinary-text, wx-style single-project contract**: multiple startup operands and every drop classify first-per-kind video/audio/timecodes/keyframes and select one ordered subtitle candidate and Main/Secondary destination. Main reuses guarded replacement/adoption; read-only secondary shares options/FPS/runner without main history/backup/MRU mutation and actually draws independently. Staged cancellation, failed-video timeline isolation and busy no-replay compose with Save/Recent/restart on the merged shared editor. Sole recognized non-Matroska audio/video startup now reuses the same aggregate owner; unflagged sole MKV/MKA/MKS and text retain ordinary main-subtitle compatibility. Explicit [`--media`](gacui-matroska-media-cli.md) opts exactly one recognized MKV/MKA into the existing media aggregate with pre-profile/UI validation. This followup and the Gac-owned demand/allocation repair passed the bounded combined workflow: explicit native 8 scenarios/3 exits, workspace, three compatibility entries and full C++; the stale focused-text menu inventory was corrected only in the test and passed its single authorized media followup. All five original native failures and the first post-repair media failure remain retained. See [repair evidence](gacui-video-canvas-layout.md#final-focused-followup-and-acceptance). The native-5 dynamic trigger remains unproven; results are configuration-bound. The [current-editor closeout](gacui-file06-closeout.md) verifies all nine selected integration targets after the ASS-gesture/default-color merge, retaining all failures and correcting only two test input preparations. See [sole-media CLI](gacui-sole-media-cli.md) for the bounded batch and compatibility evidence. Multi-document ownership, recursive directories and full bitmap/embedded-secondary parity are separate capabilities, not FILE-06 prerequisites. | [Contract, retained failures and final merged acceptance](gacui-project-input.md), [historical startup](gacui-startup-intake.md), [historical drop](gacui-file-drop.md) |
| FILE-07 | Project media associations and save rebasing | **Implemented** audio/video/timeline loading policy, prompt ordering and relative reference handling. This is not embedded-subtitle import. | [Associated media](gacui-associated-media.md), [timeline files](gacui-timeline-files.md) |

The subsequent [shared-viewer intake acceptance](gacui-intake-viewer-validation.md)
closes the previously excluded charset, Matroska and tools helper gates on the
merged product: three CTests, thirty ordered cases and seven normal processes.
It changes tests only. The later [detached-secondary/lifecycle acceptance](gacui-detached-secondary-lifecycle.md)
closes actual dock/detach/timing/hide/show/native-close/re-detach presentation and
cooperative pending-secondary Resources teardown, without adding input capabilities.

## Tools, dialogs, scripts and Export

| ID | Capability | Current state and remaining boundary | Source / focused record |
| --- | --- | --- | --- |
| TOOL-01 | Properties, Attachments, Style Editor, modeless Styles Manager/catalogs | **Implemented** real XML/controller/history operations, not blanket missing tools. Manager TXT options are implemented separately from ordinary TXT Open. | [Styles Manager](gacui-style-manager.md), [TXT import](gacui-text-import.md), [tool ownership](gacui-tools-menu-audit.md) |
| TOOL-02 | Find/Replace, Find Next/All, modeless results | **Implemented**, including per-subtitle-line replacement reports with complete final fields, all original/final ranges, occurrence counts, copy and historical navigation. Find remains per occurrence. Both hosts prepare shared aggregation before live mutation; unsupported overlapping normalized spans are rejected, not repaired. | [Search port and focused acceptance](gacui-search-replace-port.md), [Gac report](../src/ui/gacui/search_results_dialog.cpp), [wx report](../src/dialog_search_results.cpp) |
| TOOL-03 | Select Lines | Dialog, matcher, modeless lifecycle and configurable `tool/line/select` **implemented**. Default menu affordance remains UI-07. | [Select Lines](gacui-select-lines-port.md) |
| TOOL-04 | Translation/Styling assistants, Spell Checker | **Implemented** focused consumers and topic-specific acceptance. Inline body assistance and full ordinary-editor syntax behavior remain separate. | [Translation](gacui-translation-preferences.md), [dialogue workspace](gacui-dialogue-workspace.md), [tool routes](gacui-main-toolbar.md) |
| TOOL-05 | Resample, Shift Times and Timing Post-Processor | **Implemented** preparation/publication adapters and actual dialogs. The processor still has a Gac-specific algorithm adapter, not a fully shared core algorithm. Its default-menu gap remains UI-07; real toolbar is not missing. Direct continuous-timing commands remain EDIT-15. Full tool/media combinations are not implied by individual passes. | [Resample](gacui-resample-port.md), [Shift Times](gacui-shift-times-port.md), [processor](gacui-timing-processor-port.md) |
| TOOL-06 | Kanji karaoke timing copier | **Implemented** owned selection/timing workflow; **not** full karaoke segmentation/syllable editing or `audio/karaoke`. | [Copier boundary](gacui-karaoke-copier-boundary-review.md) |
| TOOL-07 | Check fonts, font portability/variant audit, normalization | **Implemented frontend**. Initial analysis and every option-driven or failed-Apply rebuild now use the shared combined safety entry; GUI owns only snapshots, presentation and interaction. Per-finding safe/reason/selected, native language/explicit-option changes, stale Apply, exact Undo/Redo and editor Save have a dedicated regression contract. The pre-baseline integration gap recorded during TOOL-02/09 is addressed independently, not by relaxing eight to three. Install/remove and deferred-teardown matrices remain limited. | [Font audit](gacui-font-audit.md), [native audit](gacui-font-audit-native.md), [historical TOOL-02/09 regression](gacui-tools-workflow.md#current-validation-result) |
| TOOL-08 | Font Collector | **Partial** supported collector frontend exists; ZIP remains explicitly **Deferred**. Font Usage Inventory is a different tool, not supplied by this entry. | [Collector](gacui-font-collector.md) |
| TOOL-09 | Aggregate Font Usage Inventory | **Implemented Gac frontend** `tool/font_usage_inventory`: File-menu modeless saved-ASS list, directory/files, recursive and threshold controls, precise watched updates, selectable readonly fields and plain-text list/fragment copy. Reuses the imported scanner and native watcher, independent of the active document. The separate `AegisubGac` entry still does not expose the normal CLI. | [Gac inventory](gacui-font-usage-inventory.md), [12-case real-entry composition and limits](gacui-tools-workflow.md), [shared contract](fontcollector.md#aggregate-font-usage-inventory) |
| LUA-01 | Lua Manager, global/local script lifecycle, dynamic macros, parameter forms, script mutation/history | **Implemented** neutral engine and Gac adapters; final native topic records supersede its earlier partial attempts. Native exceptional quit and partial-constructor safety are not thereby established. | [Lua port and explicit limits](gacui-automation-port.md) |
| LUA-02 | External DAP Live Debug and general Lua Preferences | **Implemented** external listener/consumer with next-start option timing. Not a built-in IDE or Lua source workspace. | [Service preferences](gacui-service-preferences.md), [Lua port](gacui-automation-port.md) |
| LUA-03 | Lua Workspace source editing, built-in debugger panes, LuaLS lifecycle | **Missing Gac consumers**. Shared classes and gray editor/LuaLS fields do not establish source-document, dirty/close, language-server or shutdown ownership. | [Service boundaries](gacui-service-preferences.md), [Preferences](gacui-preferences-port.md) |
| LUA-04 | Plugin Bridge/.NET | **Missing / target Decision**; build still requires wx host. Separate from working Lua macros and Export. | [Root build contract](../CMakeLists.txt), [Lua gaps](gacui-automation-port.md#explicit-gaps-and-limits) |
| LUA-05 | Saved Lua parameter configuration across ASS disk/reopen | **Unestablished persistence**, distinct from the accepted same-AssFile SaveSettings/LoadSettings precision chain. Current ProjectProperties writer does not emit `automation_settings`; this audit does not turn that topic limit into a newly reproduced defect or assert wx parity without its writer comparison. | [Lua settings limits](gacui-automation-port.md#explicit-gaps-and-limits) |
| EXPORT-01 | Export dialog, built-in/Lua filters, parameter configuration, framerate traversal and EBU options | **Implemented** supported adapters and focused acceptance. Export writer availability does not expand ordinary Open; cancellation after output writing and new atomic writer semantics are not promised. | [Export](gacui-export.md), [EBU options](gacui-ebu-export-options.md), [Lua limits](gacui-automation-port.md#explicit-gaps-and-limits) |
| TOOL-10 | ASSDraw and full interactive karaoke editing | **Deferred**, not falsely completed by a gray ASSDraw toolbar slot or the timing copier. Simple missing karaoke split/join commands remain EDIT-06/08, not silently erased by this policy. | [Toolbar](gacui-main-toolbar.md), [workflow scope](gacui-workflow-acceptance.md) |

## Audio, video and presentation

| ID | Capability | Current state and remaining boundary | Source / focused record |
| --- | --- | --- | --- |
| MEDIA-01 | Audio/video open, track/provider selection, cancellation, dummy/blank/noise sources, Details | **Implemented** real async candidate/adoption lifecycles. Actual provider activation/fallback must be observed, not inferred from requested configuration. | [Audio open](gacui-audio-open.md), [media workflow](gacui-media-workflow.md), [Dummy Video](gacui-dummy-video.md) |
| MEDIA-02 | Timecodes/keyframes Open/Save/Close/MRU and ASS associations | **Implemented** effective timeline and source distinctions. | [Timeline](gacui-timeline-files.md), [associated media](gacui-associated-media.md) |
| MEDIA-03 | Manual and automatic SceneChange | **Implemented** real scanner UI/progress/cancel, cache reuse and automatic prompting/adoption. Earlier “menu disabled / next frontend” statements are historical. Backend/feature-off/nested-owner matrices retain topic limits. | [Manual](gacui-scenechange-ui.md), [automatic](gacui-scenechange-auto.md) |
| AUDIO-01 | Draft/applied/current/dynamic selection playback, sections, toggle, to-end, commit/next/lead/timing | **Implemented** exact shared routes in current dispatcher. Dynamic selection is no longer absent; draft/applied/frozen ranges remain distinct. | [Media dispatcher](../src/ui/gacui/workspace_media_commands.cpp), [playback consumers](gacui-audio-playback-preferences.md#playback-consumers) |
| AUDIO-02 | Scroll ±128 pixels, go-to-center, host pan/fit/zoom, auto-commit/next/scroll, Medusa | **Implemented**, preserving separate semantics. Host half-viewport pan and fit are not substitutes for exact shared scroll/center routes, which now also exist. | [Media commands](gacui-media-commands.md), [AudioWindow](../src/ui/gacui/audio_window.cpp) |
| AUDIO-03 | Waveform, optional Skia spectrum/multichannel/downmix/frequency/computation, amplitude/volume, marker drag/snap/context | **Implemented with build/backend gates**. Legacy/Skia-OFF mono is not a graphics-failure fallback. Physical output and all backend/device combinations remain Acceptance. | [Audio panel](gacui-audio-panel.md), [Skia audio](gacui-skia-audio.md), [waveform](gacui-waveform.md) |
| AUDIO-04 | Shift+wheel vertical amplitude gesture | **Missing input route**; amplitude slider and volume linking already work. Horizontal wheel zoom/pan must not be called equivalent. | `AudioWaveform::Wheel` in [waveform source](../src/ui/gacui/audio_waveform.cpp), exp `af38c9467` |
| AUDIO-05 | Save selected subtitle range as audio clip | **Missing** `audio/save/clip` frontend/command, an older gap independent of the latest exp increments. | [wx audio command](../src/command/audio.cpp) |
| AUDIO-06 | Interactive audio karaoke/segmentation/syllable UI | **Deferred**, explicit disabled placeholder; karaoke-mode keyframe/color fields have no matching consumer. | [Workspace XML](../src/ui/gacui/resources/workspace.xml), [workflow scope](gacui-workflow-acceptance.md) |
| VIDEO-01 | Coordinated play/line/stop, audio-clock and drawn-frame gates, seek/step/Jump To/fast jump | **Implemented**, with focused deterministic/real-media evidence. The two retained original user reports remain separate unresolved acceptance obligations below. | [Playback](gacui-playback.md), [seek gates](gacui-media-seek.md), [fast jump](gacui-fast-jump-preferences.md) |
| VIDEO-02 | Waveform middle seek during playback | **Partial semantic parity**: middle seeking works, but active Gac Seek restarts Begin/Stop audio/draw gates. wx continuous-audio repairs do not automatically change this controller. No new runtime defect was reproduced by this audit. | [Playback contract](gacui-playback.md), [controller](../src/ui/gacui/playback_controller.cpp) |
| VIDEO-03 | Keyframe/boundary navigation and seek focus | **Missing** `video/frame/{prev,next}/{keyframe,boundary}` and `video/focus_seek`. Ordinary step/jump and slider keyframe marks do not supply them. | [wx video commands](../src/command/video.cpp), [Gac dispatcher](../src/ui/gacui/workspace_media_commands.cpp) |
| VIDEO-04 | Seek to selected subtitle and cycle subtitle provider | Direct subtitle-sync toggle and live libass/CSRI switching **implemented**. **Partial** exact `video/opt/autoscroll` and `video/subtitles_provider/cycle` commands absent. | [Video owner](../src/ui/gacui/video_window.cpp), [provider workflow](gacui-advanced-media-preferences.md) |
| VIDEO-05 | Secondary-subtitle strip and current-time keyframe highlight | **Partial**: ordinary-text secondary strip and shared-option toggle have actual independent-draw evidence. The ordinary-text docked/detached secondary workflow is accepted, including paired host transfer, seek/timecodes, hide/show, native close and re-detach; see [current closeout](gacui-file06-closeout.md). Bitmap/VobSub/embedded selection, watchers and current-script-follow parity remain outside FILE-06. Time-field keyframe coloring remains absent separately from implemented slider marks. | [Secondary contract and verification limits](gacui-project-input.md), [Workspace XML](../src/ui/gacui/resources/workspace.xml), `VideoWindow::RefreshTimeFields`, [alignment](gacui-ui-alignment.md) |
| VIDEO-06 | Dock/detach, sizing/zoom/custom/DPI, aspect ratio, overscan and content pan/reset | **Implemented**, with scoped geometry/input acceptance. **Partial** command compatibility: Gac `video/ar/*` does not dispatch wx `video/aspect/*`; help-name normalization is not an execution alias. | [Aspect](gacui-video-aspect.md), [detached sizing](gacui-detached-video-sizing.md), [pan](gacui-video-pan.md), [dispatcher](../src/ui/gacui/workspace_media_commands.cpp) |
| VIDEO-07 | Display/raw screenshots, image clipboard, coordinates, color pickup, raw magnifier | **Implemented** distinct source-vs-presented capture contracts. Native clipboard/device/environment acceptance is not supplied by service injection. | [Readback](gacui-capture-readback.md), [pan/capture](gacui-video-pan.md) |
| VIS-01 | Supported None/Drag/rectangular Clip UI and position↔move subtool | **Implemented** direct UI with preview/commit/history/lifetime evidence. **Partial** shared tool switching: `video/tool/{cross,drag,clip}` dispatch is absent; None is not proven full wx crosshair parity. | [Supported tools](gacui-visual-tools.md), [tool enum/controller](../src/ui/gacui/video_visual_tools.h) |
| VIS-02 | Advanced rotation/scale/vector clip/measure/perspective/tracking/text-label tools; Static Shear, Geometry Linking, Best Fit | **Deferred** by current visual-tools policy. Shared solver/controller imports do not add a Gac tool or UI. Supported Drag/rectangular Clip are not themselves withdrawn. | [Scope](gacui-visual-tools.md), [geometry linking](visual-tools-geometry-linking.md), [recent increments](#recent-exp-increments) |
| PRESENT-01 | Parent-composited OpenGL/libplacebo, actual drawn identity and optional Skia audio | **Implemented**, Windows/configuration scoped. No CPU/WARP recovery fallback is promised. wx's new OpenGL/DXGI swap-chain mitigation is **Host-specific**, not a second Gac presentation path to port. | [Single-parent composition](gacui-composited-video.md), [renderer](gacui-video-renderer-preferences.md), [wx DXGI](opengl-presentation.md) |

## Preferences, runtime and supported targets

The source contains **15 pages / 213 descriptors**. At this baseline there are
**82 literal-disabled snapshot-preview-bound controls: 81 option-backed previews
plus one notice**. These are not 82 missing features or runtime enabled counts.
Map actual `PreviewValues[n]` bindings, not stable control-name suffixes; a
Hotkeys field disabled until Edit is staging state, not another missing option.

| ID | Capability / remaining preview family | Current state and dependency | Source / focused record |
| --- | --- | --- | --- |
| PREF-01 | Native Preferences, typed page drafts, Apply/OK/Cancel/Restore, Hotkeys transaction | **Implemented**, with focused runtime/profile evidence. Options and hotkey files are separate persistence boundaries, not an all-files atomic transaction. | [Preferences contract](gacui-preferences-port.md), [options projection](../src/ui/gacui/preferences_options.cpp) |
| PREF-02 | General, Backup/recovery/external changes, editor height/font/dictionary/counter, grid font/palette/CPS, toolbar/bar/hotkeys, format default catalogs | **Implemented supported subsets**, not wholesale missing pages. Default catalogs do not enable unsupported ordinary Open formats; dictionary changes affect new checker sessions. | [Remaining inventory](gacui-preferences-remaining.md), [default styles](gacui-default-styles-workflow.md), [grid colors](gacui-grid-color-preferences.md) |
| PREF-03 | Audio/Video behavior, advanced provider/player/cache/renderer/SceneChange controls | **Implemented where compiled/registered**. Subtitle-provider selection is live; compositing backend is construction/restart-time. Requests/fallback/stored values are not proof of actual activation. | [Advanced media](gacui-advanced-media-preferences.md), [platform gates](gacui-platform-backend-preferences.md) |
| PREF-04 | Interface 26 + Colors 26 previews | **Missing consumer / Decision**: STC/call tips/syntax/swatch/markers, wx Skia-grid switches, audio syllable color and syntax/visual palettes. Existing native grid, grid colors and separate checker are not missing wholesale. | [Actual preview XML](../src/ui/gacui/resources/preferences.xml), [descriptor schema](../src/ui/gacui/preferences_placeholders.cpp), [remaining inventory](gacui-preferences-remaining.md) |
| PREF-05 | Visual Tools 15, karaoke keyframe 1, Lua Workspace/LuaLS 5 previews | **Deferred or missing owning operation**, not UI-only checkbox work. First establish the matching tool/editor/language-server ownership; Lua Workspace is LUA-03. | [Service preferences](gacui-service-preferences.md), [visual scope](gacui-visual-tools.md) |
| PREF-06 | Seven AVS/downmix/sample-rate/PortAudio/OSS backend fields | **Unsupported target consumers**: factories/device enumeration are not registered/linked for this Gac target. Distinct from working DirectSound/XAudio2/FFMS/LSMAS subsets. | [Platform/backend boundary](gacui-platform-backend-preferences.md) |
| PREF-07 | Startup updater 1 + Advanced warning notice 1 | Updater **Missing** service/UI chain (UI-08); notice is structural, not an unimplemented option. | [Service inventory](gacui-service-preferences.md), [Preferences schema](../src/ui/gacui/preferences_placeholders.cpp) |
| PREF-08 | Discord presence, Lua general settings and external DAP | **Implemented with capability/consumption timing limits**. Controlled IPC is not external-account availability; applying listener settings does not restart a running listener. | [Service preferences](gacui-service-preferences.md), [Lua port](gacui-automation-port.md) |
| RUNTIME-01 | Host-neutral runtime, queue/timers, cancellation/progress, native dialogs, isolated profiles and development observation | **Implemented** reusable boundaries with focused evidence. Debug/test HTTP service is opt-in, not a normal-user runtime dependency. Constructor-failure, exceptional shutdown and all nested-loop ownership remain separate review/acceptance partitions. | [Probe evidence](gacui-probe-progress.md), [Lua limits](gacui-automation-port.md#explicit-gaps-and-limits) |
| PLATFORM-01 | Windows Gac host | **Implemented supported build target**; Windows and MSVC-compatible toolchain are enforced. Local app-library/catalog staging is not a shipping installer. | [Gac CMake guard](../cmake/Gacui.cmake), [target](../src/ui/gacui/CMakeLists.txt) |
| PLATFORM-02 | Linux/Wayland and macOS/Cocoa Gac hosts | **Missing host/backend ports**, not merely an unrun GUI test. Shared-core/compiler portability does not implement these hosts; macOS-only app window command IDs belong here. | [Build guard](../cmake/Gacui.cmake), [wx platform commands](../src/command/app.cpp) |

## Acceptance and release obligations

These remain alongside implementation work, not a substitute for the missing
operations above and not a reason to rerun every old test after a docs update.

| ID | Remaining obligation | Required distinction / evidence |
| --- | --- | --- |
| ACCEPT-01 | Complete paired wx/Gac editing/media workflow, pane proportions and focus | Same representative inputs and comparable interactions; individual module passes do not prove composition or UX parity. [Alignment](gacui-ui-alignment.md), [workflow record](gacui-workflow-acceptance.md). |
| ACCEPT-02 | Real IME, native cross-application clipboard, OEM/non-US/dead keys | Native control/service tests and isolated input are not equivalent to actual OS composition/candidate/clipboard transport. [Hotkey limits](gacui-hotkeys.md#text-and-native-key-limits). |
| ACCEPT-03 | Other supported DPI/transitions, physical multi-monitor, GPUs/drivers, integrated/hybrid, RDP/VM, device recovery | Windows 125% folded acceptance and simulated fractional scaling do not cover this matrix. No independent child swap or implicit CPU fallback should be invented to hide it. [Presentation](gacui-composited-video.md). |
| ACCEPT-04 | Physical audio quality, drift/seek and visible/audible A/V synchronization | Decoded/uploaded/drawn identities and throughput counters are not perceptual latency or hardware-output acceptance. Complex-media/Opus four-gate results are already recorded passing; do not resurrect that old failure as current without evidence. [Media seek](gacui-media-seek.md). |
| RELEASE-01 | Whole-application accessibility, all-language/RTL/theme/font coverage | Existing framework UIA, gettext/catalog builds and focused English/Chinese scenes are useful but not sign-off for roles/names/text/selection/focus/high contrast/assistive tools or every locale. [Localization](gacui-localization.md), [XML accessibility boundary](gacui-xml-layout.md). |
| RELEASE-02 | Reproducible Gac packaging/fresh-machine deployment/update/uninstall and dependency/license review | Stage all supported providers, resources, catalogs and required notices; local copied DLLs and wx-target installation are not a Gac release package. [Release baseline](gacui-release-upgrade.md). |
| RELEASE-03 | Equivalent-workflow performance, default-host switch and wx retirement | Measure conversion/layout/refresh/memory plus visible correctness on equivalent inputs. Default wx host and optional Gac build remain; retire wx only after retained workflows and supported release/platform gates pass without fallback. [Root host switches](../CMakeLists.txt), [probe release gates](gacui-probe-progress.md). |

## Recent exp increments

This delta register supplements the older gaps above; it does not replace them.
Fixes/refactors/build/translation/test commits are not automatically new port
tasks. Shared improvements already consumed by Gac must not be duplicated.

| Origin | User-visible change | Ledger disposition |
| --- | --- | --- |
| `390c83c79`, `20d5d290e` | Text/stripped-text/raw-length/rendered-count sorting, both scopes | **Implemented**, EDIT-05; [new focused and combined native evidence](gacui-text-sorting.md) supplements, rather than reuses, the old six-key evidence. |
| `7a197c303` | Join with ASS line breaks | **Implemented**, EDIT-06, together with concatenate/keep-first/karaoke Join; Recombine is separately delivered with the combined direct-timing workflow. |
| `5bce4603b` | Unicode-whitespace split | **Implemented**, EDIT-07, through the real structural-editing route; not plain duplication or generic text splitting. |
| `af38c9467` | Shift+wheel vertical audio zoom | **Missing gesture**, AUDIO-04; slider exists. |
| `436c44b40` | Per-subtitle-line replacement reports, complete final text and multiple original/final ranges | **Implemented frontend parity**, TOOL-02, using one shared pre-mutation aggregation rather than isolated per-hit Gac rows. |
| `f9a308436` and its follow-ups | Aggregate inventory engine/JSON CLI and modeless watched Font Usage List | Shared/normal CLI and **Gac frontend implemented**, TOOL-09. Collector/audits remain separate tools; normal CLI availability is not inferred for `AegisubGac`. |
| `68a8f0f7c` | Persistent folding-column visibility | **Implemented** by `a69b80fc5`, GRID-01, with scoped two-process acceptance. |
| `1e4b9c0a8` | Static X/Y Shear, drag/nudge/reset/preferences | **Deferred**, VIS-02. |
| `3a3a065c1` | Geometry Linking for origins/clips | **Deferred**, VIS-02; existing Gac Drag does not automatically use the new override planner. |
| `162f97c8a` | Perspective Best Fit (No Reduction) | **Deferred**, VIS-02; shared solver is not Gac Measure/Perspective UI. |
| `cbcdedaed` | Color-swatch click-to-edit opt-in policy | **Deferred consumer/design**, EDIT-13/PREF-04; no mandate to start ordinary highlighting. |
| `9362e527f` | Windows wx OpenGL/DXGI presentation mitigation | **Host-specific**, PRESENT-01; record it, do not commission a second Gac swap chain. |

Older exp continuous-audio/middle-seek repairs (`5d7e482e3`, `6bda38bd4`) also
need semantic comparison against VIDEO-02, not an assumption that imported wx
controller code altered Gac's independent playback controller. Existing shared
font intent, Lua precision, checked timing, charset, I/O and path repairs should
be consumed at their owning boundaries; this ledger does not reopen their
completed fixes as new frontend projects.

## Stability and retained unknowns

| ID / observation | Current classification | Planning boundary |
| --- | --- | --- |
| GAC-VIDEO-001: seek-track click does not seek; GAC-VIDEO-002: repeated Next changes number but not picture | **Unresolved original user reports**; source seek/step and other fixtures do not refute them. | Retain exact requested/accepted/drawn/input evidence requirements and the user's deferred-cleanup scope. [Original report queue](gacui-probe-progress.md#open-user-reported-defects-final-cleanup-queue). |
| Save As followed by HTTP Controls timeout | **Root cause and introducing commit unknown**. Later non-reproduction is not a repair. | Dedicated three-launch/900-second diagnostic budget exhausted; no new reproduction is authorized by this ledger. Opt-in failure collection may accompany naturally recurring ordinary acceptance. [Retained chain](gacui-entry-persistence.md). |
| Managed `File.Replace` Win32 1175 | **Reproduced, root cause unknown**, independent of the HTTP timeout and application-owned locked-destination cases. | Separate stability investigation, not mixed into row commands or a larger Save As error tree. [Workflow evidence](gacui-workflow-acceptance.md). |
| Earlier Preferences queued-click/state-publication observation | **Unknown retained observation**, distinct from repaired footer readiness and font-Apply/Cancel mailbox ownership. | Do not claim that later passes identified every earlier stall, or that all Preferences is currently unusable. [Default-style evidence](gacui-default-styles-workflow.md), [entry observation chain](gacui-entry-persistence.md). |
| SDK UIA dispatcher interprets pending WM_QUIT as request pointer | **Known root cause, deferred upstream/SDK repair**, not locally fixed. | Preserve exceptional/terminal-quit limitation and release risk; do not modify vendor merely to close this ledger. [SDK evidence](gacui-sdk-known-issues.md). |
| Fractional-DPI extent minimum, prior font wait and standalone presenter capture | Extent issue has a scoped project-local adaptation; font wait remains unexplained; both standalone capture attempts failed. | Keep their distinct scopes: no upstream/all-DPI repair claim, no invented font fix, and no presenter runtime pass. [SDK limits](gacui-sdk-known-issues.md), [merge evidence](gacui-probe-progress.md#current-integration-evidence). |

## Next work and dependencies

This is the proposed sequencing of **unfinished old and new work**, not an
instruction to implement every row in one batch. A user-approved batch still
needs a bounded requirement matrix and actual artifact-producing workflow.

EDIT-08 is closed by the [eight-route family acceptance](gacui-edit08-family.md), supplementing its cursor, frame, video-insertion and karaoke stage records. It is no longer an unfinished work package. EDIT-10 is separately closed by the [selection-state and combined acceptance record](gacui-selection-navigation.md); remaining work packages still need their own explicit scope.

| Order | Work package | Prerequisite / exit boundary |
| --- | --- | --- |
| Closed | GRID-03 direct override-tag commands | Fixed Show/Simplify/Hide radio routes now share the existing cycle preference and pass the [combined native acceptance](gacui-grid-tag-display.md). EDIT-10 selection history, explicit pinned anchor and exact visible next/prev routes remain closed by their [combined acceptance](gacui-selection-navigation.md); these delivered capabilities are not unfinished work packages. |
| 2 | Remaining ordinary document workflows: close/exit aliases; UI-10 separately | FILE-02 TXT/TTXT/MicroDVD and the bounded Matroska ASS/UTF8 batch, FILE-05 Subtitle Recent, FILE-03 explicit charset and FILE-04 recovery retain their recorded completion limits. FILE-06 is now closed by [single-project mixed startup/drop and Main/Secondary acceptance](gacui-project-input.md), including shared options/FPS, resource settlement, Save/Recent and merged shared-editor composition. Unselected charset/Matroska/tools native-helper migrations and detached-secondary evidence remain verification limits, not missing ordinary-reader claims. Multi-document/session ownership and recursive directories are independent capabilities rather than FILE-06 prerequisites. Select subsequent work from actual remaining workflow gaps. |
| 3 | Everyday affordances and command parity: UI-04 through UI-09, AUDIO-04/05, VIDEO-03/04/06, VIS-01 | Prioritize actual unreachable defaults and semantically missing operations before cosmetic aliases. Actor/Effect dropdowns, main-window state and language/updater ownership remain explicit; no field is enabled before a consumer exists. TOOL-02 report aggregation is delivered, not a remaining frontend gap. |
| 4 | Separately scoped LUA-03/04 decisions and proven remaining tool workflows | TOOL-09's imported-engine frontend is delivered. Lua Workspace/Plugin Bridge require independent source-document/process/lifetime designs, not extensions of the existing macro button. New tool batches should follow demonstrated workflow gaps rather than repeat completed IDs. |
| Parallel gates | ACCEPT-01 through ACCEPT-04 and unresolved user-report obligations | Revalidate representative compositions/environments when affected; do not replace absent features with more narrow passing tests, or consume exhausted failure budgets without authorization. |
| Release sequence | RELEASE-01/02/03, supported platform declaration and PLATFORM-02 decisions | Accessibility, packaging/dependencies/notices and equivalent-workflow evidence precede default-host switch/wx retirement. Non-Windows host work is an implementation decision, not a test checkbox. |
| Not active by this ledger | Advanced visual tools, automatic highlighting, full karaoke editing, ZIP, ASSDraw, cross-process column widths; dedicated Save As/1175 investigation | Preserve explicit deferrals/exclusions. They are visible in the total inventory without becoming the next batch. |

Each structural/editing batch must use representative multilingual content with
existing fold groups/hidden source rows where applicable, real selection and
drafts, independent complete ASS/identity/metadata oracles, Undo/Redo/saved
checkpoint, normal Save/reopen and continued editing. Geometry/input targets
must belong to the current native window/layout. Bound attempts and process
deadlines in advance, retain failures, and fix product behavior only after a
failure chain is established at its owning layer. Shared existing defects retain
the exp-first rule; new Gac integration belongs to its own owner.

## Keeping the ledger current

- Update this inventory and the affected topic's current-status paragraph when
  a batch changes a row. Keep dated failures, original scopes and raw receipts.
- Record both the product route **and** its default menu/toolbar/keyboard reach;
  configured-command reach alone is not default wx affordance parity.
- A shared helper, merged commit, persisted option, native control or successful
  build is not acceptance of the complete Gac workflow.
- Before closing a row, cite the exact implementation commit, actual scenarios,
  configuration/platform and remaining partitions. A source audit alone cannot
  mark a reported defect fixed or an untested environment accepted.
- Reconcile later exp deltas against these old gaps. Add a new missing consumer,
  accepted integration, explicit defer or host-specific disposition, rather than
  treating every commit as a new task or replacing the whole inventory again.
