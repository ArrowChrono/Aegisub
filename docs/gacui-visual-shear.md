# Static Shear migration

## Shared admission policy

The first Shear batch follows Cross at Gac `14b89af85` and exp `2beafa615`.
It extracts wx's existing static-shear classifier into
`visual_tool_shear_policy`. wx now calls the shared dialogue overload.
The parsed-block overload permits a future Gac consumer to reuse an existing
parse; the caller owns those blocks throughout the synchronous call.

This is a behavior-preserving prerequisite. Gac does not yet expose a Shear
mode, handle, Nudge or Reset command. Draw, handle placement, input, history,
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

## Remaining complete tool batch

The next consumer batch must include X/Y handles and labels, dragging,
ordinary/large Nudge, X/Y Reset and two Shear step settings. Geometry Linking,
Measure and global Autohide are separate work.

Preserve wx's per-row additive Shear edits: dragging and Nudge add to each
selected source's own coefficient. An unselected active line still anchors the
overlay but is not an edit target. Static validation applies to selected sources.
Reset must finish a pending nudge, wait for its actual-drawn Final boundary,
then execute once against the current baseline.

The Gac toolbar should place Shear after Clip while Vector Clip is absent.
Use the existing `Visual Shear` context, arrow/Alt-arrow bindings and
Ctrl+Home/Ctrl+End commands. The two step controls are new controls, not renamed
Perspective placeholders: normal default 0.01, large default 0.1, bounds
0.001–10 and three decimal places. Labels consume the existing coordinate-font
preference; no new hardcoded display language is needed.

Before modifying Shear rendering, freeze the then-current wx binary and
measurement scope. Cross's measured bounds and driver limitations do not
constitute Shear performance acceptance.
