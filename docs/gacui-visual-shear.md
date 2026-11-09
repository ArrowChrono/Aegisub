# Static Shear migration

## Shared admission policy

The first Shear batch follows Cross at Gac `14b89af85` and exp `2beafa615`.
It extracts wx's existing static-shear classifier into
`visual_tool_shear_policy`. wx now calls the shared dialogue overload.
The parsed-block overload permits a future Gac consumer to reuse an existing
parse; the caller owns those blocks throughout the synchronous call.

This first batch was a behavior-preserving prerequisite and did not expose a
Gac Shear mode, handle, Nudge or Reset command. Draw, handle placement, input, history,
font settings and writeback remain unchanged in wx. This batch does not alter
the live rendering path or add a second parse to wx's selection validation.

The policy preserves the existing raw ASS scanner behavior:

- Missing shear and independent initial `fax`/`fay` are accepted. Initial-block
  reset before shear is accepted; reset after shear and repeated axes are not.
- “Initial” refers to the actual parsed block at index zero, including preceding
  text/comment/empty blocks. Shear or reset in a later override block is rejected.
- Animated shear is rejected. Unrelated transformations are accepted through
  depth 32; depth 33 is rejected even without shear.
- The existing scanner uses case-sensitive raw prefixes. Uppercase tags remain
  unrecognized, and whitespace immediately after the slash of a recognized
  lowercase shear fails the raw-prefix guard.
- Number conversion retains ASS prefix parsing. Invalid or double-overflow
  subjects read as zero; a finite double that overflows float is rejected.
- The classifier never changes subtitle text, metadata or borrowed blocks.

Tests were written before the shared implementation. Both public overloads are
checked against explicit decisions, including complex text and drawing inputs,
without using one overload as the other's expected result.

## Admission extraction validation

Validation on 2026-11-09 used the existing Windows x64 RelWithDebInfo builds.
Gac full C++ results were 2,949 executed, 2,937 passed, 12 skipped, zero failed.
exp full results were 2,951 executed, 2,949 passed, two skipped, zero failed.
All nine new policy tests passed in both builds. Changed C++ files parsed
successfully in clang-tidy with no new modernize/performance warnings.

The unchanged `shear-static-uia.cs` scenario ran once against the frozen old wx
binary and once against the extracted-policy binary. Both completed all 39
behavior cases and four configuration checks, with driver exit zero. The two
scenario runs each used six bounded host lifecycles and no retries.

| Requirement | Evidence |
|---|---|
| Initial-block and repeated/reset rules | `visual_tool_shear_policy.requires_initial_parsed_block_not_first_override`, `visual_tool_shear_policy.rejects_duplicate_axes_and_reset_after_shear` |
| Raw spelling, numeric conversion and nesting boundaries | `visual_tool_shear_policy.preserves_raw_spelling_and_parenthesis_grammar`, `visual_tool_shear_policy.uses_ass_numeric_prefix_and_float_range`, `visual_tool_shear_policy.caps_nested_transform_depth_even_without_shear` |
| Animated shear and immutable caller data | `visual_tool_shear_policy.rejects_animated_shear_with_libass_parenthesis_boundaries`, `visual_tool_shear_policy.leaves_dialogue_and_borrowed_blocks_unchanged` |
| Existing text/drawing drag and Nudge behavior | `static-text-drag-x`, `static-text-drag-y`, `static-drawing-drag-x`, `static-drawing-drag-y`, `static-text-arrow-right`, `static-text-alt-arrow-right` |
| Reset/history boundary and rejected animated edits | `static-text-reset-nudge-undo-boundary`, `reject-animated-fax-drag-x`, `reject-animated-fay-reset-y` |

The preserved classifier bodies were also compared structurally with their
pre-extraction versions: the recursive function is identical, and the static
body differs only by moving `ParseTags` into the dialogue forwarding overload.
The raw source comparison and exact test reports are under
`artifacts/visual-shear-port/`. exp's paired exports, screenshots, case IDs and
runtime identities are under `build-dir/artifacts/visual-shear-port/`.

The GUI driver used background command dispatch and owned native mouse events.
It did not use physical keyboard input, switch the input desktop or prove GL
overlay pixels from its PrintWindow captures. Linux/macOS, other renderers and
real monitor-DPI changes were not run. Rendering code was not changed, so this
batch makes no new rendering performance claim.

## Complete consumer

The consumer batch follows the admission commits Gac `c54f591c3` and exp
`443ddf8d7`. It adds X/Y handles and labels, axis dragging, ordinary/large
Nudge, X/Y Reset and two Shear step settings. Geometry Linking, Measure and
global Autohide remain separate work.

`visual_tool_shear_shared` owns the center/handle geometry, hit shapes,
axis arithmetic, decimal formatting and complete overlay drawing. wx consumes
it from its existing live Draw and retains capture, selection and history.
Gac uses immutable CPU snapshots and its existing draft/Final ownership.
The shared `ReadLine` classifies static shear using its existing parsed blocks;
it does not add a second complete parse. This extra scan is outside stationary
Draw measurements, so the performance results below do not establish parsing
or editing latency.

Dragging and Nudge add to each selected source's own coefficient. An unselected
active line anchors the overlay and retains its actual coefficients; it is not
added to the edit targets or static-selection check. Comment, hidden and
off-frame selected sources participate. A rejected source disables the whole
batch and displays the localized diagnostic. Nonfinite/overflow updates are
rejected before any selected source is mutated.

The X square and Y circle use an 80-logical-pixel lever; Shift/Ctrl/Alt do not
change dragging. Nudge uses the configured ordinary/large steps. The toolbar
places Shear after Clip, uses `Visual Shear` arrow/Alt-arrow bindings and
Ctrl+Home/Ctrl+End resets, and returns the native cursor to normal. Reset
finishes a pending Nudge, waits for its Final and matching baseline to be
actually drawn, then runs exactly once as a separate history entry. Selection,
frame, document, viewport, tool and host changes revoke queued operations.

The two dedicated NumericSpinner controls have defaults 0.01/0.1, bounds
0.001–10, step 0.01 and three decimal places. Perspective placeholders keep
their original identities. Labels consume the existing coordinate-font
preference using the regular default face, outlined primary colour, rather
than Cross's bold Verdana.

Two host differences are deliberate: Gac preserves selection on nonhandle
background clicks, consistent with its other transform tools, and retains the
exact source text for numeric zero/reset no-ops and returns to the original
gesture value. wx retains its existing generic selection/canonicalization
behavior. Double-click has no Shear editing action.

## Consumer validation

Windows x64 RelWithDebInfo results and exact source/binary identities are
retained under `artifacts/visual-shear-port/consumer/`. Failed attempts remain
alongside successful runs.

| Requirement | Evidence |
|---|---|
| Source admission and rebind | `visual_edit_controller.shear_read_line_carries_whole_source_admission_and_refreshes_on_rebinding` |
| Own values, hidden/comment sources, unselected active | `visual_edit_controller.shear_nudge_uses_each_selected_coefficient_including_hidden_and_comment_rows`, `visual_edit_controller.shear_unselected_active_is_anchor_only_and_does_not_join_admission_or_edits` |
| Screen-axis dragging, no-op restoration, batch overflow rejection | `visual_edit_controller.shear_axis_drags_use_screen_displacement_and_ignore_modifiers`, `visual_edit_controller.shear_return_to_drag_and_nudge_origin_restores_exact_bytes`, `visual_edit_controller.shear_drag_rejects_late_finite_overflow_before_any_selected_write` |
| Independent geometry, labels and diagnostic | `visual_tool_shear_shared.overlay_preserves_literal_rails_features_labels_and_host_supplied_style`, `visual_tool_shear_shared.diagnostic_replaces_handles_rails_and_hint_at_video_origin`, `VisualToolsNativeShearDrawsOwnedGeometryLabelsAndPixels` |
| Native dragging and exact history | `VisualToolsNativeShearDragsDistinctHiddenSourcesAndRestoresExactNoop`, `VisualToolsNativeShearNudgeResetUseSeparateFinalHistory` |
| Invalid selection and revoked pending intent | `VisualToolsNativeShearRejectsAnimatedSelectionAndRetiresPendingCommands` |
| Toolbar order, real arrows/reset keys, body/modal guards and detached owner | `SmallCommandsShearToolbarKeysAndResetsRespectHistoryFocusAndHosts` |
| Persistent ordinary/large settings | `VisualNudgeApply`, `VisualNudgeReopenAndReset`, `VisualNudgeRestoredReopen` |
| Native settings bounds, invalid drafts and exact two-key Apply | `VisualNudgeRejectShearInvalidPartitions`, `VisualNudgeRejectShearLargeInvalidPartitions`, `VisualNudgeShearInclusiveBoundsAndStep`, `VisualNudgeShearLargeInclusiveBoundsAndStep`, `VisualNudgeShearApplyExactlyTwoKeys` |
| Native settings cancellation, persistence and Restore | `VisualNudgeCancelPreservesBytesAndOwner`, `VisualNudgeApplyExactlyEightKeys`, `VisualNudgeOKPersistsAndCloses`, `VisualNudgeRestoreYesPersistsDefaults`, `VisualNudgeReopenRestoredDefaultsAndOwner` |

The 20 new shared/controller tests pass on both branches. Gac full C++:
2,969 executed, 2,957 passed, 12 skipped, zero failed. exp full C++:
2,971 executed, 2,969 passed, two skipped, zero failed. Native Gac visual tools
passed 29/29 separately on OpenGL, forced compatibility and actual libplacebo,
including the existing Cross and transform workflows. Three fresh options
processes passed persistence and exact configuration checks. The native
Preferences workflow passed all 25 planned cases with normal exit, exact
configuration diffs and unchanged complex editor drafts. The real workspace
workflow passed 6/6, including docked and detached Shear keys.

The unchanged wx static-Shear scenario passed 39/39 behavior and 4/4
configuration checks against the new consumer binary, with six bounded host
lifecycles and driver exit zero. This is a fresh consumer run, separate from
the earlier admission-extraction evidence.

## wx rendering comparison

The reference EXE/PDB was frozen at clean exp `443ddf8d7` before extraction.
One baseline and one candidate run used the same driver, four fixed scenes,
16 warmups and 192 measurements per scene. Both full drivers and hosts exited
zero with successful DPI restoration. All eight matching captures were
RGB-identical. P95 durations in milliseconds:

| Scene | Baseline Draw | Candidate Draw | Draw cap | Baseline Frame | Candidate Frame | Frame cap |
|---|---:|---:|---:|---:|---:|---:|
| Text, 100% | 0.2521 | 0.2297 | 0.27731 | 16.4428 | 16.4747 | 18.08708 |
| Sheared text, 50% | 0.2685 | 0.2936 | 0.29535 | 16.5034 | 16.4075 | 18.15374 |
| Sheared drawing, 100% | 0.2801 | 0.2877 | 0.30811 | 16.4813 | 16.4486 | 18.12943 |
| Drawing, letterbox | 0.2759 | 0.2857 | 0.30349 | 16.4724 | 16.4905 | 18.11964 |

Draw and Frame pass 4/4 against the unchanged
`max(baseline × 1.10, baseline + 0.01/0.05 ms)` limits. The sheared-text
Draw result is only 0.00175 ms below its cap; gate acceptance does not mean
performance neutrality. All tails are retained and no timing-driven retry
was made. Each of 768 requests per variant contains exactly one live Draw
and one Frame, with no source uploads, new frames or subtitle commits.

The measurement includes the existing live preparation/Draw/Finish boundary
and native WM_PAINT frame. Input is synthetic wx hover delivered to the actual
consumer. Physical input, native-hover injection, GPU completion, scanout,
parsing and edit latency are not measured. First-observed label timings are
descriptive, not a cold-font benchmark. The detailed report is
`consumer/perf/final-report.md`.

## Retained failures and scope

The first focused run detected duplicate incremental edits because the new
Shear pointer branch finalized both inside ApplyCommand and at its outer
boundary. Removing the outer duplicate restored the existing one-batch
contract; the original 19/20 failure remains. An immediate accidental rerun
used the old binary and is explicitly recorded as stale, followed by a rebuilt
20/20 pass.

The first wx build caught an enum forward declaration conflicting with the
new shared axis alias. Both headers now use the same type. Smoke build issues
were confined to a missing recorder argument, a Windows macro collision and
copying a move-only JSON baseline; assertions were retained. The detached
fixture initially queried the main window's focus context; it now verifies
the actual detached focus owner and string context before sending real keys.

The initial Preferences resource generation reached its fixed 300-second
timeout during the broader build. A dedicated serial generation completed
without changing the limit; the timeout's root cause remains unestablished.
The first native Preferences run lacked the two new controls in the fixture's
target export. After adding their actual text-editor targets and scrolling
membership, the second run completed 18 assertions but exposed a separate
fixture inventory mismatch on reopening: dedicated controls had been counted
as placeholder descriptors. The exact 212-descriptor check now remains
separate from an exact two-control check. The third bounded run passed all
25 cases; neither earlier failure was deleted or relabeled.

All 16 changed Gac/shared/test C++ translation units and six changed exp units
completed clang-tidy with no new modernize/performance warning or parse error.
Existing readability suggestions and one explicit default-initialization
warning remain visible in the receipts. Source and test-quality reviews found
no remaining blocking issue.

Native screenshots were inspected for labels, handles and detached toolbar.
The existing long hint may clip in small viewports, matching wx. Linux/macOS,
other GPUs, physical keyboard/mouse and real monitor migration are untested.
The new Shear gesture was not run with pan and fractional DPI simultaneously;
separate shared text/DPI and existing pan/zoom cases are not that combination.
The finite-but-unrepresentable integer text-anchor guard has static review
but no dedicated unit input. No postimplementation unit cases were added.
