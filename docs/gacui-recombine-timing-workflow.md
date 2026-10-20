# Recombine and direct timing composition

## Delivered scope and ownership

This batch starts at `7783b2dee`. Two independent feature worktrees developed
Recombine and direct timing in parallel. One integrator owned the shared editor
entry points, localized workspace XML, CMake and observation wiring. All native
GUI runs were serialized; neither feature worker launched a competing GUI.

- `edit/line/recombine` delegates to the existing shared
  `subtitle_edit_ops::RecombineSelection`, extracted in `8bf2bbeb7`. The earlier
  structural batch `b56552069` explicitly left this frontend integration out.
- `time/continuous/{start,end}` delegates to the shared selection validator and
  `subtitle_timing_ops::AdjoinSelection`, extracted in `9dd8cd6ac`. Hidden and
  comment rows are source neighbors, not skipped display rows.
- `time/lead/both` invokes the existing Gac lead-in and lead-out adjustment path
  sequentially. It retains the AudioReady prerequisite and active-marker draft
  behavior of the single-lead routes introduced in `dd245b37a`; it is not a new
  timing engine or a claim of complete karaoke-controller parity.

The worktrees retain their independent atomic feature commits:
`agent/gac-recombine` at `f5c39dbfc` and `agent/gac-direct-timing` at
`fa815fb19`. Both include the isolated native-menu oracle prerequisite
`7e4147b1a`; the integration branch records that same prerequisite as
`88e1fe085`. The final integration commit preserves the accepted combined source
and owns the shared wiring and composition evidence, without rewriting either
feature branch.

The [Recombine contract](gacui-recombine.md) and
[direct timing contract](gacui-direct-timing.md) describe the adapters and seven
focused model checks. The operations use the existing history and fold-repair
owners, not a second document model, history stack or fold implementation.

## Transaction and selection boundaries

Recombine prepares detached selected-row copies before publishing the shared
algorithm's surviving text/times and deletion set. Surviving source IDs and
unrelated ASS fields remain owned by the original rows. Removed rows remain
alive through synchronous commit observers. A removed active row selects a
survivor; a shortened surviving active body clears its caret. An unchanged body
retains its bookmark. Genuine no-ops preserve history and an existing redo branch.

Direct adjacency preserves source selection, active identity, live anchor and
text bookmark. A valid pending timing draft commits before the command, with a
separate Undo boundary; invalid or incomplete input is refused. Crossing
neighbors retain the shared algorithm's exact endpoints, including reversed
intervals, rather than introducing Gac-only normalization. Source-edge and
already-adjacent no-ops create no content history.

Recombine retains the established structural-edit draft policy. This workflow
explicitly commits timing before structural mutation rather than claiming an
implicit structural Apply. Lead-both is tested with `Audio/Auto/Commit=false`:
the active-only draft is observable before an explicit native field commit,
including the zero-start clamp. The non-active selected row is unchanged.

History restores its stored active/selected bookmark. Live source selection
updates that current bookmark; therefore Redo after selecting row zero and
saving returns to row zero, not an older command's row two. This is not a new
independent selection-history feature.

## Real combined workflow

CTest registration: `gacui_entry_recombine_timing_http_smoke`.

The ordinary `AegisubGac` entry runs on an owned inactive desktop with
AutomationService/native control input. One 64-row multilingual ASS includes
comments, distinct complete metadata, foreign extradata, an attachment, a
collapsed fold, an expanded fold and offscreen rows. Expected full events,
folds, identities and timing are independently specified. Every checkpoint
compares complete source data and native grid/editor observations, not only
counts or command availability.

The first English process performs the operations consecutively in the same
document/profile, saves normally and exits normally. Only the profile language
changes before a fresh Chinese process reopens the same saved document, checks
clean history and unique process-local identities, then continues Recombine,
timing, Unicode editing, Undo/Redo and Save. Both processes open real blank audio
through the localized default Audio menu; accepted audio has a fresh generation
and the exact silence pseudo-reference. Opening audio leaves source/history
unchanged; its project reference is written at the normal Save boundary.

Exact ordered cases:

1. `EntryRecombineTimingInitialMultilingualFoldedCompleteSource`
2. `EntryRecombineTimingSelectionArityAndInvalidDraftGuards`
3. `EntryRecombineTimingNativeUnicodeTextBookmarkUndoRedo`
4. `EntryRecombineTimingHiddenSourceRecombinePreservesIdsMetadataFolds`
5. `EntryRecombineTimingContinuousStartIncludesHiddenRowsAndHistory`
6. `EntryRecombineTimingLeadBothNoncontiguousClampAndHistory`
7. `EntryRecombineTimingContinuousEndIncludesHiddenRowsAndHistory`
8. `EntryRecombineTimingExplicitDraftCommitHasSeparateCommandUndoBoundary`
9. `EntryRecombineTimingPendingDraftCommandCommitsInTwoUndoBoundaries`
10. `EntryRecombineTimingSurvivingChangedBodyResetsBookmarkAndUndoRestoresIt`
11. `EntryRecombineTimingNoopCreatesNoContentHistory`
12. `EntryRecombineTimingNormalSavePreservesCompleteAssCheckpoint`
13. `EntryRecombineTimingChineseFreshProcessReopensSavedSourceCleanHistory`
14. `EntryRecombineTimingChineseMenusContinueRecombineAndTiming`
15. `EntryRecombineTimingReopenedUnicodeUndoRedoSaveAndBothNormalExits`

The shortened-active-body case checks native and document bookmarks before,
after, Undo and Redo. The other Unicode cases prove text Undo/Redo and the
post-edit bookmark; they do not independently assert every post-text-history
caret position.

Run from the repository root using an already configured trial-enabled build:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo --target AegisubGac --parallel
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo -R '^gacui_entry_recombine_timing_http_smoke$' --output-on-failure
```

The worker has an immutable 600-second deadline, the supervisor 610 seconds and
CTest 625 seconds. Each audio open has a separate non-resetting 45-second job
deadline inside that scenario deadline. Repeated submenu input uses the existing
named same-popup leaf transit, verifies complete source/document non-mutation
and native window/process/DPI/client allocation identity, then hovers the
parent. No coordinate offset, tolerance, fallback retry or extended wait is used.

## Retained results and root causes

Raw evidence is retained under
`build-gacui/artifacts/recombine-timing-20261020`. `acceptance.json` indexes the
source commits, actual configurations, final reports and a small set of key
binary/result fingerprints. No failure was removed or counted as a pass.

The native result binds to the executable fingerprint in both final spawn
receipts. A subsequent incremental build recompiled only `version.cpp` and
relinked the executable with the generated build timestamp; the accepted
implementation, test and CMake sources remain unchanged. The index records the
tested fingerprint separately from the current binary fingerprint, not as an
exact match. The original tested executable was superseded and not archived;
the relinked binary was build-verified, not given a fifth native scenario run.

| Receipt | Actual result and interpretation |
| --- | --- |
| `baseline*.xml`, `baseline*.log` | Existing document/editor/media executables passed, but the media executable was subsequently shown to be stale relative to the current source inventory. These are not new-feature acceptance. |
| `model-red-build.log` | Actual test-first compiler failure: the baseline has no Recombine or direct-adjacency document API. |
| `entry-baseline.log` | New supervisor validation was initially placed before launch; failed without launching the application. Retained harness-wiring error, not a product baseline. |
| `entry-baseline-native`, `entry-integrated-first` | Both stop after the initial full-source case because the new scene read a nonexistent command container. The established producer/helper field is `fold_commands`. The integrated raw state already contains all four correctly registered commands. These runs do not prove missing product commands. |
| `model-editor-media.xml` | Recombine and the first three direct-timing checks pass. The edge no-op test incorrectly compared observation revision from before a selection change; its oracle now captures after selection and also pins committed revision, exact times, selection and clean history. Media inventory omitted the new Timing-owned media leaf. |
| `model-editor-media-corrected.xml` | Document and editor pass; media exposes an existing stale exact editor inventory. |
| `model-editor-media-final.xml` | Document, editor and the previous 15-case real-entry structural workflow pass; media reaches the existing stale disabled-placeholder inventory. |
| `media-inventory-lineage.json`, `disabled-inventory-lineage.json`, original native layout TSVs | `a69b80fc5` added eight editor bindings while the test retained 51; `b56552069` added seven more and removed three placeholders; `10ce06ddc` added one binding. Baseline source has 67 bindings and four placeholders, not the stale executable's 51/seven. This batch adds three bindings. The corrected regression pins 70 and the exact four remaining File placeholders, retains disabled-input non-mutation assertions, and recognizes each leaf's actual editor/media owner. These are Gac-specific regression-oracle defects, not shared wx algorithm defects. |
| `media-directed.xml` | Corrected media regression passes. All three preceding failed runs remain. After the original three-run cap exposed the existing defects, a separately declared two-run directed diagnostic cap retained the cumulative count; only one directed run was needed. No success counter was reset. |
| `entry-integrated-second` | Eleven exact cases pass. Saved-command Redo correctly restores the live row-zero bookmark; the scene expected obsolete row two. Raw snapshots and `ApplySelection` establish the oracle correction without changing product behavior. |
| `entry-integrated-final` | All 15 exact cases and five default menu routes pass in 73.992 seconds. Two distinct owned processes exit normally with integer code zero. Complete saved/reopened source, Chinese continuation, final disk and profile receipts are retained. This is the fourth native attempt, not a fresh retry budget. |
| `full-cpp.xml`, `full-cpp-result.json` | `test-aegisub` exits zero: 2,936 tests, 2,914 passed, 22 explicit configuration/platform/runtime/renderer skips and no failures. Skips are not passes. |
| `tidy-*.log`, `tidy-owned-summary.json` | Separate Ninja/MSVC compile database; all ten changed C++ translation units and the real entry TU parse. Added owned lines have no new modernize/performance diagnostics. Original environment/include-path failures and the corrected designated-initializer diagnostic remain retained; existing header/full-TU warnings remain nonblocking. |

The native attempt budget includes the unusable baseline and integrated harness
failures. No additional full native attempt was made after the final pass.
Independent production review found no actionable correctness issue. The
independent test review identified the shortened-active-body coverage gap and
producer/consumer schema mismatches; the native witness and actual Start-editor
observation close those gaps. Main-agent image inspection also checked the
English folded result and Chinese continued-edit/save captures.

## Explicit limits

Accepted configuration is Windows x64 / RelWithDebInfo / 125% scaling, English
and Simplified Chinese UI with multilingual source content and blank audio.
Other platforms, scales, locales, real IME, physical OS-hover behavior, external
clipboard applications, real decoder/device output and the auto-commit-true
lead matrix are not certified by this workflow. The existing lead adjustment is
reused, but that is not evidence for those unexecuted configurations. This batch
does not supply cursor/frame/karaoke splitting, full karaoke timing units,
independent selection history or the deferred native text editor.
