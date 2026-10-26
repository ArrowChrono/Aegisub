# LUA-05 Recovery failure-boundary follow-up

## Status and scope

The shared Windows native-path defect was reproduced and repaired **exp-first**,
then imported into Gac. Focused R2 passed all six cases, including actual recovery,
rebuilt typed Export, normal Save As, every-change persistence and same-profile
restart. The separate post-repair integration composition is **pending**.
This does not unconditionally close LUA-05 or any cross-platform/release gate.

Historical A1/A2 remain failed with their original **2/2** budget exhausted;
see [the retained batch record](gacui-lua05-recovery-acceptance.md). A new user
allowance authorized two directed follow-ups and one post-repair composition.
R1/R2 used the unchanged stricter **300-second business + 20-second cleanup /
325-second supervisor** bounds. `diag-run1` and `diag-run2` have the same length
as `focused-2`; paths were not shortened to evade the failure.

## Root cause and exp-first repair

R1 ran current Gac source `8c303998d`, not the old `9c211b2ac` product. Its
same-PID/main-owner error modal was read through the existing isolated UIA
`Read`, with native inventory, actual DPI and before/after identity retained.
The original dirty prompt closed after verified No/Discard ID 7, but a new
owned error modal said **`File not found:`** and named exactly the selected
periodic copy. That 262-UTF-16-unit path still existed and contained the complete
2550-byte independent ASS oracle. Capture/UIA/staging errors were null, identity
was preserved and the diagnostic sent no input. No native error number was
invented from another API's last-error state.

Root then reproduced four failing public-operation tests on the unchanged exp
baseline `7b2737f28` and inspected the actual executable with CDB:

- Mapping `CreateFileW` on an existing 260-unit Unicode source returned an
  invalid handle and actual `GetLastError` **3 / ERROR_PATH_NOT_FOUND**.
- `CopyFileW` returned error 3 for a 260-unit destination with an existing parent;
  raw `GetFileAttributesW` access checks also failed on the existing long source.
- The first repair candidate passed 62/63 targeted cases. Its remaining copy
  failure was retained and debugged: `CreateDirectory -> Copy` produced error 3
  for an existing 300-unit parent and relative destination. The final repair
  therefore covers parent preparation/access as well as the final native calls.

The unadapted mapping call dates to `3222275750`, access APIs to `f75b29425`,
and Copy including parent preparation to `2db687cc3`. The earlier stream/metadata
adaptation `fe1c356c5` did not cover these operations. The final repair uses the
existing `NativePath` adapter at the Windows boundaries; mapping ownership/flags,
empty-path failures, access checks and copy overwrite semantics are retained.
No filename, manifest, registry, serializer or dirty-policy workaround is used.

- exp repair: `043e624f531588cd4a44838c610a2a8edfe0c2c7`
- Gac import: `316a1dc1a6aa3ade7f74bf376ead48e1f02bc347`

Their four changed files were compared and are identical. The exp commit receipt
binds the validated tree `daf4f2a1b9eab1ea032feb72bbb1b2d355b9a6aa` to the committed
tree; no post-commit rerun is claimed. Final targeted results were **63/63 passed**;
full `test-aegisub` results were **2864 cases: 2862 passed, 2 skipped, 0 failed,
0 disabled**. Four changed C++ files received independent-database clang-tidy
checks with no new main-file modernize/performance diagnostics; other warnings
remain recorded.

Relative to the **exp checkout**, evidence is in
`build-dir/artifacts/recovery-longpath`: `red-summary.json`/XML, `cdb-mapping`,
`cdb-copy`, `green-targeted-summary.json`/XML (retained 62/63 failure),
`cdb-parent`, `final-targeted-summary.json`/XML, `final-full-unit-summary.json`/XML,
`tidy/summary.json` and `commit-receipt.json`. CDB folders retain evidence, raw
server logs, requests and closeout. The four regression cases are:

- `lagi_io.read_file_mapping_reads_long_windows_paths`
- `lagi_io.temp_file_mapping_writes_and_removes_long_windows_paths`
- `lagi_io.copy_long_windows_paths_preserves_bytes_and_overwrites`
- `lagi_io.long_windows_copy_failures_preserve_destination_and_error_types`

## Retained attempts and test-oracle corrections

| Attempt | Actual outcome |
| --- | --- |
| Historical A1 | Failed before any recovery case; native filename-control guard cause remains unknown. No DPI receipt. |
| Historical A2 | Failed after three of six checkpoints; later error modal text was unavailable. Actual Export DPI 120. |
| R1 | Failed after the same three checkpoints; 27,655 ms business + 173 ms cleanup. Captured actual `File not found` text and intact source. Actual DPI 120; cleanup was not a normal lifecycle. |
| R2 | Six of six passed; 37,965 ms business + 1 ms cleanup. Two normal zero-exit lifetimes; actual DPI 120. |

Before R2, review corrected a test-only publication-order risk: disabling the
periodic timer late does not drain an already-started writer. The scenario now
uses real Preferences to disable periodic scheduling immediately after the first
complete-copy/same-revision receipt, before history/recovery/composition edits.
The first worker has published its bytes; busy/last-saved gating and timer
generation invalidation prevent a further same-revision write. Full pending
owner/document/ASS and the complete accepted profile are checked across the
transaction. The strict later copy-directory equality remains unchanged;
no sleep, retry, ignored file or product observation seam was added.

Save As uses `Block-SaveState`. Every-change publication checks pin the target,
source/grid/row identities, full ASS, active/selected rows, committed revision,
bookmark, history and no-draft state. A dirty first observation uses the strict
save-checkpoint oracle; an already-clean first observation requires complete
stable document/ASS state. `Numeric-Content` protects the first body input's
owner and unrelated metadata; restart already uses `Numeric-Step` for that
boundary. No global helper assertion was weakened.

## Focused R2 acceptance

A safely carried its own drafts to `agent/gac-lua05-recovery-acceptance` at
`316a1dc1a`, without stash/reset. Its existing configuration remained Windows
x64 / RelWithDebInfo, Gac ON, wx OFF, test OFF, smoke ON, automation trial ON.
`AegisubGac` rebuilt with exit 0 in 11,237 ms under a fixed 1200-second bound.
Source, five PowerShell files, EXE and PE/PDB association were frozen before R2.

R1 executable SHA-256:
`A4276E0D5913BB05EC3018D18C782276A52126ABAF191F7407FBE2FC7EAA1A64`.
R2 executable SHA-256:
`10FADBDAC2D0E0E2DBCD0D56A2A3E2FBF235845E0224D2DECAEBDC8295D6746A`.

The historical R2 command, executed exactly once from that checkout root, was:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-dir/RelWithDebInfo/AegisubGac.exe `
  -ArtifactsRoot build-dir/artifacts/lua05/diag-run2 `
  -Port 8946 -EndpointBatch recovery
```

The selected copy remained **262 UTF-16 code units**. Its normally generated
original backup was **271**, existed, and matched the full 2550-byte source.
Both SHA-256 values were
`07D76D86D8FBEA49681860E6FCFB92DB6EC3D65529767D605C1B265ABBF6C936`.

| Requirement | Evidence |
| --- | --- |
| Accepted Unicode/protected trailing spaces and typed parameters; unchanged settings-only owner/original bytes | `EntrySettingsOnlyPreservesCleanOwnerAndOriginalCopy` |
| Real content commits generate complete periodic copy; pending draft and owner remain | `EntrySettingsPeriodicWriterPreservesCommittedAssAndPendingDraft` |
| Actual picker/dirty cancellation, old-owner Undo/Redo payload and restored draft | `EntrySettingsRecoveryPickerAndDirtyCancelPreserveOwner` |
| Actual selected long-path copy, new clean owner/history/drafts, full metadata and real rebuilt Export execution | `EntrySettingsRecoveryAdoptsActualCopyAndReexecutesTypedExport` |
| Save As, real every-change output, owner/history preservation and first-phase copy-directory equality | `EntrySettingsEveryChangeWritesChosenTargetAndPreservesSourceCopies` |
| Same-profile restart without reseed, rebuilt Export, continued numeric edit and two normal lifetimes | `EntrySettingsRecoverySameProfileRestartContinuesEditing` |

The supervisor exited 0 in 38,559 ms without timeout. Both application lifetimes
exited 0. The UIA client completed exactly two requests, exited 0, drained output
and was not aborted. All three actual Export jobs observed busy→idle, `exported`
and exact process/source/dialog ownership; all owner/chooser DPI pairs were 120.
The frozen source/scripts/binary did not change during execution.

Both every-change first observations were **already saved** (revision 58→58 and
2→2). The dirty-first publication-helper branch was **not exercised**. Compare
intermediate output to its retained observed snapshot, not the disk file after
the later numeric edit: first every-change output matched SHA-256
`4AD2CDA9109BF32EC3800ED46CA7AB9FF079C4559609D0F1A4FC4B515337C879`,
and final restart output matched
`4ED22EFBA22CC509434E106AC6C0232AD0D841D4A9003F3146C2AE4F921D93EA`.

Complete copy-directory equality applies **only to the first every-change
phase**. Normal restart legitimately adds the `recovered-working` original
backup from the pre-restart saved file; final directory-wide absence of new
files is not claimed. Final subset preservation covers the initial source,
its original backup and the selected periodic copy. Complete final saved bytes,
config and hotkeys matched; no reseed or crash-writer execution occurred.

## Evidence and remaining boundary

Relative to the **A checkout**, receipts are in `build-dir/artifacts/lua05`:

- `followup/budget.json`, build-result/log files, `freeze-r1.json`,
  `r1-binary-pdb.json`, `freeze-r2.json`, `r2-pe-headers.txt`, the diagnostic and
  oracle diffs, `r1-evidence-summary.json`, `r2-evidence-summary.json` and process
  audits (all under `followup/`).
- `diag-run1/gacui-entry-persistence-c210b53962864029aa42dac69419cab9-profile Ω space/`:
  failed result/supervisor, `settings-copy-discard-post-choice-modal.json` and
  `settings-copy-discard-post-choice-owned-1.json` with invocation/ack.
- `diag-run2/gacui-entry-persistence-1b5cf4da0ee94e1d94c63432b35672d1-profile Ω space/`:
  six case receipts, original Controls/native input/images, Export job/gate/map
  receipts, actual/expected ASS and observed writer snapshots,
  `settings-periodic-disabled.json`, save/publication state, lifetimes,
  owned-close/UIA receipts, result and supervisor.

The shared native-path defect is located and repaired, and focused recovery is
accepted in the stated configuration. A1's independent native filename-control
failure remains unexplained; later absence does not establish its repair.
Historical A1/A2 remain **2/2 used**; new directed R1/R2 are **2/2 used**.
The post-repair integration composition is **0/1, pending**, not replaced by R2.
Its `recovery-composition` selector adds
`EntrySettingsRecoveredNumericHistoryPreservesExportMetadata` via a real mouse
spinner step and Undo/Redo on the recovered owner before the same save/restart
chain; only root may authorize that one run on integrated source/binary.

Settings-only dirty/autosave remains a product decision. Save-enabled was not
exposed by that snapshot and stays null, not false. Global codec, unknown-filter
payload and macro persistence were not changed. Crash writer, other platforms/
DPI, physical keyboard/IME/clipboard, media-reference relocation and unconditional
LUA-05/release acceptance remain outside this focused result.
