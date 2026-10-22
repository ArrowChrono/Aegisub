# Video canvas demand and allocation

**Status: accepted in the bounded Windows repair/entry combination.** The
Gac-owned canvas fix and its strict media regression passed. The first post-repair
round retained one media-menu inventory failure; the separately authorized,
test-only owner correction passed its single followup. All original failures
remain failed and retained. This is not a proof of the native-5 trigger or
universal nonrecurrence.

## Failure and ownership

The fifth explicit Matroska media CTest failed after complete subtitle adoption.
Its 221 retained samples alternate a 324x210 and 304x230 display, with a 304x210
ancestor intersection. Frame draw, subtitle readiness and upload/draw revision
identity were already satisfied. Controls independently confirms the cached
ancestor mismatch. The original failure remains failed; see the retained entry failure artifacts.

The old Gac integration made a viewport's cached-bounds event publish
`max(requested source extent, current viewport)` as the display minimum. The
stock scroll container then queried its allocated content as scrolling demand.
Thus scrollbar-dependent allocation became an input to the next demand/layout
transaction. That source-level ownership cycle dates to
`27e545f684ef01f6939e03fe2c817388faf6c234`,
`gacui: Size docked video with scrolling and fit detached frames`.

This identifies the source cycle and its introducing change, **not a complete
dynamic explanation of native-5's trigger**. The two bounded partial diagnostic
sessions did not reproduce its alternating geometry. Session 1 collected twelve
stable samples, then reached its 170-second worker deadline waiting for debugger
release. Session 2 completed its partial workflow in 69.619 seconds; the selected
CDB function breakpoint did not hit, the collector was forcibly ended after its
45-second collection wait, and retained samples before/after it were stable.
Neither is a successful acceptance run or proof of nonrecurrence.

The exp checkout uses its wx video display and does not contain this Gac adapter;
the candidate change is not in exp's ancestry. No shared decoder, renderer or
document defect was established. Therefore this repair stays in the Gac owner,
without copying a Gac-only feature into exp or changing vendor scrollbar policy.

## Implementation boundary

The application-owned `VideoScrollContainer` separates two quantities:

- `QueryFullSize` reports the requested source/zoom/DPI extent only.
- `UpdateView` allocates a black canvas at least as large as that extent and the
  actual viewport, then applies the stock negative scroll offset.

Canvas allocation no longer changes the next reported scrolling demand. The
existing one-DIP edge guard is applied once, at the docked source extent. It is
not added to viewport allocation. The old viewport-to-minimum listener is gone.

The surrounding pane remains XML. Its empty mount owns one complete scrolling
canvas subtree. GacUI's `SafeDeleteControl` is the temporary RAII deleter until
checked attachment; thereafter the control tree owns destruction. The canvas is
constructed by that subtree, so no generated control is detached or reparented.
`VideoWindow` and panel pointers borrow from the window-owned tree.

Detached mode retains zero source demand, full-axis extension and fit rendering.
Reattachment retains the saved docked requested zoom. Media/document/adoption,
undo, MRU, runner and rendering identity contracts are unchanged by this patch.

Unconditionally enabling full-axis extension was rejected because aligned axes
discard real scroll offsets/overflow. Inferring per-axis extension from the
already scrollbar-reduced viewport was rejected as history-dependent. The stock
framework's conservative dual-scrollbar threshold at near-fit sizes is a
separately identified static risk, not repaired or certified by this change.

## Pre-acceptance verification and limits

The following records the state before the authorized round. Its not-run and
allowance-pending statements are historical; the final outcome is below.

The regression stage was written before the implementation. No new unit test or
test-only product seam was added. Existing strict native assertions, scenarios
and deadlines remain intact.

| Requirement | Evidence / execution status |
| --- | --- |
| Natural demand remains source-derived while black canvas fills actual resized view | `MediaVideoCanvasKeepsNaturalDemandAcrossViewportResize`, added to `gacui-media-commands-smoke`; not run on the repair |
| Actual view changes and returns to its first allocation, with ancestor containment and host/source/subtitle owner preserved | Same named stage drives the existing viewport-size owner and asserts distinct/restored actual extents; not run |
| Real oversized source edges remain reachable; detached fit and saved zoom survive reattachment | Existing `MediaVideoSizingKeepsDockedZoomScrollsEdgesAndFitsDetached`; not rerun on the repair |
| Subtitle adoption retains drawn media with settled geometry | `EntryMatroskaMediaOrdinaryTrackChoiceAdoptsCompleteSourceAndRetainsVideo` in `gacui_entry_matroska_media_http_smoke`; pre-fix failure retained, repair not run |

Independent review caught a constructor ownership gap and a test which changed
only main-window size without proving video viewport resize. Both were corrected
before execution: the final construction has no existing-control transfer, and
the regression pins actual changed/restored view extents. This is static review,
not executed red/green evidence.

Diagnostic scripts, original failure records, collector logs, build logs and the
preserved native-5 EXE/matching PDB live under
`build-gacui/artifacts/video-layout-diagnosis/`. The first sandboxed build stalled
and was stopped by exact process identity. A later build was stopped at a review
checkpoint before changing its frozen sources. Their logs remain retained.
The first non-trial build also failed at the unchanged Preferences resource
compiler's 300-second limit. Its original build log retains the failure and
reported compiler output. The resource tool reused staging stdout/stderr on the
single serial retry; those staging files were not separately archived and must
not be described as preserved raw originals. No missing bytes were reconstructed.
The retry keeps the same source and deadline; it does not establish a compiler
repair or root cause if it succeeds.
Generic `System.Xml` parsing rejected the existing Gac `ez` prefix; it is not an
authoritative resource check. Only the actual Gac resource compiler/build can
validate this resource language.

Build-only checks have passed for the trial `AegisubGac`,
`gacui-media-commands-smoke` and `gacui-workspace-smoke` targets. Changed C++
translation units pass clang-tidy with zero new modernize/performance diagnostics
on the changed source/header ranges; existing warnings remain, and analyzer
checks remain disabled as in the original batch. The first static/build pass
caught unqualified `Error` macro expansion in the new invariant guards; the
correction uses explicit `vl::Error`. Failed logs are retained.

The single serial non-trial rebuild passed with the original resource deadline. Its earlier parallel timeout remains a failed build, not a repaired compiler claim. No test has run on the repair.
Historical green results belong to the old binary and do not validate the
changed layout owner. Further acceptance needs a new bounded allowance.

The final supervisor audit also corrected the new PASS marker ordering to match
the C++ stage order. Exact-once/in-order validation remains strict; the wrapper
passes AST parsing. No original assertion or deadline was relaxed.

## Authorized post-repair round

All seven allowances were spent once, with no retry. The source freeze and three
key trial binaries matched before and after execution. The six-CTest command
returned 8, not success. Full C++ returned 0: 2966 reported, 2944 completed,
22 skipped, zero failures. Original deadlines and assertions were unchanged.

| Requirement | Evidence |
| --- | --- |
| Source demand, actual viewport change/return, full canvas and ancestor containment | `MediaVideoCanvasKeepsNaturalDemandAcrossViewportResize` passed inside the failed media suite; actual views were 341x336, 461x336, 341x336 with constant 53x27 source minimum |
| Real overflow scrolling, detached fit and saved docked zoom | `MediaVideoSizingKeepsDockedZoomScrollsEdgesAndFitsDetached` passed inside the same failed suite |
| Original adoption workflow with video retained and strict geometry | `gacui_entry_matroska_media_http_smoke` passed in 31.6854s: all eight named scenarios, three normal exits |
| Workspace and entry compatibility | `gacui_workspace_smoke` 32.9773s, `gacui_entry_startup_http_smoke` 36.3787s, `gacui_entry_sole_media_http_smoke` 32.9593s and `gacui_entry_matroska_http_smoke` 38.9725s passed |
| Complete media suite | `gacui_media_commands_smoke` failed in 23.5108s at `XML editor disabled inventory or layout artifact is incomplete`; no retry |

The final inventory still expected only `File/Attachments...`. The actual TSV
also contains disabled `Edit/Undo Text Edit`, `Edit/Redo Text Edit` and
`Edit/Select All Text`. Commit `7052bef9cba1fe0f8915ad6496c9bc445939794a`
introduced these focus-routed buttons. `GetEditorMounts().text_command_buttons`
feeds their dedicated bindings; the older media inventory only recognizes
`editor_items` and `media_items`, so it misclassifies them as unimplemented.
This is a confirmed test inventory integration gap, not evidence of a video
layout regression. No source/test correction or extra execution followed it.

The new stage has no paired pre-fix execution: its sensitivity to the source
cycle remains a static prediction. The repaired adoption workflow passed this
specified run, but that does not prove the full native-5 triggering chain or
nonrecurrence in all configurations. All five original native failures and both
partial diagnostic sessions retain their original status.

Raw CTest XML/log, full-C++ XML/process receipt, validated native report inventory
and the failure attribution live in
`build-gacui/artifacts/video-layout-diagnosis/post-repair-round1/`.
The failed media directory is
`build-gacui-preferences-validation/artifacts/gacui-media-commands-2c30d773f0d54358baf1bef44b2b2180/`.
No acceptance allowance remains for these targets; full-combination acceptance
and atomic submission are blocked pending an explicitly bounded followup.
## Final focused followup and acceptance

The user separately authorized one test-only inventory correction and at most
one additional `gacui_media_commands_smoke`, with no other test rerun. The test
now obtains the three buttons from `GetEditorMounts().text_command_buttons`,
checks their owning Edit popup, registered command, exact-once inventory and live
guard, and records their actual command names. Disabled native clicks still must
leave document content, history and state unchanged; the unimplemented inventory
still requires exactly `File/Attachments...`. No caption whitelist, skipped
scenario, swallowed failure or changed deadline was introduced.

The target rebuilt and clang-tidy exited zero, with no new modernize/performance
diagnostics on changed ranges. The single CTest passed in 32.0042 seconds:
25 named PASS stages, final `STATUS passed`, supervisor worker exit 0 and no
timeout. This includes `EditorMenusUseXmlLeavesAndNativeSharedDocumentCommands`,
`MediaVideoCanvasKeepsNaturalDemandAcrossViewportResize` and
`MediaVideoSizingKeepsDockedZoomScrollsEdgesAndFitsDetached`.
The TSV records `edit/text/undo`, `edit/text/redo` and `edit/text/select/all`
exactly once under Edit, each with its actual disabled state in this scenario.

The completed combination is the five passed CTests and full C++ from the
original post-repair round plus this authorized media-only followup. App and
workspace binary anchors stayed unchanged; only the test executable was rebuilt.
The initial six-CTest command remains exit 8, and its media failure is not
rewritten. `media-followup.xml`, `media-followup-receipt.json`, source patch,
binary anchor, build and tidy logs are retained beside `round-receipt.json`.
The accepted scope is the specified Windows RelWithDebInfo trial/OpenGL workflow;
non-trial is build-only, and other platforms, DPI configurations and a paired
pre-fix execution of the new regression remain unverified.
