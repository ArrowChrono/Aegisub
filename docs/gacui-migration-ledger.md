# GacUI migration ledger

## Scope and status

This is the **current feature inventory and planning index**, reconciled on
2026-10-25, including the [bounded calltip A4/I2 acceptance](gacui-ass-calltips.md)
and [current-line inline spelling A5/I2 acceptance](gacui-inline-spelling.md).
The retained Final follow-up is bound separately to product base `fa5f8d2d1`.
Earlier merge `f30af471a` joined the accepted daily integration (`b25f1eb6d`)
and Close/Exit work (`7e3d1384a`) on `exp-probe-gac`.
The original 2026-10-20 survey at `a69b80fc5` and its exp import counts are
historical audit context, not the current missing-feature list.

The separately authorized Final follow-up passed its bounded 13-stage, two-life
Windows x64 RelWithDebInfo / 120-DPI composition. The selected AegisubGac build
passed (183956 ms), and the full C++ suite passed 2954 of 2976 cases (22 skipped,
0 failed). Final1/2 remain failed historical attempts; the follow-up pass does
not rewrite them or broaden platform acceptance. Linked topic documents own the
exact scenario, source, configuration, failures and coverage limits.

The subsequent [core structural-editing batch](gacui-structural-editing.md),
based on `1ef4b9d43`, adds the real Join, Swap, whole-document row Select All
and Unicode-whitespace split consumers. Its own source, native workflow and
regression receipts are separate from the Final merged-tree result above.

The [daily-affordance integration](gacui-daily-integration.md) delivers UI-05,
UI-06, AUDIO-05 and the selected VIDEO-03/05 consumers. Its original combination
passed all seven stages and two normal lifetimes. Independently,
[Close/Exit](gacui-close-exit-lifecycle.md) passed six scenarios and six normal
exits. Both are now merged; neither is missing implementation. A2 exercised
their shared workflow, passing the daily, PCM and same-profile restart stages,
but its popup native HWND/client/DPI proof is invalid because the helper returned
the main-window HWND. Final1 stopped at 5.71 seconds before any stage because the
helper used an SDK-illegal Escape value; the PowerShell-only correction was
reviewed. Final2 stopped at 25.60 seconds before any stage: its Ctrl+Alt shortcut
was queued but not dispatched under the existing AltGr/native-input guard, which
was introduced by `dd245b37ac`. This was a fixture/input failure, not a B/C product
failure, and the product guard remains unchanged. A separately authorized
follow-up then passed all 13 ordered stages and both normal process lifetimes on
Windows x64 RelWithDebInfo / 120 DPI, using one profile and document without
reseeding. This closes ACCEPT-05 within that bounded configuration. Its evidence
is independent of A2's old invalid popup HWND/client/DPI proof; the follow-up does
not retroactively validate that proof or extend acceptance to other environments.
[Final run record](gacui-final-integration.md).

The original survey covers fixed wx menu/command families, current Gac registrations and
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

The current route uses stock GuiDocumentViewer with application-owned ASS
policies and document/history owners. The older 2026-10-20 design and feasibility
phases are historical rationale, not a requirement to re-prove the already
accepted ASS Phase 1 or to build a second editor engine.

Remaining EDIT-12/13/14, PREF-04/05 and LUA-03 partitions require their own
explicit scope. AutomationService is the primary GUI workflow route; dedicated
UIA, real IME and other platform acceptance are separate boundaries, not blanket
prerequisites reopened for every editor increment. See the [current input
acceptance](gacui-ass-input-acceptance.md) and [historical implementation](gacui-ass-editor-semantics.md).

## Workspace, commands and window behavior

| ID | Capability | Current state and remaining boundary | Source / focused record |
| --- | --- | --- | --- |
| UI-01 | Main panes, XML menus, toolbar/status mounts, splitters, minimum window, native focus | **Implemented; Acceptance** remains for complete paired proportions, focus order and supported DPI transitions. Four status fields exist; range-selection anchor is not wx's explicit pinned anchor. | [Workspace XML](../src/ui/gacui/resources/workspace.xml), [alignment](gacui-ui-alignment.md), [dialogue workspace](gacui-dialogue-workspace.md) |
| UI-02 | Display subtitles / audio+subtitles / video+subtitles / full | **Implemented** exact `app/display/{subs,audio_subs,video_subs,full}`. Gac's availability predicates differ from wx's loaded-media/detached restrictions; parity is not implied by registration. | `WorkspaceWindow::SetDisplayMode`, [media dispatcher](../src/ui/gacui/workspace_media_commands.cpp), [workspace owner](../src/ui/gacui/workspace_window.cpp) |
| UI-03 | Main toolbar, Commands Bar, shared help metadata and Hotkeys editor | **Implemented** runtime consumers and configuration transactions. Unsupported configured commands remain unavailable, not completed features. Actual runtime command guards still apply. | [Toolbar](gacui-main-toolbar.md), [Commands Bar](gacui-commands-bar.md), [Hotkeys](gacui-hotkeys-preferences.md) |
| UI-04 | Toolbar visibility and global timing hotkeys | `app/toggle/toolbar` uses the existing `App/Show Toolbar` option and the selected toolbar hotkey/menu workflow is **implemented, merged and standalone component-accepted**. `app/toggle/global_hotkeys` and Medusa consumers are implemented. | [Toolbar](gacui-main-toolbar.md#small-command-follow-on-verification), [media dispatcher](../src/ui/gacui/workspace_media_commands.cpp), [toolbar preferences](gacui-toolbar-preferences.md) |
| UI-05 | Main-window state restore | **Implemented and merged** `App/Maximized` restore and last non-minimized state persistence after confirmed close. The dedicated five-lifetime and integrated same-profile two-lifetime workflows passed in the recorded Windows configuration. Normal size/center remains fixed; position, size, splitters and grid widths are not persisted by this change. | [Main maximized contract](gacui-main-maximized.md), [Daily integration and retained failures](gacui-daily-integration.md) |
| UI-06 | Style / Actor / Effect selectors; Layer/margin controls | **Implemented and merged** Style and editable Actor/Effect document-value choices. Candidates use the whole document; selection stages a draft and existing metadata Enter/global coalescing owns commit/history. Focused tests and the complete integrated restart/continued-edit workflow passed within the recorded configuration. Visible numeric arrows remain a separate **Decision**. | [Actor/Effect selectors](gacui-actor-effect-selectors.md), [Daily integration](gacui-daily-integration.md), [margin preferences](gacui-margin-spin-preferences.md) |
| UI-07 | Default menu reachability | **Implemented, merged and covered by passing post-merge focused GUI suites.** Default Subtitle → Select Lines and Timing → Timing Post-Processor reuse their existing commands and owners. Reference tool adjacency is restored; no new default chord or Select Lines toolbar slot is implied. Existing Join, Swap, Select All and whitespace split mounts remain. | [Current integration and limits](gacui-four-task-integration.md), [UI-07 historical evidence](gacui-default-tool-menus.md), [workspace XML](../src/ui/gacui/resources/workspace.xml) |
| UI-08 | Language and update actions | Configured-language startup/gettext and `app/language` next-start selection UI are **implemented**; the standalone three-lifetime language-selection workflow passed. **Missing** `app/updates` checker/result operation. Startup updater preview cannot be enabled without its consumer. | [Localization](gacui-localization.md), [service preferences](gacui-service-preferences.md), [app commands](../src/command/app.cpp) |
| UI-09 | About, Log and global Help | About and Log **implemented**. Five global `help/{contents,changelog,video,website,bugs}` routes and default menu entries are **implemented, merged and covered by the passing post-merge media suite**. Existing URL semantics and command gates are reused. Recording-launcher coverage does not prove OS/browser navigation. Forums remains an orphan/template entry, not a proven wx command to port. Language and updates remain UI-08. | [Current integration and limits](gacui-four-task-integration.md), [UI-09 historical verification](gacui-media-commands.md#ui-09-global-help-commands), [shared URLs](../src/help_urls.cpp) |
| UI-10 | Multiple document windows / New Window | **Missing / ownership Decision** for unconditional wx `app/new_window`. Gac entry owns one local document/window; ordinary New replaces that document rather than opening an independent project. Define document/window/profile, script/media and application-quit lifetimes before adding the entry. This is not a macOS-only command. | [wx application commands](../src/command/app.cpp), [Gac entry](../src/ui/gacui/main.cpp) |

## Editing, grid and selection

### Current shared-editor and ASS acceptance

The stock GuiDocumentViewer integration and its corrected-fixture combination
are recorded in [shared integration](gacui-shared-editor-integration.md).
The dated initial failures, offline checkpoints and later passes remain there;
they are not competing current statuses.

The subsequent ASS gesture increment has actual [Phase 1 GUI acceptance](gacui-ass-input-acceptance.md):
smart boundaries, pairs/global history/drafts, editing-unit double-click, and
rebind/retirement. [Theme Restore GUI acceptance](gacui-editor-theme-gui-acceptance.md)
is also complete. Historical CompileOnly/NotRun paragraphs in the implementation
records describe their original checkpoints, not work still awaiting development.
The [STC gap plan](gacui-ass-editor-gap-plan.md) is a historical audit with a
current-status signpost, not an instruction to repeat Phase 1. Remaining
assistance/parity partitions are named in EDIT-12/13/14 below.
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
| EDIT-12 | ASS-aware body input | **Phase 1 implemented, GUI-accepted and merged; broader STC parity remains Partial.** Smart Home/End, context-sensitive pairing/skip/empty-pair Backspace and ASS tag/parameter/escape double-click selection passed the four actual Phase 1 scenarios. Single-paragraph normalization, soft wrap and Shift+Enter source escape remain present. Do not schedule Phase 1 from the old CompileOnly/NotRun checkpoint. Alt block movement and other assistance are separate scopes. | [Phase 1 GUI acceptance](gacui-ass-input-acceptance.md), [historical implementation](gacui-ass-editor-semantics.md), [shared primitives](../src/subtitle_edit_ops.h) |
| EDIT-13 | Call tips, inline spelling/thesaurus and marker/error assistance | **Partial.** Ordinary ASS parameter call tips/current-parameter emphasis reuse the shared provider and existing Preferences owner; A4 passed the six-stage focused workflow and I2 passed the seven-stage primary toolbar/history/save/restart composition, each with two normal lifetimes on Windows x64 RelWithDebInfo / 120 DPI. A1–A3/I1 failures remain retained. Runtime syntax foreground, dark editor defaults, saved RGB preservation and dedicated Restore Editor Theme Colors are delivered with their recorded acceptance. Current-line ordinary ASS inline spelling is now implemented: real word-position/caret suggestions, single replacement and stock underline passed spelling A5 (three focused stages) and spelling I2 (four composition stages), each with three normal lifetimes on Windows x64 RelWithDebInfo / 120 DPI. Spelling A1-A4/I1 failures remain retained. Thesaurus remains a missing consumer: the authorized exp-first cancellation repair (`bd705c79d`) is integrated into Gac with separate affected-target builds and direct/full C++ validation; explicit readiness-contract approval is still required, with GUI 0/4. Markers and unmatched presentation controls remain missing consumers; the standalone Spell Checker remains present. | [Calltip contract and acceptance](gacui-ass-calltips.md), [Inline spelling contract and acceptance](gacui-inline-spelling.md), [Thesaurus prerequisites and shared repair](gacui-inline-thesaurus.md), [Theme GUI acceptance](gacui-editor-theme-gui-acceptance.md), [ASS adapter](gacui-ass-style-projection.md), [remaining preferences](gacui-preferences-remaining.md) |
| EDIT-14 | Alleged autocomplete and ASS text-drag parity | **Unconfirmed / Decision**: no ordinary wx autocomplete implementation was established by this audit; generic old “completion” wording is not enough. ASS text-drag helpers exist, but equivalence of native Gac text dragging needs a focused audit before a definite gap claim. | [wx styled editor](../src/subs_edit_ctrl_stc.cpp), [shared preview helpers](../src/subtitle_edit_ops.h) |
| EDIT-15 | Direct adjoin/continuous timing and combined lead command | **Implemented** time/continuous/{start,end} via shared AdjoinSelection, plus exact sequential time/lead/both through the existing lead adapter. Source-neighbor selection, hidden rows, drafts, Undo/Redo and same-profile Save/restart have combined native acceptance. This is not full karaoke timing-unit behavior. | [Direct timing](gacui-direct-timing.md), [combined native workflow](gacui-recombine-timing-workflow.md) |

## Subtitle files and document lifecycle

| ID | Capability | Current state and remaining boundary | Source / focused record |
| --- | --- | --- | --- |
| FILE-01 | New, ordinary ASS/SSA/SRT Open, Save/Save As, close guards | **Implemented and merged.** Exact `subtitle/close` and `app/exit` routes share the guarded window-close owner and live enabled check. The independent six-scenario Close/Exit workflow passed with six normal exits; its code is included in `f30af471a`. These commands currently close the single workspace; multi-window/application lifetime remains UI-10. The bounded daily+Close/Exit merged-tree workflow passed under ACCEPT-05. | [Close/Exit acceptance](gacui-close-exit-lifecycle.md), [Document operations](gacui-document-operations.md), [entry persistence](gacui-entry-persistence.md) |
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
| TOOL-03 | Select Lines | Dialog, matcher, modeless lifecycle and configurable `tool/line/select` **implemented**. The default menu affordance is merged and covered by the fresh post-merge workspace/media suites; older candidate failures and coverage limits remain recorded. | [Select Lines](gacui-select-lines-port.md), [Current integration](gacui-four-task-integration.md) |
| TOOL-04 | Translation/Styling assistants, Spell Checker | **Implemented** focused consumers and topic-specific acceptance. Inline body assistance and full ordinary-editor syntax behavior remain separate. | [Translation](gacui-translation-preferences.md), [dialogue workspace](gacui-dialogue-workspace.md), [tool routes](gacui-main-toolbar.md) |
| TOOL-05 | Resample, Shift Times and Timing Post-Processor | **Implemented** preparation/publication adapters and actual dialogs. The processor still has a Gac-specific algorithm adapter, not a fully shared core algorithm. Its default-menu gap is merged and covered by the fresh post-merge workspace/media suites; the real toolbar is not missing. Direct continuous-timing commands remain EDIT-15. These separate suite processes do not prove a cross-suite shared-session tool/media workflow. | [Resample](gacui-resample-port.md), [Shift Times](gacui-shift-times-port.md), [processor](gacui-timing-processor-port.md), [Current integration](gacui-four-task-integration.md) |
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
| AUDIO-04 | Shift+wheel vertical amplitude gesture | **Implemented with focused Legacy/Skia acceptance in the isolated batch.** Shift-vertical wheel uses the existing amplitude slider owner, bounded option and volume-link mapping, with partial-step accumulation and independent horizontal-zoom remainder. Native input, linked/unlinked gain, draft/source/request preservation and actual redraw/presentation checks passed the bounded Windows x64 RelWithDebInfo workflow. Existing horizontal behavior is retained; physical hardware and broader environment acceptance are not implied. | [Contract and batch evidence](gacui-waveform.md#shift-wheel-amplitude-audio-04), exp `af38c9467` |
| AUDIO-05 | Save selected subtitle range as audio clip | **Implemented and merged** `audio/save/clip`, using selected applied min Start/max End and the shared WAV writer on the owned audio worker. Dedicated lifecycle/error scenarios and the complete integrated exact PCM export, Save, restart and continued-edit workflow passed. | [Audio clip contract](gacui-audio-clip.md), [Daily integration](gacui-daily-integration.md) |
| AUDIO-06 | Interactive audio karaoke/segmentation/syllable UI | **Deferred**, explicit disabled placeholder; karaoke-mode keyframe/color fields have no matching consumer. | [Workspace XML](../src/ui/gacui/resources/workspace.xml), [workflow scope](gacui-workflow-acceptance.md) |
| VIDEO-01 | Coordinated play/line/stop, audio-clock and drawn-frame gates, seek/step/Jump To/fast jump | **Implemented**, with focused deterministic/real-media evidence. The two retained original user reports remain separate unresolved acceptance obligations below. | [Playback](gacui-playback.md), [seek gates](gacui-media-seek.md), [fast jump](gacui-fast-jump-preferences.md) |
| VIDEO-02 | Waveform middle seek during playback | **Partial semantic parity**: middle seeking works, but active Gac Seek restarts Begin/Stop audio/draw gates. wx continuous-audio repairs do not automatically change this controller. The source-level semantic comparison adds no new reproduced runtime defect. | [Playback contract](gacui-playback.md), [middle-seek semantic diagnosis](gacui-middle-seek-semantics.md), [controller](../src/ui/gacui/playback_controller.cpp) |
| VIDEO-03 | Keyframe/boundary navigation and seek focus | **Implemented and merged** four shared keyframe/boundary navigation commands and bidirectional `video/focus_seek`. Focus restoration guards control lifetime, host and visibility; focused media suite passed. The integrated focus/draw stage and complete daily restart/continued-edit workflow passed in the recorded configuration. | [Navigation history](gacui-video-navigation.md), [Seek focus](gacui-video-focus.md), [Daily integration](gacui-daily-integration.md) |
| VIDEO-04 | Seek to selected subtitle and cycle subtitle provider | **Implemented, merged and covered by the passing post-merge media suite.** `video/opt/autoscroll` and `video/subtitles_provider/cycle` reuse shared option/VideoSession ownership and exact-case ordered cycling. Do not schedule their development again. Their increment added no default menu/chord; independently delivered seek focus belongs to VIDEO-03. The merged-tree full unit suite and original failures retain their recorded versions and scopes. | [Integration and limits](gacui-four-task-integration.md), [historical guard follow-up](gacui-media-commands.md#video-04-independently-authorized-guard-follow-up), [provider rule](../src/provider_catalog.h) |
| VIDEO-05 | Secondary-subtitle strip and current-time keyframe highlight | **Partial** family: ordinary-text secondary workflows retain their existing acceptance; bitmap/VobSub/embedded selection, watchers and current-script-follow parity remain outside FILE-06. Current-time keyframe foreground is **Implemented and merged**, driven by displayed frames/effective maps and preserving frame-input drafts; it uses the Gac palette rather than full wx color-option parity. | [Secondary contract](gacui-project-input.md), [Keyframe time hint](gacui-video-time-keyframe.md), [Daily integration](gacui-daily-integration.md) |
| VIDEO-06 | Dock/detach, sizing/zoom/custom/DPI, aspect ratio, overscan and content pan/reset | **Implemented** with scoped geometry/input acceptance. The exact wx `video/aspect/{default,full,wide,cinematic,custom}` aliases are now routed through existing commands and **standalone component-accepted**; broader DPI/monitor and geometry scope remains bounded by the linked topics. | [Aspect](gacui-video-aspect.md), [small-command verification](gacui-main-toolbar.md#small-command-follow-on-verification), [detached sizing](gacui-detached-video-sizing.md), [pan](gacui-video-pan.md), [dispatcher](../src/ui/gacui/workspace_media_commands.cpp) |
| VIDEO-07 | Display/raw screenshots, image clipboard, coordinates, color pickup, raw magnifier | **Implemented** distinct source-vs-presented capture contracts. Native clipboard/device/environment acceptance is not supplied by service injection. | [Readback](gacui-capture-readback.md), [pan/capture](gacui-video-pan.md) |
| VIS-01 | Supported None/Drag/rectangular Clip UI and position↔move subtool | **Implemented** direct UI with preview/commit/history/lifetime evidence. `video/tool/drag` and `video/tool/clip` now dispatch through the existing owner and are **standalone component-accepted**. `video/tool/cross` remains unresolved; None is not proven full wx crosshair parity, and advanced visual tools remain deferred under VIS-02. | [Supported tools](gacui-visual-tools.md), [small-command verification](gacui-main-toolbar.md#small-command-follow-on-verification), [tool enum/controller](../src/ui/gacui/video_visual_tools.h) |
| VIS-02 | Advanced rotation/scale/vector clip/measure/perspective/tracking/text-label tools; Static Shear, Geometry Linking, Best Fit | **Deferred** by current visual-tools policy. Shared solver/controller imports do not add a Gac tool or UI. Supported Drag/rectangular Clip are not themselves withdrawn. | [Scope](gacui-visual-tools.md), [geometry linking](visual-tools-geometry-linking.md), [recent increments](#recent-exp-increments) |
| PRESENT-01 | Parent-composited OpenGL/libplacebo, actual drawn identity and optional Skia audio | **Implemented**, Windows/configuration scoped. No CPU/WARP recovery fallback is promised. wx's new OpenGL/DXGI swap-chain mitigation is **Host-specific**, not a second Gac presentation path to port. | [Single-parent composition](gacui-composited-video.md), [renderer](gacui-video-renderer-preferences.md), [wx DXGI](opengl-presentation.md) |

## Preferences, runtime and supported targets

The source contains **15 pages / 213 descriptors**. After the bounded calltip
consumer there are **81 literal-disabled snapshot-preview-bound controls:
80 option-backed previews plus one notice**; Interface changes from 26 to 25.
These are not 81 missing features or runtime enabled counts.
Map actual `PreviewValues[n]` bindings, not stable control-name suffixes; a
Hotkeys field disabled until Edit is staging state, not another missing option.

| ID | Capability / remaining preview family | Current state and dependency | Source / focused record |
| --- | --- | --- | --- |
| PREF-01 | Native Preferences, typed page drafts, Apply/OK/Cancel/Restore, Hotkeys transaction | **Implemented**, with focused runtime/profile evidence. Options and hotkey files are separate persistence boundaries, not an all-files atomic transaction. | [Preferences contract](gacui-preferences-port.md), [options projection](../src/ui/gacui/preferences_options.cpp) |
| PREF-02 | General, Backup/recovery/external changes, editor height/font/dictionary/counter, grid font/palette/CPS, toolbar/bar/hotkeys, format default catalogs | **Implemented supported subsets**, not wholesale missing pages. Default catalogs do not enable unsupported ordinary Open formats; dictionary changes affect new checker sessions. | [Remaining inventory](gacui-preferences-remaining.md), [default styles](gacui-default-styles-workflow.md), [grid colors](gacui-grid-color-preferences.md) |
| PREF-03 | Audio/Video behavior, advanced provider/player/cache/renderer/SceneChange controls | **Implemented where compiled/registered**. Subtitle-provider selection is live; compositing backend is construction/restart-time. Requests/fallback/stored values are not proof of actual activation. | [Advanced media](gacui-advanced-media-preferences.md), [platform gates](gacui-platform-backend-preferences.md) |
| PREF-04 | Interface and Colors presentation consumers | **Partial / remaining consumer decisions.** Ordinary ASS call tips use the existing Interface checkbox and have focused A4 plus primary I2 composition acceptance, including option/focus and toolbar-layout transitions. ASS syntax foreground, dark editor defaults and dedicated Restore Editor Theme Colors retain their accepted scopes. Individual presentation controls, swatches/markers, wx-specific grid switches, audio syllable color and other unmatched consumers remain separate; do not treat the entire syntax/theme family as missing. | [Calltip acceptance](gacui-ass-calltips.md), [Theme GUI acceptance](gacui-editor-theme-gui-acceptance.md), [preview XML](../src/ui/gacui/resources/preferences.xml), [remaining inventory](gacui-preferences-remaining.md) |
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
| ACCEPT-05 | Daily + Close/Exit merged-tree composition | **Bounded acceptance passed** on Windows x64 RelWithDebInfo / 120 DPI: the separately authorized follow-up completed 13 exact ordered stages and two normal process lifetimes (exit 0), with the same profile/document and no reseed. Final1/2 remain failed pre-stage attempts; the Ctrl+Alt fixture failure did not indicate a B/C product regression and the AltGr/native guard remains unchanged. A2's old popup HWND/client/DPI proof remains invalid because its helper returned the main HWND; the follow-up acceptance is independent and does not retroactively validate it. Independent native-popup review cross-checked actual HWND/owner/client identities and fresh Controls-to-input receipts; no other-platform or exhaustive DPI claim is made. [A2 record](gacui-daily-integration.md#post-merge-composition-a2), [Final follow-up](gacui-final-integration.md), [Close/Exit evidence](gacui-close-exit-lifecycle.md). |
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
| `af38c9467` | Shift+wheel vertical audio zoom | **Implemented**, AUDIO-04, with retained bounded Legacy/Skia acceptance; [gesture and evidence](gacui-waveform.md#shift-wheel-amplitude-audio-04). Not a development backlog item. |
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
| Thesaurus load followed by disabled or missing language | **Reproduced and repaired exp-first, then integrated and separately validated in Gac.** Introduced by `dbf5af1d4914`; `bd705c79d` moves cancellation before early returns. Original red run: 13 tests, 11 passed and the Disable/missing-language cases failed. | Final exp validation: focused 13/13; full C++ 2,841 = 2,839 passed + 2 skipped, 0 failures/errors. Gac validation: focused 13/13; full C++ 2,984 = 2,962 passed + 22 skipped, 0 failures/errors; AegisubGac and wx builds passed. No GUI runtime acceptance. The original red evidence and source-only preflight remain retained. Public readiness-contract approval and the missing Gac consumer remain separate gates; GUI 0/4. [Preflight, repair and attribution](gacui-inline-thesaurus.md). |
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
| Selected candidate, paused at prerequisite | EDIT-13 current-line ordinary ASS inline thesaurus | [Preflight and authorized repair](gacui-inline-thesaurus.md) separate the shared language-invalidation fix from the absent loading/readiness contract. The exp repair is integrated and validated in Gac; the minimal API still needs approval. Do not start the Gac consumer or switch to another feature to bypass that gate. |
| Candidate work | Select one source-confirmed remaining user-facing gap; ordinary ASS call tips and bounded current-line inline spelling already have focused and primary composition acceptance | Recheck its current owner and agree a bounded user workflow before selecting a new batch. Do not reimplement the accepted calltip or bounded inline spelling consumers, or treat their retained failed attempts as unrun gates. This is a candidate, not authorization or a fixed next-batch scope. Preserve unrelated Partial, Decision and Deferred boundaries; do not repeat delivered B/C work. |
| Closed implementation / recorded acceptance | UI-05/06, AUDIO-04/05, VIDEO-03/04 and current-time keyframe hint; FILE-01 Close/Exit; ASS Phase 1; dedicated Theme Restore | These capabilities exist and are merged. Their focused/original combination results retain their scope. No repeated implementation or blanket NotRun phase belongs in the next batch. |
| Closed selected input/editing scope | FILE-02 through FILE-06, GRID-03, EDIT-08 and EDIT-10 within their recorded contracts | Charset/Matroska/tools viewer helpers and detached-secondary/lifecycle evidence are already recorded, not outstanding blanket migration tasks. Multi-document ownership, bitmap parity and recursive directories remain separate capabilities. |
| Later implementation candidates | UI-08 updater/checker and source-confirmed remaining EDIT-13 consumers | Choose one demonstrated user-workflow gap and recheck current code before implementation. Numeric arrows and broader visual/Lua work retain their independent decisions and scope. Do not re-add AUDIO-04 or VIDEO-04. |
| Separate decisions | LUA-03/04 and remaining tool workflows | TOOL-02 and TOOL-09 are delivered. Workspace/Plugin Bridge need independent source-document/process/lifetime designs, not an extension of the macro button. |
| Parallel/release gates | ACCEPT-01 through ACCEPT-04, RELEASE-01/02/03 and supported-platform decisions | Preserve their distinct environments and report scopes. Accessibility, packaging and equivalent-workflow evidence precede default-host switch/wx retirement. |
| Not active by this ledger | Deferred visual/karaoke/ZIP/ASSDraw work, cross-process column widths and dedicated Save As/1175 investigation | Preserve their exclusions and historical evidence; do not promote them to the next batch without a new concrete requirement. |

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
