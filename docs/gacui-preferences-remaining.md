# Remaining GacUI Preferences: runtime-first inventory

## Current action reconciliation (2026-10-26)

NumericSpinner is delivered at `fd8bace5c`, including live numeric input and
bounded acceptance; it is no longer a pending arrow/layout decision. The sole
next finite presentation consumer is
`Colour/Subtitle/Syntax/Underline/Drawing Endpoint`: the shared token classes and
stock underline are already sufficient, while Gac projection, scoped refresh and
Preferences pending wiring remain missing. syntax-off suppresses endpoint
underline. Recheck actual symbols on the merged tree, not old preview numbers.

See the [C evidence](investigations/gac-2026-10-26-baseline-9a7c4b4/C-pref04-consumers.md)
and [complete current plan/prompt](gacui-next-session-plan.md), including the
imported LUA-05 baseline gate and NumericSpinner raw/caret/draft invariants.
This is a plan, not a delivered endpoint consumer or a new GUI pass. Marker,
swatch, karaoke and advanced visual boundaries remain unchanged. No new disabled
control count or completion percentage was computed; the dated inventory below
retains its original source and acceptance scope.

## Earlier source reconciliation (2026-10-25)

The [migration ledger](gacui-migration-ledger.md#preferences-runtime-and-supported-targets)
owns the current feature classification. The [bounded calltip consumer](gacui-ass-calltips.md),
accepted by focused A4 and primary composition I2 with their retained source
bindings, retains 15 pages and 213 descriptors. The actual XML has **81
literal-disabled, snapshot-preview-bound controls: 80 option-backed previews
plus one Advanced notice**. General has 1, Audio 1, Visual Tools 15, Interface 25, Colors 26,
Lua/Automation 5, Advanced 1, Advanced Audio 4 and Advanced Video 3.

Those counts are not missing-feature counts or runtime enabled totals. Map the
actual `PreviewValues[n]` binding: stable `previewValueNNN` names no longer
correspond to descriptor indices. The initially disabled hotkey capture field
is enabled by Edit and is not another readonly option. Runtime gates and draft
dependencies still determine supported enabled states.

Remaining consumers are the updater, karaoke keyframe/syllable display,
unmatched editor assistance/markers and visual palettes, wx Skia-grid switches,
Lua Workspace/LuaLS and seven unregistered AVS/PortAudio/OSS backend fields.
Backup, Commands Bar, Hotkeys, the supported General/Audio/Video settings and
consumer-backed advanced providers are not wholesale unported pages. Ordinary
ASS call tips now have focused and primary-worktree composition acceptance,
including the existing Preferences off/on transaction, shared toolbar/history
workflow and same-profile save/restart. A1–A3 and I1 failures remain retained.
Current-line [inline spelling](gacui-inline-spelling.md) is also delivered;
it is not a missing consumer. The bounded [thesaurus consumer](gacui-inline-thesaurus.md)
and separately approved three-state shared API now have focused **A4 (four stages)**
and primary composition **I1 (five stages)** acceptance. Each completed three normal
process lifetimes on Windows x64 RelWithDebInfo at 120 DPI. I1 composes thesaurus,
real spelling, calltips, toolbar, draft/history and Save/Close in one profile and
document session, then continues editing after same-profile restart without
reseeding. This is source/patch/binary-bound acceptance, not a claim of a post-commit GUI
rerun. Shared tests pass 22/22; full C++ is
2,993 = 2,971 passed + 22 skipped, with no failures/errors. The exp-first
cancellation repair (`bd705c79d`) remains separately integrated and validated.
The first three thesaurus focused attempts failed in new scenario assumptions: A1 Apps
IO token mapping, A2 character input through an open protected menu, and A3
Ctrl+S through the same menu boundary. A3 completed the first two stages but
not save/rebind/restart. A4/I1 retain those failures and verify the corrected
natural input contracts rather than weakening the product's popup guards.
Save completion requires a new document revision and current source/text
projection; composition waits for actual menu closure before Undo, and all
three closes bind fresh Controls to the actual owned main HWND and normal exit.
The thesaurus budget is **focused 4/5 consumed and composition 1/2 consumed**;
thesaurus A5 and I2 remain unused, not extra passes or transferable retries.
Other platforms/DPI configurations, physical keyboard/IME/clipboard and direct
text/save mutation while the word popup remains open were not validated. In the
accepted natural routes, body/File interaction retires the menu before editing
or saving; this does not prove those later events caused retirement. Evidence
remains in the recorded working artifact locations; no archive completion is
claimed here. This does not change descriptor counts or close EDIT-13.
This count reconciliation is not a new full Preferences GUI test run.

## ASS block command Hotkeys (2026-10-25)

The existing catalog now includes localized `gacui/edit/block/left` and
`gacui/edit/block/right`, paired with the real Edit text-group menu items. They
have no new defaults. The bounded [block-move A4/I1 workflows](gacui-ass-block-movement.md)
verify actual Apply/Cancel/OK, the complete persisted map, body-only activation,
same-profile restart without reseeding and exact saved ASS/configuration.
This adds commands to the existing Hotkeys owner, not a page, descriptor, parallel
store or marker consumer. Its separate budget was focused 4/5 and composition
1/2; A1/A2/A3 failures remain retained. EDIT-12 closes only this sub-capability;
default Alt-arrow parity, EDIT-13/14 and the shelved marker decision are unchanged.

## Shelved marker consumer (2026-10-25)

The user explicitly shelved current-line character markers/error hints and
requested no upstream changes. The stock SDK geometry/presentation boundary is
recorded as [GAC-EDITOR-MARKER-001](gacui-sdk-known-issues.md#gac-editor-marker-001-current-line-character-markers-shelved).
The incomplete Preferences/View draft was preserved outside the live source
and withdrawn; marker/error/context-policy and marker-color previews therefore
remain readonly. No descriptor count, runtime acceptance or delivered
syntax/calltip/spelling/thesaurus status changed. A future batch must not
silently enable these controls or bypass the decision with build-local SDK
interface changes.

## Selection rule and historical baseline

This inventory is anchored at `6ee51ef3c`, after the Margin spin step and Grid
in-frame background closures. A candidate needs both an existing C++ consumer
reachable from GacUI and an observable Apply-to-runtime operation. A shared wx
consumer alone is not evidence that the GacUI operation exists. Controls remain
readonly when enabling them would promise an incomplete behavior.

The descriptor inventory contains 213 entries. A descriptor-mapped preview-control scan of the baseline XML
finds 120 controls with literal `Enabled="false"`: General 3, Audio 5, Video 6,
Visual Tools 15, Interface 33, Colors 39, Hotkeys 1, Automation 8, Advanced 1,
Advanced Audio 4 and Advanced Video 5. These are **static control counts**, not
120 independently unimplemented options: status/structural controls and notices
are included, while capability-dependent `Enabled-bind` controls are not counted.
The translation checkbox closure removes one literal-disabled control; it does
not imply that an entire page is complete.

## Selected: Translation Assistant whitespace navigation

`Tool/Translation Assistant/Skip Whitespace` already has a direct consumer in
`TranslationAssistantDialog::BadBlock` (`translation_assistant_dialog.cpp`).
Navigation consults the live option when deciding whether a PLAIN block containing
only whitespace is translatable. Subtitle → Translation Assistant is a real
GacUI menu command. The Preferences placeholder was introduced in `293d3617e`;
the modal assistant consumer was introduced in `c30d284b6`.

The native checkbox, shared option projection and Apply/OK/Restore path now reuse
that consumer without a second navigation implementation. See
[the focused closure](gacui-translation-preferences.md) for executable runtime
oracles, complete-owner preservation and bounded isolated-profile evidence.

## Reviewed groups and current implementation status

| Group | Existing evidence | Current boundary |
| --- | --- | --- |
| Editor area preferred height — now closed | Existing shared display-height option, native workspace tracks, Original row and Commands Bar height callback. | The XML spinner and current per-page draft now reach a live workspace option subscription. Requested/applied tracks are separate so window clamping does not lose the request; native splitters remain session-only. See [Editor area height](gacui-preferences-port.md#editor-area-preferred-height). |
| Video script resolution — now closed | Existing default-ASS creation plus shared video-property policy, request builders and resampler. | The real accepted-video workflow now binds to the initiating document and commits through the existing Gac document/history chain before enabling Auto, width/height and mismatch Preferences. Apply only changes options; see [Script Resolution closure](gacui-script-resolution-preferences.md). The missing-entry description was the inventory baseline, not the current state. |
| Video fast-jump step — now closed | Shared relative-frame helper plus the existing GacUI Seek/playback chain. | Native GacUI large-jump menu/dispatcher entries and the Preferences spinner now complete this chain. See [Fast jump closure](gacui-fast-jump-preferences.md); the missing-entry finding above describes the original inventory baseline, not the current implementation. |
| Grid palette and CPS — now closed | The original baseline had only Inframe. Native Gac row/header templates now consume all 13 shared palette keys; the new 65-pixel CPS column reuses shared C++ counting, formatting and warning/error colors. | The existing RGB swatches and Apply/OK/Cancel/Restore transaction now reach these consumers. Inframe remains alpha 64 with selected/comment suppression; palette changes refresh styles without changing the owner document/selection/draft. All seven accepted final3 E2E groups passed: 18 palette cases, complete GridFont/Frame/Display/Focus scenes, 13 generic groups and 31 real-entry assertions. Standalone Grid passed 20 groups, and the final C++ rerun passed 2843 tests with 23 skips and zero failures out of 2866; see [current Grid palette status](gacui-grid-color-preferences.md). |
| Ordinary ASS call tips; remaining Interface markers/styling/assistance | The stock Gac viewer now consumes shared `GetCalltip` through the existing `App/Call Tips` option and native Preferences checkbox. Historical wx/STC descriptor guards retain source provenance. | [Focused and primary calltip acceptance](gacui-ass-calltips.md) covers real parameter input, rendered highlight, pending timing, option/focus/row transitions, exact history and same-profile restart; I2 also accepts shared toolbar/history composition and ancestor-layout repositioning. A1–A3/I1 failures remain retained. Current-line [inline spelling](gacui-inline-spelling.md) is delivered within its A5/I2 scope. Bounded current-line [thesaurus](gacui-inline-thesaurus.md) passed its four-stage A4 and five-stage I1, each with three normal lifetimes; its A1/A2/A3 scenario failures remain retained, and commit identity is recorded in Git and the final delivery receipt. Thesaurus focused 4/5 and composition 1/2 are consumed; A5/I2 are unused. EDIT-13 remains Partial: markers, swatches and unmatched presentation controls are separate consumers, and the scoped Windows acceptance is not platform or physical-input parity. Margin spin, Grid font and already-projected options are not remaining candidates. |
| Visual Tools | The descriptor inventory contains a dedicated group including Skia tool settings. | Explicitly excluded by the requested scope and the current project policy. No new Visual Tools work or consumer audit is claimed. |

This is a directed runtime-readiness review, not a claim that every disabled
control or all possible keyboard mappings have been exhaustively exercised.
Remaining work should first add a coherent GacUI operation or consumer where one
is missing, then expose its Preferences control and validate the actual runtime
transition. Do not substitute config persistence for that acceptance criterion.

The subsequent [Fast jump closure](gacui-fast-jump-preferences.md) adds the formerly
missing GacUI operation before exposing its control. The baseline counts above
remain historical; Translation and Fast jump each remove one literal-disabled
Preferences control. The former missing Grid palette consumer is now implemented
with all seven accepted final3 E2E groups plus standalone native Grid and full
C++ reruns passed. The focused topic retains the failed first final3 entry
attempt and its bounded scroll-synchronization fix separately from acceptance.
STC settings and Visual Tools retain their documented boundaries.
The subsequent [Script Resolution closure](gacui-script-resolution-preferences.md)
adds the real video-open workflow and enables its four controls.

After Translation and Fast jump the count was 118. After Script Resolution it
was 114. At the Grid palette continuation checkpoint, converting the remaining
12 Grid readonly fields (Inframe was already editable) left the same scan at
**102 literal-disabled controls among 213 preview controls**, with none
of `previewValue144..156` literally disabled. These are static implementation
counts for that checkpoint, not the current count, runtime acceptance or an
option-completion percentage. No historical acceptance record is promoted to a
new pass by the current reconciliation above.
