# GacUI ordinary ASS parameter call tips (EDIT-13)

**Focused and primary-worktree composition acceptance passed (A4 and I2,
2026-10-25).** The six-stage focused workflow and seven-stage primary composition
each passed through two normal lifetimes on Windows x64 RelWithDebInfo at
120 DPI. This closes the bounded ordinary ASS calltip workflow, not the other
EDIT-13 assistance consumers.

A4 is bound to reference HEAD `85e7208ca5cc6e7635a7fe1e44cb33e04c7bd011` plus
`a4-source.patch`. The source/resource,
binary/PDB and unchanged scenario fingerprints are retained in `a4-binding.json`.
The primary I2 result is separately bound to parent `663a72f70`, focused
checkpoint `2aabc4e95` and `integration-01-correction.patch`, with the complete
staged patch and selected binary/resource/scenario fingerprints recorded by
`integration-02-binding.json`. These are acceptance inputs, not a claim of a
later final feature-commit identity.

## Bounded implementation contract

The ordinary ASS body remains the stock `GuiDocumentViewer`. `EditorWindow`
uses the shared `agi::GetCalltip`, dialogue tokens and existing text-offset
conversions; it does not add a tag table, parser, completion engine, editor or
Undo system. Shared-provider syntax defines the supported signatures and
current-parameter range. The provider's ASS parameter names are data, not UI
translation strings.

An editor-owned stock `GuiTooltip` presents prefix, bold current parameter and
suffix through `resources/ass_calltip.xml` (`AegisubAssCalltip`), built in the
common widgets resource owner rather than the downstream workspace resource.
The presentation is read-only/non-modal and must not take keyboard focus,
commit timing, change selected rows, or manufacture dirty/history state.

Caret/selection, body edits, syntax refresh, geometry/scroll and option changes
request a coalesced UI-queue update. Focus loss, unsuitable source/input state,
unsupported syntax, row/document rebinding and retirement withdraw stale
presentation. Borrowed body/source identity is checked at the existing owner;
the popup/content are uniquely owned and detached before destruction.

Position comes from the rendered tag caret and actual body allocation. The
consumer listens to cached-bounds changes along the actual mounted document
composition's ancestor chain, so an ancestor-only translation also requests
repositioning through the existing coalesced update and listener lifetime.
The popup's complete main-composition minimum is recomputed before setting its
client size, including long-to-short signature transitions. Native point and
extent conversions remain distinct. No fixed extra pixels, blanket geometry
tolerance or edge fallback claim is introduced.

The current close transaction waits only for a genuinely open popup. The A4
minimal correction adds actual `GetOpening()` to the external `WindowClosing`
latch condition, so a close callback for an already hidden popup cannot create
an unmatched closing wait. Temporary A3 diagnostics are removed. A4 accepted
the resulting option/focus/row/history and normal-lifecycle
transitions in the configuration stated above.

`App/Call Tips` remains the sole setting. The Interface checkbox uses the existing
Preferences load/page-draft/Apply/OK/Cancel/Restore owner; default configuration
and persistence remain with that owner. There is no second setting or additional
consumer-side flush. Source files: `src/ui/gacui/editor_window.cpp/.h`,
`src/ui/gacui/resources/ass_calltip.xml`, `src/ui/gacui/resources/preferences.xml`,
`src/ui/gacui/preferences_dialog.cpp`, and `src/ui/gacui/preferences_options.cpp/.h`.

Excluded: autocomplete, inline spelling/thesaurus, markers, color swatches,
Lua/code-mode editing, text-drag parity, advanced visual tools, broad RTL or
physical multi-screen/fractional-DPI matrices.

## Preferences source inventory (not runtime acceptance)

Compared with focused baseline `85e7208ca`, there are still **15 pages / 213
descriptors**. The actual literal-disabled `PreviewValues[n]`-bound inventory is
now **81 controls: 80 option-backed previews and one Advanced notice**, down
from 82 = 81 + 1. Only Interface changes, **26 to 25**.

The remaining distribution is General 1, Audio 1, Visual Tools 15, Interface 25,
Colors 26, Automation 5, Advanced 1, Advanced Audio 4 and Advanced Video 3.
Other pages contribute zero. Mapping uses each actual `PreviewValues[n]`
binding and its descriptor, not the stable control-name suffix.

`previewValue079`/binding index 79 is replaced by `callTips`, a native checkbox
bound to `self.CallTips`; its descriptor and historical wx/STC `source_guard`
remain. That guard records wx provenance, not current Gac capability. Six
unchanged literal-disabled staging controls are outside this preview count;
therefore all-XML literal-disabled totals are 88 to 87, not 82 to 81.
The existing Preferences smoke fixture maps row 79 to the real checkbox and
retains its exact editable-control inventory. No historical Preferences GUI
result is promoted to a new pass by this source reconciliation.

## Shared logic and verification boundaries

The unchanged shared-provider suite **passed 8/8** with zero failures and zero
disabled tests: `lagi_calltip.empty_line`, `no_override_blocks`,
`cursor_outside_of_block`, `basic_cursor_on_tag`, `basic_two_arg`, `overloads`,
`too_many_args`, and `unknown_tag`. No new unit test was added after the consumer
implementation. The native scenario fills the missing consumer/lifetime and
rendered-presentation boundary rather than duplicating provider tests.

Primary-worktree evidence is under
`build-gacui-preferences-validation/artifacts/calltips-20261025/`:
`provider-existing-01.xml`, `provider-existing-01-result.json`, and
`provider-existing-01.stdout.log`.

The primary baseline full C++ gate retains both runs: `full-cpp-01.xml` has 51
failures under sandbox execution; `full-cpp-02.xml` has 2,954 passes,
22 skips and zero failures out of 2,976. `full-cpp-comparison.json` records that
all 51 earlier failing cases passed without being skipped. This implicates the execution environment without establishing each underlying OS denial. These are supporting
primary-baseline results, not a substitute for final merged-source verification.

The final primary-source C++ gate, `full-cpp-04.xml` and
`full-cpp-04-summary.json`, records **2,954 passes, 22 skips and zero failures
out of 2,976**, including all eight provider tests. It uses the same parent,
focused checkpoint and integration correction as I2. The existing skips remain
reported; this is not an all-tests-unskipped claim.

## Focused continuous scenario and exact stages

Entry: `gacui_entry_calltip_http_smoke`, using `-CalltipWorkflow` in the existing
entry runner. Windows x64 `RelWithDebInfo`; AutomationService/HTTP on a private
non-input desktop; no global input, real clipboard or CDB. Worker/supervisor/CTest
boundaries are **300/310/325 seconds**, sharing the original whole-run budget.
There is no action-retry or entry-rerun loop.

| Exact stage | Required evidence | Current acceptance state |
| --- | --- | --- |
| `EntryCalltipUnicodeCaretAndRealParameterInputUseRenderedHighlight` | Chinese/emoji prefix and suffix; actual parameter insertion; signature/bold range; separate UTF-8, UTF-16 and native caret identities | A4 and I2 passed; earlier A2/A3/I1 stage evidence retained |
| `EntryCalltipPosMoveClipSwitchPreservesTextTimingDraftAndHistory` | pos/move/clip parameters; pending timing draft; exact long-to-short native dimensions; unchanged complete document/fields | A4 and I2 passed; earlier A2/A3/I1 stage evidence retained |
| `EntryCalltipPreferencesOffOnAndFocusLossPreserveCompleteEditor` | Actual existing Preferences checkbox off/on and Apply; body/actor focus transitions; full configuration/document preservation | A4 and I2 passed; I1 stage evidence and A2/A3 failures retained separately |
| `EntryCalltipIncompleteUnknownAndRowSwitchRetireOldPresentation` | Incomplete and unknown syntax, leaving tag, row switches and no stale popup | A4 and I2 passed; not reached by A1–A3/I1 |
| `EntryCalltipExactTextTimingHistoryRejectsPresentationTransactions` | Fixed Undo timing → Undo initial text → Redo text → Redo timing; exact ASS/bookmarks/clean checkpoint | A4 and I2 passed; not reached by A1–A3/I1 |
| `EntryCalltipNormalSaveRestartRetainsProfileDocumentAndFreshOwner` | Normal save, two successful lifetimes, same profile/document without reseeding, fresh restarted tip | A4 and I2 passed; not reached by A1–A3/I1 |

The separate primary-worktree composition entry is
`gacui_entry_calltip_integration_http_smoke` with
`-CalltipWorkflow -CalltipIntegration`. It adds
`EntryCalltipSharedToolbarUndoRedoAndSaveComposeInOneLifecycle`: toolbar off/on
with visible tip and pending timing, a real shared text Undo/Redo transaction,
then the same save/close/restart sequence. **I2 passed all seven exact stages.**
This is one continuous shared profile/document/window workflow followed by
normal restart, not two unrelated standalone test results. I1's first-toolbar
failure remains separate evidence below; the scenario and assertions were not
changed for I2.

## Preserved failures and source-bound attribution

### Evidence location after cleanup

The user-requested cleanup on 2026-10-25 consolidated the retained evidence in
`artifacts/gac-calltips-20261025/evidence.zip`. Its `managed-A/` and `primary/`
prefixes contain the original repository-relative paths recorded below. Those
paths now identify archive entries, not live artifact directories. All 4,155
entries were read back with ZIP CRC validation; the archive digest and selected
A4/I2 binary-binding checks are recorded in `archive-receipt.json` beside it.
The archive includes the raw failed and successful runs, source patches, traces,
EXE/PDB snapshots, configuration, and the two early binlogs under the nested
`managed-A/build-dir/build-dir/artifacts/calltips-20261025/` path. It is evidence,
not an independently verified distributable runtime package. Restoring a Git
worktree alone does not restore these ignored artifacts; extract the needed
archive entries separately. Final delivery and acceptance summaries also remain
uncompressed beside the archive. Cleanup does not alter any recorded result.

Managed-A evidence root: `build-dir/artifacts/calltips-20261025/`.
Raw run directories below are relative to that worktree's repository root.

| Attempt | Result and observed boundary | Raw evidence |
| --- | --- | --- |
| A1 | FAILED, 23,205 ms, zero stage markers. Initial pos tip was rendered; actual `5` insertion updated body/native caret/history, then popup disappeared while the current provider snapshot remained. Source attribution identifies asynchronous Hide/reopen ordering in the new consumer. | `build-dir/artifacts/entry-calltip/gacui-entry-persistence-4003fa3902004f59b319b5e8fff0f62c-profile Ω space/` |
| A2 | FAILED, 33,054 ms, first two stages recorded. After Preferences off/on and real body refocus to caret 16, option/focus were true but the tip state remained cleared and hidden; complete ASS and timing draft were retained. | `build-dir/artifacts/entry-calltip/gacui-entry-persistence-145d1681da574d8583ce63016b928620-profile Ω space/` |
| A3 | FAILED, 33,170 ms, first two stages recorded. Separately authorized observation-only run of the same scenario; it captured the close-state mechanism without changing product behavior. | `build-dir/artifacts/entry-calltip/gacui-entry-persistence-0be1e1fa41bc46adb6a124575f6c1f54-profile Ω space/` |
| A4 | **PASSED**, worker 23,193 ms, supervisor 24,343 ms, CTest 24.85 s. All six exact stages and two normal lifetimes passed; no remaining recorded process or listener was found. | `build-dir/artifacts/entry-calltip/gacui-entry-persistence-db75029e3b6f4baca9c5d65b847f785a-profile Ω space/` |

Primary evidence root:
`build-gacui-preferences-validation/artifacts/calltips-20261025/`.
The following raw directories are relative to the primary repository root.

| Attempt | Result and observed boundary | Raw evidence |
| --- | --- | --- |
| I1 | FAILED, 16,728 ms, first three stages recorded. The first toolbar OFF translated the body/tag upward while the visible popup remained at its old device position. No toolbar ON or normal exit was reached. | `build-gacui-preferences-validation/artifacts/entry-calltip-integration/gacui-entry-persistence-131d020b0d2642a6b29825574320cbcd-profile Ω space/` |
| I2 | **PASSED**, worker 27,284 ms, supervisor 28,479 ms, CTest 29.04 s. All seven exact stages, two normal lifetimes and zero remaining recorded processes/listeners. | `build-gacui-preferences-validation/artifacts/entry-calltip-integration/gacui-entry-persistence-ba683a97f7434ece9ad1a7366edcb126-profile Ω space/` |

A3's retained trace has **674 records, capacity 4,096, zero dropped**. Events
577/578 complete `WindowClosed` and clear `closing`; event 579 enters
`WindowClosing` with actual `opening=false` and `closing=false`; event 580
re-latches `closing=true`. There is no subsequent `WindowClosed`. Subsequent
requests encounter the closing gate, leaving requested=true, queued=false and
a hidden empty tip even after option and focus restoration. The same popup
object/native identity is maintained throughout.

This proves the unmatched close-latch mechanism in the new Gac consumer. It does
**not** identify the producer of a specific native message: the trace records
ordered framework events/states, not native message IDs or per-event timestamps.
Raw Controls independently show popup disappearance after opening Preferences
and before clicking its checkbox; the trace transition is bracketed by grid
observations 14 and 15, not assigned to one particular intervening IO.

A1 and the later close-transaction issue were introduced in this task's
uncommitted Gac consumer changes, not in a demonstrated shared-provider bug.
The introduction is identified by the retained A1/A2 source patches because
these failures occurred before an atomic feature commit existed. They are not
attributed to a pre-existing shared-provider commit.

I1 isolates a different new-consumer boundary. After request 284 (`Ctrl+F1`),
fresh grids 23/24 and Controls 285–290 show the body moving upward by 32 logical
pixels at 120 DPI, with tag bottom changing from 303 to 263 device pixels while
popup top remains 303. The editor-local anchor, source/revision/caret/focus,
complete ASS, pending timing draft and main native client are unchanged. The
observations span about 329 ms, not proof of indefinite stale placement.
`integration-01-attribution.json` ties this to checkpoint `2aabc4e95`: subscriptions
to local bounds omitted the ancestor-only translation used by global bounds.
`integration-01-correction.patch` adds mounted-ancestor subscriptions in the
consumer owner; it does not change the fixture or relax its exact placement
assertion. I2 grid 24 records toolbar OFF with popup top = tag bottom = 263;
grid 26 records toolbar ON with both at 303.

## Acceptance evidence and retained failures

For A1–A4, `aN-binding.json` binds base HEAD, patch, selected binary/PDB/resource/
scenario fingerprints, CTest configuration and deadlines. Keep `aN-source.patch`,
`aN-ctest.xml`, `aN-gui-result.json`, stdout/stderr, and `aN-cleanup-readback.json`.
A1/A2 also retain the exact `aN-scenario.ps1` and `aN-ass-calltip.xml` copies.
`a1-attribution.json` and `a3-attribution.json` retain owner/chain attribution.
A3 additionally retains `a3-passive-a2-base.patch`, `a3-observation-only.patch`,
`a3-observation-only-proof.json`, and `a3-observation-review.json`.
The current minimal A4 delta/review is recorded by `a4-minimal-owner-fix.patch`,
`a4-minimal-owner-fix-proof.json` and `a4-review.json`.

Raw directories retain `requests.jsonl` plus exact Controls/IO replies,
`grid-*.json`, `calltip-rendered.jsonl`, GPU popup/editor captures with native
metadata, `result.json` and supervisor/cleanup receipts. A failed run with no
successful launch receipts is not a normal-lifecycle pass. Do not delete,
rewrite or retroactively accept A1–A3 or I1 evidence after a later success.

A4's `result.json` contains exactly the six stage names above, `normal_exit=true`
and distinct `calltip` / `calltip-restart` process receipts, both exit 0.
`calltip-lifetimes.json` verifies no profile reseeding, no configuration differences,
and unchanged original/saved ASS bytes. The run retained 18 GPU captures; the
actual popup captures 27/43 and restarted editor capture 43 were visually checked.
`a4-cleanup-readback.json` records zero remaining owned processes, zero listeners
and zero active outer-job processes. The input path remains private-desktop
AutomationService/HTTP, with global input and real clipboard both false.

I1/I2 retain `integration-0N-binding.json`, `integration-0N-source.patch`,
`integration-0N-ctest.xml`, `integration-0N-gui-result.json`, stdout/stderr and
`integration-0N-cleanup-readback.json`, alongside the raw evidence directories.
`integration-02-acceptance-summary.json` records I2's seven stages, 15 rendered
receipts and 20 GPU captures. Both `calltip` and `calltip-restart` exited 0;
the actual editor capture 49 and popup/editor captures 53 were visually checked.
The cleanup readback records zero owned processes/listeners and zero active
outer-job processes. The unchanged scenario retains the same 300/310/325-second
boundaries and private-desktop input restrictions.

Setup/build/analysis failures remain separate evidence, not hidden retries or GUI
passes: `configure-01-result.json` (exit 1), `product-build-01-result.json` (900-second
deadline with cleanup errors), `product-build-02-result.json` and
`product-build-03-result.json` (exit 1), and `tidy-01-result.json` (exit 1). Their
stdout/stderr and build binlogs are retained where generated. The first build's
owned cleanup/readback records are retained rather than treating a timed-out
wrapper as successful cleanup. Successful subsequent configuration/product build
and scoped corrections are recorded separately, including `product-build-04`,
`correction1-build-01`, `a3-observation-build-01` and `a4-correction-build-01`.
`tidy-02-attribution.json` and `a4-correction-tidy-01-attribution.json` report no
new changed-line modernize/performance warnings. The generic namespace-aware XML check was invalid for Gac ez syntax; its failure record is retained and superseded by namespace-disabled well-formedness and actual resource compilation. Existing warnings are not
reclassified as clean analysis.
The primary correction's `integration-correction-tidy-01-attribution.json`
likewise records zero new changed-line modernize/performance warnings, not zero
existing translation-unit warnings.

The original two focused entries were consumed by A1/A2. Separate user approval
provided A3 (observation only) and A4 (evidence-based correction validation);
there was no additional CDB/native-diagnostic allowance. The original focused
budget is **2/2 consumed**, the separately authorized supplemental budget is
**2/2 consumed**, and the primary integration budget is **2/2 consumed** by
I1/I2. These allowances are non-transferable. Primary composition and the final
primary-source C++ gate passed with the source bindings recorded above; there
was no CDB run.

Acceptance is limited to the actual 120-DPI configuration and exercised Unicode,
provider syntax and lifecycle transitions. Near-edge popup placement, other DPI
scales/physical screens, combining-script/RTL input, physical keyboard/IME and
real clipboard were not validated. These accepted workflows do not close
EDIT-13 as a whole; inline assistance, markers, swatches and unmatched consumers
remain separate work.
