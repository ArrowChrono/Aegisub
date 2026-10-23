# VIDEO-03, UI-07, UI-09 and VIDEO-04 mainline integration

## Current state and evidence boundary

The four tasks are committed and merged at `318324c18`. A new Windows x64
RelWithDebInfo build, complete C++ unit run, full-config static-analysis pass,
and one media plus one workspace GUI run completed against that merged tree.
Both GUI suites passed their complete ordered inventories. Independent artifact
review is complete with no reported issues; protected mainline changes have
been restored, and the source worktree directory and Git registration have
been removed. The restored local changes are outside the tested `318324c18`
tree; their restoration is not acceptance of that later dirty combination.

The new results are post-merge evidence, not a relabeling of old worktree runs.
They establish the declared focused Windows workflow, not dynamic memory-safety
coverage, resolution of the old unknown exception, or completion of the entire
migration ledger. `video/focus_seek` remains outside this batch.

## Atomic history

| Task | Commit | Delivered boundary |
| --- | --- | --- |
| VIDEO-03 | `7046386a6` | Four keyframe/subtitle-boundary navigation commands using shared navigation semantics. |
| UI-07 | `011f67b83` | Default Select Lines and Timing Post-Processor menu entries using existing command/dialog owners. |
| UI-09 | `932b0251a` | Shared Help URLs, five global Help commands and their default menu entries. |
| VIDEO-04 | `8e326c7ef` | Shared autoscroll option command, exact ordered provider cycling, and the final guard fixture. |
| Integration | `318324c18` | Merge of the four task commits onto mainline `04e71c799`. |

The task worktree was based on `e1764a000`. Its cumulative accepted checkpoints
were used to keep shared workspace, smoke, runner and documentation changes in
their owning task commits. Test-only candidate corrections are included in each
task's final commit rather than submitted as separate known-broken states. The
historical task documents retain their original failures and acceptance scopes.

## Fresh build and runtime setup

The independent build directory is `build-postmerge-four-tasks`, using Visual
Studio 18 2026, x64 and RelWithDebInfo. wx and Gac hosts, C++ tests, smoke tests,
CSRI and Gac Skia audio are enabled; the Gac automation trial is off. This is not
wx-free or cross-platform validation. Existing task build directories were not
reused for the new build.

The initial configure returned exit 0 but the runner interpolated two discovered
PowerShell paths into invalid cache path values. The original result and anomaly
record remain preserved. An explicitly authorized correction completed with
exit 0 in 31.027 seconds; it was not an automatic retry or a reason to report the
first configuration as valid merely because its process exited successfully.

The single fresh build completed in 1772.467 seconds, exit 0, without timeout or
automatic retry. All five requested targets have exact completion and binary
identity records:

- `Aegisub`
- `AegisubGac`
- `gtest-run`
- `gacui-media-commands-smoke`
- `gacui-workspace-smoke`

The mainline source runtime `ass.dll` was absent when configured, leaving
`ass_RUNTIME_LIBRARY` as `NOTFOUND`. The build therefore did not automatically
supply that runtime. Under explicit authorization, the verified accepted-source
runtime was staged into `build-postmerge-four-tasks/RelWithDebInfo/runtimes/ass.dll`
and preserved separately with the old evidence. CSRI/VSFilter and libass staging
have explicit receipts and post-validation identity checks. This runtime setup
is part of the tested configuration, not a claim that ordinary build packaging
has been repaired or now always includes every dependency. The original staging
failure is retained; no source/cache repair or rebuild is hidden in the receipt.

## New unit and static results

| Check | Actual merged-tree result |
| --- | --- |
| Complete C++ unit suite | One new run: 2,838 cases in 281 suites, 2,809 passed, 29 skipped, zero failed and zero disabled. This is not an inherited worktree result. |
| Full-config clang-tidy | All 11 translation units completed, exit 0, no timeout; total analysis time 656.949 seconds. |
| Added-line diagnostics | Zero new owned modernize/performance diagnostics and zero new owned analyzer diagnostics. |
| Retained findings | 140 readability diagnostics and seven pre-existing analyzer diagnostics remain; the run is not warning-clean. |

All retained analyzer traces were compared with their historical counterparts
using repository-prefix normalization, with an independent substantive review
of the matching paths. Path normalization distinguishes relocated source roots;
it is not warning suppression, proof of dynamic memory safety, or a repair of
those existing findings. Static diagnostic scope and the full-unit skipped cases
remain explicit in the retained reports.

## Two bounded post-merge GUI suites

Both suites used the same merged source/build configuration and new binaries,
but **separate processes and separate profiles**. Each suite has its own internal
workflow and state checks. Their success does not establish a shared session
spanning the two suites, cross-suite document/profile continuity, or a restart
persistence workflow.

| Suite | Actual result | JUnit test duration | Budget |
| --- | --- | --- | --- |
| `gacui_media_commands_smoke` | One CTest passed; all 35 exact ordered PASS markers and final `STATUS passed`. | 50.6274 seconds | 1 of 1 consumed |
| `gacui_workspace_smoke` | One CTest passed; all 64 exact ordered PASS markers and final `STATUS passed`. | 36.0177 seconds | 1 of 1 consumed |

Neither run timed out or retried. Both used a private desktop, with
`global_input=false`; these results do not describe interaction with the user's
ordinary desktop. The ordered inventories were read from retained raw results,
not inferred from truncated CTest output or from a count alone.

The new media suite includes the four VIDEO-03 navigation methods, three UI-09
Help markers and all three VIDEO-04 methods, including the corrected guard.
The new workspace suite includes the three UI-07 menu/owner/processor markers.
The earlier candidate04 failed guard and its 25 later NotRun methods remain
historical facts; they are not the result of these new passing runs.

The declared coverage still excludes actual wx GUI interaction, default-browser
navigation, non-Windows hosts, other locale/DPI configurations, real A/V device
synchronization, successful completion of that same pending-first-open operation
instead of cancellation, and the all-renderers-unavailable boundary. No dynamic
memory-safety acceptance or new diagnosis of the historical provider exception
is claimed. In particular, the earlier unsuccessful CDB capture did not acquire
the missing exception type or stack; later passing tests cannot supply them.

## Evidence locations and preserved history

New offline evidence is under `build-postmerge-four-tasks/artifacts/validation`:

- `configure-result.json`, `configure-pwsh-path-anomaly.json` and `configure-02-result.json`
- `build-01-result.json`, `build-01-target-completion.json` and the binary identity records
- `runtime-staging.json`, `runtime-staging-failure.json` and `runtime-staging-02.json`
- `unit-full.xml`, `unit-summary.json` and `unit-key-evidence.json`
- all 11 tidy run records, `tidy-summary.json` and `tidy-history-path-normalization-reviewed.json`
- `validation-summary.json` and `validation-completion.json`

New GUI protocol, identities, JUnit, ordered inventories and review records are
under `build-postmerge-four-tasks/artifacts/integration`. The two inventories
point to the complete raw run directories:

- `build-postmerge-four-tasks/artifacts/gacui-media-commands-50a97e8b8dfa44babce9dd38534f4157`
- `build-postmerge-four-tasks/artifacts/gacui-workspace-88b8421023a843f892c419950a517ee0`

Old source-worktree evidence has been preserved under
`build-postmerge-four-tasks/artifacts/source-worktree`, retaining original
relative prefixes such as `build-dir`, `build-ui09` and `build-video04`.
`repo-runtimes/ass.dll` preserves the explicitly staged runtime. Thus a historical
reference beginning with `build-video04/artifacts/...` can be located beneath
that archive root without rewriting the original JSON or paths inside it.
The old failed builds, native failures, dumps, CDB records, source/binary
snapshots and exhausted budgets are retained. Old budgets were not reset or
converted into the new post-merge allowances.

Task contract and historical evidence:

- [VIDEO-03 navigation](gacui-video-navigation.md)
- [UI-07 default tool menus](gacui-default-tool-menus.md)
- [UI-09 Help and VIDEO-04 options](gacui-media-commands.md)
- [Current migration ledger](gacui-migration-ledger.md)

## Completed closeout and restored-work boundary

Independent artifact review completed in `integration/independent-gui-review.json`
with `issues=[]`. It checked VIDEO-03's 59 navigation observation pairs, UI-09,
VIDEO-04's five RGBA captures, 36 step records and nine stage records,
and UI-07. A representative provider BMP from this run was also visually inspected. This
review supports the declared artifacts and workflow; it does not add dynamic
memory-safety coverage or supply the old exception's missing type and stack.

All eight protected tracked files were restored. Seven matched their independent
three-way reconstruction exactly. The media smoke file's sole conflict was
resolved by preserving both sides: the menu inventory is the union of 96 base
entries, two UI-07 entries and two Close/Exit entries, totaling 100, with both
sides' assertions retained. Eight original untracked files remained in place and
matched their saved copies byte-for-byte; the index was empty at the restoration check. These restored
changes were not part of the built and tested `318324c18` tree. The results above
must not be extended to that untested dirty combination. Restoration evidence is
retained in `integration/main-dirty-restore-conflict.json` and
`integration/main-dirty-restored.json`.

The source worktree's directory and Git worktree registration were both removed.
The branch `agent/gac-video03-navigation` remains available. The managed archive
request returned only queued status and was not confirmed, so no recoverable
managed snapshot is claimed. Cleanup instead completed through Git and native
PowerShell filesystem handling, including Windows long paths and the intentionally
denied-access test fixture. Accepted source recovery rests on the merged commit
history and retained branch, not an unconfirmed managed archive.

Both initial cleanup failures remain in `integration/worktree-cleanup-attempt01.json`
and `integration/worktree-cleanup-attempt02.json`. The completed result and fixture
ACL handling are recorded in `integration/worktree-cleanup.json` and
`integration/worktree-fixture-acl-cleanup.json`. These filenames are relative to
`build-postmerge-four-tasks/artifacts`. The complete ignored evidence tree and
runtime were copied out before removal and remain under `artifacts/source-worktree`
within the same build directory, including the original relative prefixes and
`repo-runtimes/ass.dll`. No historical failure, dump, result JSON or exhausted
budget was deleted or rewritten as part of the cleanup.
