# Numeric metadata spinners (UI-06)

## Contract and scope

Layer, Left Margin, Right Margin and Vertical Margin reuse the application's
XML `NumericSpinner`, not a second text-and-arrow implementation. Layer uses
0..2147483647 and increment 1. Margins use -10000..10000 and read the currently
accepted `Subtitle/Edit Box/Margin Spin Step` for each request (1..10000).
Manual entry is not quantized to a multiple of the increment.

The subsequent user decision on 2026-10-26 explicitly changes the original
draft-only numeric-input requirement: complete, parseable integers in these four
fields commit immediately. The text being edited and its caret are not
canonicalized by that live commit. Empty, sign-only, malformed and int-overflow
input remains a draft. Actor and Effect retain their existing Enter contract.
Typing a multi-digit invalid final value can already have committed its valid
prefixes; invalid final text does not roll back those earlier inputs.

The same decision preserves the actual Gac integer parser: surrounding spaces
and a leading plus are accepted; parseable int values are clamped to the field
range. Thus live Margin `10001` commits 10000 but retains the raw text, and a
subsequent Down at increment 1 starts from the clamped value and commits 9999.
Empty, malformed or int-overflow text uses the active row's current committed
value for an explicit step. The original request's description of *all*
out-of-range text as committed-value fallback did not match the old source.

Mouse arrows and unmodified Up/Down share one explicit request route. Modifier
rules are unchanged. There is no new local history or global auto-repeat policy.
Following a button click, keyboard scenarios must actually focus the intended
text editor rather than send input to the focused button.

## Ownership and transactions

The optional component host request replaces only explicit stepping. Without
it, existing spinner consumers retain their parsing, normalization, strict
direction checks, invalid/boundary disabling, EmptyDefaultValue and staged-text
behavior. No subtitle document or selection object enters the reusable control.

The metadata host resolves the current document, active line and selected rows
at execution time. It does not capture a dialogue pointer or old committed value
across selection/source changes. The existing metadata owner remains the only
writer and receives `ApplyMetadata(edit, true)`, where true means coalescing,
not active-only scope.

The optional request is an application-owned `NumericSpinnerStepRequest` object
holding one callback. The pinned Workflow C++ generator cannot test a generic
Func for null, whereas its ordinary object-pointer null check is supported.
This is not an SDK change, generated-source patch, alternate spinner framework
or new query/execute mode. The host clears the request during disconnection;
the callback also checks its weak host lifetime before accessing current state.

- Targets are **selected rows only**; an active row outside selection is not
  appended. This differs from ordinary body text's selected-plus-active rule.
- A margin edit starts with the active row's complete committed margin tuple,
  replaces one index and broadcasts that tuple. It is not a per-target increment
  or an isolated-index broadcast.
- If active is outside selection, a later margin input again starts from that
  unchanged active tuple and can replace an earlier selected-row margin edit.
  Retained raw fields are not a second authoritative selected-row model. Enter
  remains the operation that collects all parseable visible numeric fields.
- Explicit steps may submit the same displayed boundary value. Different
  selected rows can still change. Only the document owner decides whether the
  complete target set is a true no-op; true no-ops add no content history/dirty.
- Live numeric input updates the grid/command projection without replacing the
  current text, caret or other pending fields. Programmatic projection is
  guarded and does not re-enter the live input writer.
- Enter still collects valid numeric fields and visible Actor/Effect. Explicit
  steps construct only their own existing metadata edit. Their successful
  full refresh reprojects fields and clears timing drafts through LoadEditor;
  a true no-op refreshes metadata only and leaves timing drafts. This is not the
  block-movement command's pending-field preservation contract.

## Layout and height ownership

The existing XML Flow preserves Layer, three time fields, three margins,
formatting and navigation order. The three margins and nine formatting buttons
each form a semantic group that wraps together, using EazyLayout for its
internal spacing. Only the four metadata spinner allocations grow: Layer 116
and each Margin 86 logical units. Default spinner minimums, time-field widths,
font sizes and the main window's 1040-by-740 preferred minimum are unchanged.

The editor's complete measured content minimum is combined with the existing
base/optional-row minimum using max, not added again as exterior padding.
Clamping an allocation does not overwrite the requested divider height.
Commands Bar extra height comes from its intrinsic minimum at the current
width, not a rounded allocated extent. Explicit native divider input still owns
the requested height; resizing and visibility constraints own only allocation.

The original workspace fixture exposed two integration errors before real-entry
acceptance: a transient content minimum permanently raised the automatic base
from 480 to 624, and a Commands Bar allocation of 89 versus intrinsic 88 fed a
pixel back into the request. A scoped read-only trace of the unchanged drag
showed the real local +24 movement and the standard release-time held MouseMove.
After fixing both ownership boundaries, the unchanged exact drag assertion
observes 712 to 736, release stays 736, hiding Original gives 602, restoring it
gives 736, and reapplying automatic height gives 712. No input sequence, geometry
tolerance, fixed compensation pixel or SDK code was changed.

Two later fixture assumptions were made precise: Restore uses intrinsic content
minimum rather than allocated height, and the display-mode preservation case
now establishes an actual native dragged request before capturing its oracle,
instead of treating a minimum-clamped allocation as a previous user drag. Exact
mode geometry, repeated-clamp drift, document/history and pixel checks remain.

## Integer-safety correction

The old arrow handler evaluated signed-int addition before `std::clamp`.
The expression originated in `65ecc9548c3ca0a91ba3e915d70660638aa7bae3`.
The existing editor fixture reproduced failure at Layer INT_MAX Up before the
fix. Commit `2894297aa` promotes before arithmetic and clamps before narrowing;
the regression checks reaching INT_MAX, its unchanged-value request and Down.
This Gac-host correction is independent of shared wx infrastructure.

The same validation exposed a pre-existing supervisor manifest omission from
`695b9e321`: its two Actor/Effect cases ran but were absent from the ordered
expected list. Commit `4b594c3e0` restores the exact list without filtering actual
results or weakening the comparison.

## Validation record

The final Windows x64 RelWithDebInfo implementation passed the focused A3 and
same-session I1 workflows on 2026-10-26. Both used `AegisubGac.exe` SHA-256
`c1549b0328d4d3eacaf8faddc0f55ee8be5d1dd49b2dbb2f01b1ecdbda0f475a`.
The independent evidence root is `artifacts/gac-numeric-spinner-20261026`.
Receipts bind each result to its actual binary, configuration, source patch and
new-file snapshot; Git and `final-delivery.json` identify the delivered commit.
There is no claim of a separate post-commit GUI rerun.

| Verification | Actual final result | Evidence under the batch root |
| --- | --- | --- |
| Affected production, resource and smoke targets | Built in the existing x64 RelWithDebInfo configurations, each invocation bounded to 900 seconds | `feature-build-3-receipt.json` through `feature-build-5-receipt.json`, `entry-observer-build-receipt.json`, subsequent fixture-build receipts |
| Editor fixture | 129 passing cases | `final-editor.json` |
| Style/component fixture | 12 passing cases, including optional-host/default compatibility | `final-style.json` |
| Workspace fixture | 64 passing cases, including exact splitter and display-mode assertions | `final-workspace-2.json` |
| Generic Preferences | 14 passing behavior groups; normal exit; worker 78771.6061 ms | `final-preferences-2.json` |
| Margin Spin Preferences | 22 passing groups; normal exit; worker 22875.9538 ms | `final-margin-preferences.json` |
| Complete C++ suite | 2993 cases: 2971 passed, 22 skipped, zero failure/error; exit 0 | `final-unit-build-receipt.json`, `final-full-2-receipt.json`, `final-full-2.xml`, complete console log |
| Changed C++ static analysis | All five changed `.cpp` contexts completed; zero new modernize/performance findings in changed code | `tidy-summary.json` and its individual receipts |
| Independent review | Product, tests, A3/I1 IO/state, full writer/config/hotkeys and representative original images reviewed; no delivery blocker | `independent-review.json` |

The full-suite skips remain explicit: 17 xy-VSFilter, three AviSynth, one Skia
drawing and one native-library case. Existing/header/readability tidy findings
remain recorded; a successful analysis is not a claim of no warnings.

### Real-entry acceptance and persistence

- **A3:** all seven named phases passed, worker 126773 ms, outer 130291 ms.
  Processes 80460 and 73648 both exited normally with code 0 and were disposed.
  The two complete saved ASS artifacts are each 2376 bytes.
- **I1:** all eight named phases passed, worker 140647 ms, outer 143718 ms.
  The numeric arrows, accepted margin preference, continued mouse/key stepping,
  two menu-driven block moves, calltip parameter edit, spelling/thesaurus
  candidates and metadata Enter/exact Undo/Redo ran in the same first process,
  window and document. Processes 98768 and 69424 both exited normally with
  code 0 and were disposed. The two complete saved ASS artifacts are each
  2395 bytes. This run does not prove block-move keyboard invocation.
- Both workflows verify 53 actual numeric-step IO/Controls receipts and eight
  true no-ops, full 12-event and row-ID oracles, different multi-selected margin
  tuples, folded rows, active outside selection and a real empty selection.
  They distinguish same-value boundary requests that change other targets from
  complete-target no-ops, and distinguish live raw text from committed values.
- Save validation reconstructs the complete staged-writer output independently:
  UTF-8 BOM, CRLF, no generator header, group ordering, styles, events,
  attachments and extradata. Original input bytes remain unchanged. Complete
  typed config and all 15 hotkey contexts match independent oracles, not just
  the edited option. Same-profile restart does not reseed; accepted step 7 is
  consumed by subsequent mouse/key actions and a second save.
- Actual geometry and original images cover normal root 1450-by-1000 and
  supported-minimum root 1040-by-740 logical units at DPI 120 (125%); the latter
  has native client 1300-by-925. Six layout receipts cover normal, splitter,
  minimum, toolbar off/on and Original. Extreme values, arrows, unchanged-width
  time fields, formatting, body and Original remain readable/reachable, with
  same-owner, ancestor-clip and native-client containment checks.

The exact phase reports and immutable observations live in the `run_directory`
named by `A3.json` and `I1.json`; `numeric-layout.jsonl`, numeric-step receipts,
original BMPs, complete writer comparisons and normal-close lifetime receipts
can be rechecked without starting a new GUI run.

### Retained failures and corrections

| Failure | Attribution and final correction |
| --- | --- |
| Layer INT_MAX Up baseline | Existing Gac signed overflow from `65ecc9548c3ca0a91ba3e915d70660638aa7bae3`; test first failed, then passed after `2894297aa`. See `baseline-editor-fixture.json`. |
| Editor raw cases passed but supervisor failed | Existing ordered manifest omitted two Actor/Effect cases from `695b9e321`; `4b594c3e0` restores the exact manifest. See `manifest-attribution.json`. |
| First feature build | Pinned Workflow generator cannot test generic Func for null; the application-owned optional request object avoids that unsupported expression. No SDK/generated-source edit. See `feature-build-1-attribution.json`. |
| Second feature build and initial style tidy | New test event-argument names lacked `compositions::`; qualified the actual types. See `feature-build-2-attribution.json` and retained style analysis logs. |
| Workspace runtime iterations | Transient minimum/request feedback, then allocated/intrinsic Commands Bar feedback; fixed owning boundaries described above. Restore and display-mode fixture assumptions were corrected without relaxing exact geometry/state assertions. See `workspace-1-attribution.json` and `workspace-drag-trace.json`. |
| Workspace trace build | New read-only trace used guessed mouse-event names; replaced them with actual public `mouseDown`/`mouseUp`. See `workspace-trace-build-attribution.json`. |
| Generic Preferences Restore | Existing oracle from before `37136c4b76199397969506934ef6a88d060ca4db` treated now-supported editor colors as immutable sentinels. Commit `678a749aa` retains pre-Restore preservation and adds independent post-Restore UI/disk expectations for all 15 colors; only explicit Restore comparisons use the palette scope. See `preferences-1-attribution.json`. |
| A1, after two passing phases | New scenario wrongly assumed Ctrl-click could deselect the final selected row; existing policy from `1983feb0a2` disallows it. 82 fresh snapshots retained. Use real Select Lines/Subtract with exact dialog state and complete config oracle. See `A1-attribution.json`. |
| A2, after five passing phases | New PowerShell array/arithmetic precedence produced a three-coordinate MouseMove and actual Syntax Error. Parenthesize the arithmetic; also reacquire normal-size geometry after resize before selecting a row. Offline independent script checks preceded A3. See `A2-attribution.json`. |

Final success does not erase these failures. The budget is **focused 3/3**
(A1 fail, A2 fail, A3 pass) and **composition 1/2** (I1 pass; I2 unused).
All real-entry stages share the original non-resettable 300/310/325-second
worker/supervisor/CTest limits. Existing bounded component fixtures are separate,
not substitute entry runs. Extra native input, native diagnostics and CDB are
zero; there was no global input, input-desktop switch, real clipboard or Apps
exception. The existing owned-native chooser/close handling remains in use.

### Reproduction, preservation and limits

The reusable real-entry CTest names are `gacui_entry_numeric_step_http_smoke`
and `gacui_entry_numeric_step_integration_http_smoke`. Their checked-in scenario,
UTF-8 fixture and literal oracle are under `tests/smoke/`. Run from the repository
root using an Automation-trial build with its existing configuration; do not
overwrite the hot-build cache. A new focused execution needs a new explicit
finite budget because this batch's three entries have been consumed. Retained
receipts and source snapshots are the offline recovery entry point.

The six original user-dirty files remain byte-identical and unstaged. No vendor,
SDK, renderer or generated implementation was modified. Hot builds
`build-gacui-preferences-validation`, `build-dir` and `build-tidy`, all failures
and prior archives remain available. `cleanup.json` records limited cleanup;
`validation-summary.json` and `final-delivery.json` link the final evidence.

Acceptance is limited to Windows x64 RelWithDebInfo at DPI 120. Other platforms,
other/mixed DPI, physical input, IME, real clipboard, long-press acceleration and
stress/repeated-race coverage are not claimed. Current-state/modal/rebind routes
were exercised, but retained-old-request rejection during forced loading or
closing was reviewed statically, not dynamically proven by this GUI batch.

Only UI-06's visible numeric-step sub-capability is in scope. This does not close
the whole UI/editor migration, authorize SDK/vendor changes, or reopen character
markers, default Alt-arrow parity, Lua Workspace or advanced visual tools.
