# ASS override reuse boundary (E4)

## Status and sequence

The first E4 step relocates the existing wx per-line tag editor and coordinate
primitives into `subtitle_edit_ops` in exp commit `6926cbcfc`. Gac already had that relocation from
`03183e2db`; exp now supplies the same API without changing font-name policy.
This is not yet a shared selected-row batch or preview transaction.

The reviewed sequence is:

1. Align the per-line primitive foundation on exp, preserving current wx behavior.
2. Share data-only selected-position preparation, preserving the units below.
3. Evaluate immediate toggle/color preparation separately from font preview.
4. Keep preview, cancellation, identities, history and publication with hosts.

Do not introduce a generic callback-based batch/form framework merely to combine
loops with different lifecycle policies.

## Coordinate units

| Value | Unit / purpose |
| --- | --- |
| raw selection/caret | UTF-8 bytes in the complete ASS dialogue text |
| `NormalizePos` result / `SelectionPos::plain` | UTF-8 bytes in plain text before the raw position, with brace blocks removed |
| `DenormalizePos` argument | Plain-text UTF-8 byte offset, not a character ordinal |
| `CharacterPos` result | Existing ICU character-boundary/grapheme count with `IGNORE_BLOCKS` |
| `RemapPosForLine` argument | That captured count projected into another row |
| Gac native text positions | UTF-16 units, converted by the Gac adapter |

The active row keeps its exact raw endpoints even inside an override block.
Other rows are addressed by the captured character-boundary count, then mapped to
their own plain/raw byte positions. Copying active byte offsets across rows is
incorrect for differing prefixes or Unicode lengths. Gac's UTF-16 conversion
and wx text-control/STC adaptation stay outside these core primitives.

The former Gac comments calling `plain` a codepoint offset were imprecise;
the implementation always used plain-text bytes. Relocation does not change
the conversion algorithm or repair escaped-brace behavior.

Before the separate repair below, this was not necessarily a visible-text ordinal
at every raw caret. The legacy
counter receives a prefix truncated at the caret. Inside a complete brace block,
that prefix appears unterminated and its block fragment is counted as text.
Position capture must not silently repair this while claiming unchanged behavior.

## Position capture and separate repair gates

The accepted `OverridePosition` value retains the original raw/plain byte pair
and computes the cross-row count once. Active-row lookup returns the captured
pair, even after an earlier write changes the active text. Other rows use the
existing remapping primitive. Native offset conversion, mutation, history and
final caret publication are not responsibilities of this value.

The adapters cover immediate toggle and color only. They do not unify
font insertion-point reads, pristine preview snapshots, cancellation or commit
policies. Exp accepted capture in `4a0c352ee` after the independent repairs;
Gac integrates the same value with its own toggle/color adapters. Separate
host acceptance and units are recorded in `docs/override-position-capture.md`.

### Closed-block counting repair

The prefix-counting defect originates in `2447e907ed56298d2d879a08a4baeacc6e487d0d`.
The approved narrow repair uses the complete original text to locate a complete
brace block containing the caret, then moves only the counting boundary to its
opening brace. Active raw/plain positions remain unchanged. Truly unterminated
text, ICU grapheme segmentation and target-row clamping retain existing behavior.
Escaped braces, drawings and full rendering-text normalization are separate
semantic questions, not implicit additions to this repair.

For `ABC{\b1}{\i1}DEF`, every caret inside either complete block must project
count three. For `中😀{\b1}{\i1}éZ` at raw byte 15, the legacy count is five and
the corrected expectation is two. Exp accepted this repair separately in
`b9070bc61`; the Gac acceptance below verifies its port. Shared `CharacterPos` is also
used by font commands: native multi-row font preview, Cancel and Undo must be
verified even though the capture adapters leave font code untouched.

### Native caret synchronization repair

Fresh wx native runs found correct color-preview text but native selection
`[0,0]` instead of `[20,20]`. The old adapter reproduced the same failure using
ordinary native input without an additional synthetic `EN_CHANGE`. This is not
a capture regression. Preview reloads the native editor while the selection
controller retains its cached endpoint; a same-endpoint request can therefore
skip the native selection write. Its exp repair is independent of counting and
must retain repeated preview, Cancel, complete subtitle/history and caret checks.

The diagnostic evidence is in
`build-dir/artifacts/override-position-e4-native-baseline-normal-input-2` in the
exp checkout. That scene failed and must not be cited as accepted E2E. The
verification record is `build-dir/override-position-e4-verification.md`.

Exp repaired native synchronization separately in `5d8e64f55`, with repeated
color/font preview, Cancel and Undo/Redo acceptance. That wx-specific control
implementation is not copied into Gac controls. The final exp records are in
`build-dir/override-independent-repairs-verification.md` in the exp checkout.

### Integration checklist

1. Verify and commit each exp bug independently, with its root cause and
   introducing history. No capture refactor may enter either bug commit.
2. Integrate only applicable shared changes into Gac; wx native-control repair
   is not a Gac control implementation and need not be copied blindly.
3. Rebase the capture candidate onto accepted semantics. Preserve exact active
   byte coordinates, operation-specific result ranges and Unicode conversions.
4. Build affected Gac targets and run the complete C++ gate plus the entire
   editor smoke scene with fresh Unicode toggle/color captures.
5. Verify native font multi-row tag-interior preview/Cancel/Undo coverage for the
   counting change, independently of immediate toggle/color capture coverage.
6. Inspect original captures before declaring acceptance, then commit the Gac
   integration and integrate into its main branch.

### Gac counting-port verification

Only the shared `CharacterPos` repair and its two test-first boundary tests are
ported from `b9070bc61`. The new `font-tag-interior` HTTP scenario enters the
production EditorWindow font action, navigates the actual body to UTF-16 caret
11 inside a complete block, and previews size 31. It independently checks the
other row's insertion after two graphemes (`e` + U+0301 and precomposed `é`), not
after two codepoints. Active caret follows existing font publication policy to
16. Complete event/style literals, retained Ids and script metadata, selected
rows, clean preview/Cancel, one-entry Accept/Undo/Redo and source preservation
are checked. Body control selection and document bookmark are both observed;
this is not an independent OS-caret query.

The old algorithm failed at the independent second-row preview literal in
`build-gacui/artifacts/gacui-automation-font-tag-interior-http-4b45bdaedcfd4c77ae74bcb7aa336915`.
The repaired production route passed with normal exit in
`build-gacui/artifacts/gacui-automation-font-tag-interior-http-177383dacc3842ee92714a64d8cc038e`.
Actual chooser and final owner captures were inspected; serialized Unicode
correctness is established by text oracles, not glyph appearance alone.

RelWithDebInfo builds passed for `gacui-font-windows-automation-smoke`,
`gacui-editor-smoke`, `AegisubGac` and `gtest-run`, using the existing caches.
Full C++ passed 2,830 tests with 23 conditional skips and no failures within a
180-second isolated-desktop process deadline, after fixture setup. Evidence is
`build-dir/tests-runtime/override-block-gac-port-full-results.xml` and
`build-dir/override-block-gac-port-full-desktop.json`. The entire existing
`gacui_editor_smoke` passed in 9.28 seconds. Full-rule clang-tidy completed for
the changed production/test translation units using the separate `build-tidy`
database; new code introduces no modernize/performance diagnostics.

Capture refactoring was verified and committed separately from the counting
repair. Its acceptance is recorded in `docs/override-position-capture.md`.

The existing broad `font` HTTP scenario was also attempted and failed while
waiting for its first face-preview capture, before subsequent family/variant
operations. Diagnostic observations confirmed unmodified F10 reached the actual
capture handler and entered `CaptureWindow`, but that synchronous call did not
return before the existing deadline. Evidence is in
`build-gacui/artifacts/gacui-automation-font-http-3f8f59cfa572446ab5b95b0eeeb949cf/capture-phase.txt`.
This is not a passing scenario or proof of family/variant acceptance. Temporary
focus changes and key/capture instrumentation were removed; the original
scenario, capture checks and deadlines remain unchanged. Native debugging of
this separate capture problem was queued before broader E4 acceptance.

That investigation is now accepted as a Gac test-infrastructure repair:
pre-Present copying is retained, CPU readback occurs after rendering and only
GPU-not-ready status is waited for within a finite budget. The original broad
font scenario, tag-interior font scenario and four representative native smokes
passed without a debugger. `docs/gacui-capture-readback.md` records both CDB
observations, the final contract, actual evidence and remaining boundaries.

## Existing per-line foundation

`ParsedLine` owns parsed blocks for a mutable dialogue. It retains its
`text_rewritten` state: raw positions can identify the first write precisely,
but whole-block serialization may change offsets beyond the written tag's
delta. Subsequent writes must retain the existing normalized-position route.
The writer can report the actual written block for caret placement.

Reset-aware scalar reads, fallback event styles, duplicate/alias handling,
block insertion and Boolean toggle range restoration remain the same.
`ToggleStyleTag` returns the first write's byte delta; the host still decides
how to restore its selection and commit the edited rows. Color/alpha reads and
writes are separate; exp's color transaction is not part of this first step.

Source comparison verified the old wx local bodies against Gac's relocated
primitives. The migration preserves read/write branches and coordinate results.
The new location resolves lint using reverse range iteration, designated
initializers and safe index comparison, not a new ASS editing algorithm.

## Do not flatten these host policies

- Toggle reads at selection start, writes inverse state there and restores the
  old start-state at a nonempty range's end.
- Font reads effective state at insertion point but writes at selection start.
  Those positions differ when the caret is at the end of a selected span.
- Color collapses selection after the written tag, preferring the writer's
  reported block over a potentially stale raw position.
- wx color amends a commit during preview and undoes on Cancel. Gac currently
  applies accepted color results, not the same preview transaction.
- Font preview is recalculated from pristine text, with distinct rendered and
  permanently changed sets. Gac additionally checks revision, row pointer/Id,
  selection and rendered text before restore/publication.
- Unknown named reset fallback for scalar reads and invalid font requests are
  existing distinct semantics. Do not incidentally unify them.
- Current exp font-name preservation from `ee1353a22` remains intact. Relocation
  does not port or normalize chooser family/variant policy between hosts.

## Exp foundation acceptance

Aegisub and gtest-run built in RelWithDebInfo. Full C++ passed 2,784 tests,
with two conditional skips and zero failures, after runtime fixture setup and
within a 180-second process limit. The result is
`build-dir/override-primitives-e4-cpp-results.xml`.

The existing font-name native scenario passed against the newly built wx host
under both localized-name preferences. It retains multi-row names, explicit
tags, resets, size-only changes, preview/Cancel, complete ASS/style/metadata
oracles, preference checks and normal exit. Fresh evidence is in
`build-dir/artifacts/override-primitives-e4-native/result.json`.
Primary review inspected current mixed-row size/preview and localized-name
dialogs. This is font-path coverage, not a newly executed native wx toggle or
color chooser scenario.

Full-rule clang-tidy ran through a separate compilation database for both
changed translation units. Relocated code introduces no modernize/performance
diagnostics; unrelated existing warnings remain outside scope. No new unit
tests were added for an unchanged relocation.

## Separate Gac-only finding

The legacy `ApplyFontOverride` method introduced by `72515628c2` mixes its
UTF-16 selection end with a UTF-8 insertion delta before converting back.
This must not become the coordinate contract of a shared helper. The production
font chooser uses `ApplyFontSelection`, so this finding is not evidence of a
chooser preview bug. Its repair and app-process regression are separate from
the exp primitive relocation and are recorded in Gac's reuse acceptance.

## Gac reconciliation acceptance

Only the shared primitive portion was reconciled from exp, leaving Gac's color
helpers intact and not importing unrelated exp features. Full C++ has 2,828
passes, 23 conditional skips and zero failures in
`build-dir/override-foundation-e4-cpp-results.xml`, after configured fixture
setup within a 180-second process limit. `gacui_editor_smoke` passed in
22.36 seconds with normal completion; fresh evidence is in
`build-gacui/artifacts/gacui-editor-a3945f31bb374236bbe002c31b375856`.
Existing native editor flows and the separate legacy Unicode document-API case
remain in the strict result sequence. Primary review inspected the current SDK
color dialog image. The model case is not production font-chooser interaction
coverage.

Full-rule primitive analysis succeeded without new modernize/performance
diagnostics. Production AegisubGac rebuilt; automation trials remain OFF.
Next is position capture/remapping data, not shared preview/history policy.
