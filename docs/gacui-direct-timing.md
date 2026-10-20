# Gac direct timing commands

## Scope and shared behavior

This port closes EDIT-15's direct command-surface gap at baseline `7783b2dee`:

- `time/continuous/start` changes selected starts to preceding source-row ends.
- `time/continuous/end` changes selected ends to following source-row starts.
- `time/lead/both` invokes the existing lead-in and lead-out draft operations in
  that order, using the same options and Auto/Commit behavior as the individual
  direct commands.

The spelling is **continuous**, matching `src/command/time.cpp`; these are not
Timing Post-Processor adjacency commands. The Gac document adapter delegates
validation and endpoint calculation to `subtitle_timing_ops::IsAdjoinableSelection`
and `subtitle_timing_ops::AdjoinSelection`. No second adjacency algorithm is
introduced. Complete source order, including comments and collapsed/hidden rows,
controls neighboring endpoints; visible display order is not a timing model.

One selected row uses its outside predecessor/successor. A multi-row selection
must be contiguous in source order and changes only internal selected boundaries.
A complete source selection is also accepted. Missing neighbors, unchanged
endpoints and empty files do not create a document/history edit. Gapped selections
are refused before mutation. The shared wx operation can produce a reversed
interval when neighbors cross in time; the port preserves those exact endpoints
rather than silently normalizing or rejecting them.

The editor refuses incomplete/invalid input and blocked/loading owners. A valid
pending timing draft is committed before the direct adjoin operation, following
the existing scene-snap boundary. The draft commit and changed adjoin remain
separate Undo entries. A no-op adjoin does not manufacture another history entry.
Source identities, text, metadata, collapsed folds, active/selected rows and text
bookmarks survive the timing operation and its Undo/Redo.

Combined lead is deliberately not an all-selected-rows timing edit. It reuses the
existing active timing-unit draft path, including the active row when it is not
selected. With Auto/Commit disabled, both endpoint updates remain staged until
explicit commit. With Auto/Commit enabled, the sequential calls retain the wx
operation's existing per-endpoint commit boundaries; this port does not force a
new single-transaction policy. The existing endpoint clamping and audio readiness
rules are unchanged.

## Source lineage and root-owner boundary

This is missing direct Gac command integration, not an observed shared timing
algorithm defect. The shared operation already exists, extracted in
`9dd8cd6ac35d4fdd1538e722c62918f7d4eb6757` ("Split command session helpers for
subtitle ops"). Gac's local `AdjustTiming` and separate lead-in/out dispatch were
introduced in `dd245b37ace921bda1bc99cd8afff41833966be3` ("gacui: Complete live
dialogue timing and audio controls"). They are a Gac draft adapter, not the wx
`AudioTimingControllerDialogue::SetMarkers` implementation. The missing combined
lead/continuous menu and dispatch entries are corrected at that integration
boundary, without claiming that every audio timing mode has wx parity.

Bounded original source evidence is retained with the run artifacts as
`shared-helper-introduction.txt`, `gac-lead-introduction.txt` and
`red-source.patch`. Runtime failure evidence, if any, must be retained alongside
those sources and attributed separately; historical passing artifacts do not
validate the new integrated binary.

## Focused model checks

`tests/smoke/gacui_direct_timing_checks.cpp` is invoked by the existing Gac subtitle
document smoke runner after runtime initialization. It writes only relative
artifacts beneath the runner's artifact working directory.

| Requirement | Exact check |
| --- | --- |
| Hidden comment as source successor; multilingual text/actor metadata; identity, caret and row selection; one Undo/Redo; save/reopen with collapsed fold | `DocumentDirectTimingUsesHiddenSourceNeighborAndPreservesUnicodeHistorySave` |
| Contiguous multi-row start/end adjacency; unchanged outside boundaries; gapped refusal without dirty/revision/history mutation | `DocumentDirectTimingAdjoinsContiguousBlocksAndRefusesGappedSelection` |
| Reversed intervals retain the shared operation's exact endpoints and remain reversible | `DocumentDirectTimingPreservesSharedCrossingNeighborEndpoints` |
| First/last singleton no-ops; interior singleton predecessor; full source selection; empty-file guard | `DocumentDirectTimingHandlesSingletonEdgesFullSelectionAndEmptyFile` |

These checks were written before the corresponding adapter implementation, with
pre-implementation source retained. Actual compile/test results, source revision,
binary configuration and combined GUI acceptance are recorded by the integrating
run. The model checks alone do not establish menu reachability, native input,
multilingual rendering, staged-draft UI behavior, or process-restart persistence.

## Integrated validation

The [combined native acceptance](gacui-recombine-timing-workflow.md) records the
passing focused model checks, serial English/Chinese shared-document workflow,
Undo/Redo and same-profile Save/restart, retained failures and source/configuration
binding. It also states the untested platform, DPI, input and lead-option limits.
