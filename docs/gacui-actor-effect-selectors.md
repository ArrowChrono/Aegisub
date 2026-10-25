# Actor and Effect document-value selectors

## Contract

The main workspace and the standalone editor compose the existing GacUI
`ComboBox`, `TextList`, and `SinglelineTextBox` controls. The existing Actor and
Effect text-input identities remain unchanged; no vendor controls, shared
subtitle history, or editor engines are replaced.

Each list contains the exact distinct **nonempty** values in the current source
file's event order. Comment, folded, unselected, and offscreen events contribute.
Case, accents, and supplementary Unicode characters are preserved. Empty fields
produce no blank suggestion, but the input remains freely editable and an empty
input can clear the selected rows' metadata.

Choosing a suggestion changes only that field's visible draft. Typing a new
value remains possible. Enter in an existing metadata field uses the existing
Gac metadata transaction: all valid visible metadata fields apply to the selected
source rows and one global Undo/Redo restores the transaction. No local metadata
history or alternate commit path is introduced. This intentionally preserves
Gac's explicit-Enter semantics: wx commits Actor/Effect text and dropdown changes
immediately; this change does **not** adopt that different commit policy.

The 2026-10-26 [numeric-spinner follow-on](gacui-numeric-metadata-spinners.md)
changes only Layer and the three margins to complete-integer live commit.
Actor/Effect choice and text changes still stage drafts for Enter; a numeric
live commit preserves those drafts rather than committing or reprojecting them.
Explicit numeric stepping retains its existing full-refresh boundary, so this
is not a promise that every metadata operation preserves every visible draft.

Content notifications rebuild only changed candidate lists and never replace
visible drafts. Normal active-row projection and source replacement still own
text-field refresh. Undo, Redo, and a new/replaced document refresh candidates
from the actual source; no recent-value cache survives a source change.

## Validation scope

Tests were written before implementation in the existing editor smoke fixture:

| Requirement | Evidence |
| --- | --- |
| Full-source, comment/folded/offscreen choices, exact Unicode/case, duplicate and empty handling | `EditorActorEffectChoicesTrackWholeDocumentAndHistory` |
| Suggestion remains a draft; free input, selected-row metadata commit including another field, one-step Undo/Redo | `EditorActorEffectChoicesTrackWholeDocumentAndHistory` |
| Content-driven candidate refresh retains visible drafts; mouse/keyboard reselecting a value changes only its own input | `EditorActorEffectChoicesPreserveDraftSelectionAndRebind` |
| Empty free input clears selected fields; active-row changes and source replacement remove stale values/history | `EditorActorEffectChoicesPreserveDraftSelectionAndRebind` |

`AEGISUB_GACUI_ACTOR_EFFECT_ONLY=1` selects these two cases using the actual XML
`WorkspaceLayout` through the existing editor smoke executable. The standard
editor smoke also includes the cases in its standalone-control workflow. Runtime
artifacts belong under `build-dir/artifacts/actor-effect`; the fixture emits
`editor-result.txt` and its reproducible ASS inputs in the runner's artifact
working directory.

## Historical Actor/Effect validation record

This section retains the original Actor/Effect batch's results and limits, not
the current aggregate state. The 2026-10-26 numeric follow-on and its completed
editor/default-consumer/real-entry verification are recorded in
[numeric metadata spinners](gacui-numeric-metadata-spinners.md#validation-record).

The isolated Windows x64 RelWithDebInfo configuration builds `AegisubGac`,
`gacui-editor-smoke`, and `gtest-run`. The complete console run reports 2,838
cases in 281 suites: 2,809 passed, 29 skipped, no failure/error. Its actual XML
is `build-dir/artifacts/actor-effect/unit-01.xml`; the staged CSRI provider ran
all 17 VSFilter render cases rather than skipping them. Subsequent changes are
smoke-fixture-only, so this run still covers the unchanged product source.

The first two bounded native attempts each passed
`EditorActorEffectChoicesTrackWholeDocumentAndHistory` and failed
`EditorActorEffectChoicesPreserveDraftSelectionAndRebind` at its keyboard
reselection assertion. Both native processes exited normally with code 0;
that is **not** a passing suite. Their binaries, source snapshots, raw reports,
and second-run phase observations remain under `native-01` and `native-02`.

The invalid fixture manually fired `AfterSubMenuOpening` on a closed combo,
then sent Return. The second-run observations show that key opening the menu
and the opening handler clearing the unmatched highlight; they do not exercise
acceptance from an already-open popup. Source inspection must use the project's
actual patched GacUI runtime, not the raw vendor snapshot: its `-1` selection
path is supported and Return without a highlighted item retains the text.
Handlers on the same composition all execute; `handled` stops traversal between
compositions. Earlier contrary interpretations were withdrawn, not treated as
confirmed product defects. No second keyboard-acceptance owner was introduced.

The corrected fixture clicks the actual exposed dropdown-host allocation using
the existing isolated native IO route, verifies its real focus owner, popup
allocation and native containment, and sends stock Home/Down/Return. It retains
the complete actor/other-field/revision assertion and checks committed revision,
Undo/Redo availability, same-item acceptance, and unmatched-input acceptance.
Only the popup's already-posted `WM_CLOSE` messages are dispatched, using the
existing finite same-window drain contract before checking actual closure.
This exercises framework/native-window input handling, not physical hardware
input. The third attempt passed the first case and failed before Return:
the real arrow opened with combo focus and an unmatched highlight, but two Down
keys produced index 2 rather than the expected index 1. Drafts, revision and
history availability stayed unchanged. The stock list normalizes its invalid
-1 navigation index to 0 before moving Down, so two Down keys reach index 2;
this is not evidence of a retained old selection anchor. The original three
failures remain unchanged. The final test-only correction explicitly selects
Home (index 0), then Down (index 1); its full original acceptance oracle remains.
The separately authorized one-run supplement passed both exact cases and
`STATUS passed`: native exit 0 in 868.4334 ms, no timeout, forced termination,
input-desktop switch, or remaining owned process. This single workflow duration
is not an input-latency measurement. The original 3/3 allowance and supplemental
1/1 allowance are both consumed; no further execution is implied.

The accepted trace in `native-04/actor-effect-keyboard.tsv` records the real
combo focus, list indices `-1 → 0 → 1`, stock Return handled at that combo, and
actual popup closure. The unmatched-input Return retains list index -1 and the
exact draft. All eight recorded phases preserve revision 9, committed revision
7, Undo available and Redo unavailable. The remaining clear-fields, active-row,
replacement-document and New assertions also complete in the second case.
These new observations do not fill in values absent from earlier failed runs.

Full-configuration clang-tidy completed for `workspace_layout.cpp` and the
initial smoke fixture. The editor translation unit reached its 300-second
full-configuration limit and remains **incomplete**; a separately authorized
modernize/performance-only check does not replace that result. That supplemental
check and diff attribution found no new or unattributed owned warnings. The
final Home/Down smoke fixture also completed the full check in 185.567 seconds
with no owned modernize/performance warning. The initial configuration
missing-header failure, two static-analysis include admission failures, first
smoke reserve warning, and later smoke ancestor-pointer compile failure are
retained alongside their explicit corrections; none is rewritten as a pass.

Native acceptance is limited to the actual XML workspace fixture. The standard
standalone-control route compiles but has not been run for this change. Clearing
metadata and subsequent metadata Enter assertions use the existing handler-level
fixture helper; the popup arrow and navigation/acceptance use native IO. No
screenshot/pixel acceptance, physical keyboard/IME, popup-preserving Tab focus
transition, fractional-DPI matrix, or non-Windows execution is claimed.
