# Gac Recombine

## Scope and shared ownership

This work starts from `7783b2dee` and completes the Recombine consumer of
EDIT-06. It is not a new subtitle recombination engine. The core
`subtitle_edit_ops::RecombineSelection` operation remains the single algorithm
used by wx and Gac; its extraction was introduced by `8bf2bbeb7`.

The Gac structural command batch `b56552069` supplied all four Join modes but
explicitly left Recombine separate. At the baseline, the migration ledger
therefore records an integration gap rather than an observed regression in the
shared algorithm. No exp-first core bug repair is implied by adding this
consumer.

The document owns source dialogue objects, selection, folding, history and
publication. `SubtitleDocument::RecombineSelectedLines` prepares detached copies
of only the selected source rows and invokes the shared operation on those
copies. Detached-copy preparation and shared-algorithm failures precede document mutation. Source
objects retain their identities and metadata; only shared text/timing results
are transferred, and only rows named by the shared removal result are unlinked.
Removed objects stay owned through history capture and synchronous host
notifications. The host owns command availability, the edit draft and the
existing XML/menu binding. There is no parallel history or fold implementation.

## Behavioral contract

- Fewer than two selected source rows is a no-op. Hidden rows are source rows,
  not an excuse to reduce the selected set to the display projection.
- Shared edge trimming, duplicate removal, prefix/suffix removal and time-range
  expansion are used without imposing a second Gac-only interpretation.
- A genuine unchanged multi-row result does not create history, advance either
  content revision, dirty a saved document or erase an existing redo branch.
- Surviving selected identities remain selected in source order. A surviving
  active selected row stays active; otherwise the first surviving selected
  source row becomes active. The shared operation always leaves a survivor;
  violation is an invariant failure, not a silently synthesized replacement.
- A changed active identity or active body clears its stale caret. An unchanged
  active body retains the exact UTF-16 text bookmark even if its times change.
- One document history transaction records all text/time/removal effects and
  the surviving selection. Existing fold repair runs before the history
  snapshot, and the current active row is made visible by its existing owner.
- The command follows Join's structural draft policy. Invalid timing blocks it;
  a successful structural mutation discards a valid pending timing draft rather
  than committing that draft as an implicit extra transaction. A workflow that
  needs the draft must commit it explicitly first. Live committed body text is
  the input, not stale editor text.

## Focused model evidence

The checks are defined before the document implementation in
`tests/smoke/gacui_recombine_checks.cpp`; the integrator calls
`RunRecombineModelChecks` from the existing document smoke target.

| Requirement | Exact check |
| --- | --- |
| Absent, empty and singleton rejection; unrelated multi-selection preserves revisions, selection, bookmark and a clean redo branch | `RecombineAbsentEmptySingletonAndNoOpPreserveHistory` |
| Noncontiguous hidden selected duplicates and an empty line, multilingual content, untouched metadata and IDs, one synchronous publication, Undo/Redo, saved checkpoint and collapsed-fold Save/reload | `RecombineHiddenNoncontiguousSelectionUndoRedoAndSaveReload` |
| Removed active identity and caret restoration through Undo/Redo; suffix removal without row deletion retains an unchanged active body's bookmark while expanding timing | `RecombineActiveRemovalAndSuffixPreserveIdentityAndBookmarks` |

Pre-implementation source and baseline metadata are retained under
`build-recombine/artifacts/red-source.patch` and `red-source.json` in the
feature worktree. These source records are not a passing runtime result.
The integration worktree retains the compiler-red result, final build, static
analysis and runtime reports separately.

## Acceptance status and limits

Implementation and test sources alone do not certify the GUI workflow. The
integrator owns serialized AutomationService/native-window acceptance and its
raw artifacts, including the real-entry Recombine/direct-time composition,
multilingual content/UI, hidden-row selection, timing/body draft boundaries,
Undo/Redo, Save, process shutdown and same-profile restart.

The final integration documentation must bind acceptance to actual source,
binary and configuration, retain failed runs and root-cause evidence, and
report untested platforms/scales/configurations. Model Save/reload is not a
substitute for process restart, and a compile pass is not a model or GUI pass.


## Integrated validation

The [combined native acceptance](gacui-recombine-timing-workflow.md) records the
passing focused model checks, serial English/Chinese shared-document workflow,
Undo/Redo and same-profile Save/restart, retained failures and source/configuration
binding. It also states the untested platform, DPI, input and lead-option limits.
