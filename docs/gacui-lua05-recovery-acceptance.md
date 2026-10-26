# LUA-05 accepted Export settings through real recovery

## Scope and current boundary

This batch starts from product `9c211b2acf69a0421294f21e4ec2bad420debd02`.
It addresses a missing acceptance path, not a presumed serializer defect. No
production C++ change, settings-only dirty policy, history policy, autosave
schedule, global codec, unknown-filter payload, macro persistence or
GenerateConfigDialog implementation is included.

The existing ordinary Export → ASS Save/Save As → restart acceptance remains
separate. A pass here would cover only the named recovery route and would not
unconditionally close LUA-05 or broaden Windows/DPI/release acceptance.

## Current source ownership

- `ExportDialog::Accept` persists selected automation settings only after the
  real export worker succeeds; `EditorWindow::ShowExport` hands them to
  `SubtitleDocument::SetAutomationSettings`. That setter changes project
  properties, not committed revision/history/dirty state.
- `CreateSaveSnapshot` copies the document and its project metadata.
  `PeriodicAutosave::Tick` requires a modified document and a new committed
  revision, writes `.AUTOSAVE.ass`, and enables project metadata in its writer.
- `SaveEveryChange::Queue` uses the same save snapshot but writes the **current
  document target**, not a new periodic recovery copy. Its publication marks
  the written history revision saved. These two writer categories are not
  interchangeable.
- Recovery discovery and its picker precede dirty replacement. Acceptance uses
  the selected actual path through ordinary loading and creates a new document
  owner; it does not infer the original file or silently overwrite it.
- Original-byte backups predate later accepted parameters and must retain their
  actual original bytes. Crash-format fixtures and crash-writer execution are
  outside this batch.

The existing persistence repair is `a83fcaa92`; its shared metadata-channel
root cause is documented separately in
[Lua Export settings persistence](../.github/Memories/lua-export-settings-persistence.md).
Writer provenance is `43d8a6f5b` (periodic) and `dc3dc356c` (every change), not
identified introducing commits for a new product bug.

## Repeatable bounded scenario

The following command describes the retained **unaccepted A candidate checkout**,
not a committed integration test. The complete four-file candidate patch is
`build-dir/artifacts/lua05/candidate-complete-tests.diff`; the new scenario is
also retained separately with a hash in `candidate-delivery.json`. Applying that
patch to another isolated checkout requires deliberate follow-up. The two-run
budget is exhausted; this reproduction command is not authorization for a third
run. Use only the executable built and identified in that candidate checkout:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-dir/RelWithDebInfo/AegisubGac.exe `
  -ArtifactsRoot build-dir/artifacts/lua05/focused-1 `
  -Port 8946 -EndpointBatch recovery
```

The optional `recovery-composition` mode adds recovered-document NumericSpinner
mouse input and exact Undo/Redo plus Export-map invariants. It remains an unrun
candidate and was excluded from this batch's integration acceptance after the
focused failures; it cannot be used as an additional retry.

Each invocation fixes 300 seconds of business time, 20 seconds of cleanup and a
325-second supervisor bound. All native/UI/job waits share the original watch.
The batch allows at most two focused A invocations; unchanged retries are not
used. The candidate requires two normal application lifetimes with one profile and no
reseed; neither failed execution completed those lifetimes. Source, executable and relevant test-file identities are frozen before
each actual invocation.

| Requirement | Evidence |
| --- | --- |
| Unicode, protected trailing spaces and typed accepted Export values; unchanged settings-only owner and original backup | A2 checkpoint completed: `EntrySettingsOnlyPreservesCleanOwnerAndOriginalCopy` |
| Real content commits schedule a complete periodic copy; preserve all observed candidate versions and pending timing draft | A2 checkpoint completed: `EntrySettingsPeriodicWriterPreservesCommittedAssAndPendingDraft` |
| Real picker cancel and selected-copy dirty Cancel; original-owner Undo/Redo payload and rebuilt identical draft | A2 checkpoint completed: `EntrySettingsRecoveryPickerAndDirtyCancelPreserveOwner` |
| Actual selected copy path, new clean owner/history/drafts, complete ASS metadata and rebuilt real typed Export re-execution | Not completed / unrun: `EntrySettingsRecoveryAdoptsActualCopyAndReexecutesTypedExport` |
| Normal Save As then real every-change target write, original/source/copy preservation and small copy-directory inventory | Not completed / unrun: `EntrySettingsEveryChangeWritesChosenTargetAndPreservesSourceCopies` |
| Normal close, same-profile saved-path restart, reconstructed Export, continued numeric editing and actual every-change persistence | Not completed / unrun: `EntrySettingsRecoverySameProfileRestartContinuesEditing` |
| Integration-only recovered numeric edit and exact Undo/Redo preserve Export metadata | Not completed / unrun: `EntrySettingsRecoveredNumericHistoryPreservesExportMetadata` |

The first periodic receipt remains associated with its original unique content
and committed revision. Original-owner Undo/Redo later restores equal content;
that does **not** constitute evidence of a new writer. The scenario continues
to select the already verified actual copy and records the later live revision
separately without relabeling the old receipt.

## Delivery status: not accepted

The two focused allowances are exhausted. The workline is **partially exercised,
not accepted**: A1 failed before any case, and A2 completed three of six cases
before a separate native error modal blocked recovery confirmation. Neither
normal-save/restart nor recovered typed-form re-execution was reached. The
candidate scenario and diagnostic helper edits remain uncommitted in the
isolated A worktree; they are not an accepted production or integration change.
Only this evidence document is proposed for the formal integration history.

## Executed evidence

The A checkout uses Windows x64, `RelWithDebInfo`, Gac host ON, wx host OFF,
automation trial ON, smoke ON and unit tests OFF. Existing CMake explicitly
requires wx for the full unit-test target; the root integration configuration
owns the full C++ run. No changed C++ unit requires a new clang-tidy run here.
Optional media runtimes are not asserted present.

- Configure 1 failed for missing ignored dependency headers; configure 2 exposed
  the preset's wx-only Skia-host flags with wx OFF; configure 3 exposed the
  existing WITH_TEST/wx requirement. All logs are retained. Configure 4 succeeded
  with those new-checkout settings made explicit; the original checkout was not
  modified.
- `AegisubGac` build 1 completed with exit 0. The executable SHA-256 is
  `523A658339C991DED6A71C6EEFD98B5D46854A99D6B912D3380DB560961DAF0B`.
- PowerShell parsing and transitive helper resolution passed: 130 commands,
  no missing commands. This is static preflight, not GUI acceptance.
- **Focused 1 failed**, before any of six case completions, at the first real
  Export filename chooser. Business elapsed 8,217 ms, cleanup 127 ms, supervisor
  exited failed without a timeout. The recorded process was subsequently absent;
  its exit was not accepted as a normal lifecycle. This attempt did not persist
  a DPI receipt, so its actual DPI remains unverified.

Focused 1 artifacts are under
`build-dir/artifacts/lua05/focused-1/gacui-entry-persistence-71560eba794c4e5dad48eae82bb43e6d-profile Ω space`.
The central receipts are `result.json`, `supervisor.json`,
`recovery-initial-picker.json`, `failure-startup-native.json` and
`failure-script-stack.txt`. Parent-directory `freeze-focused-1.json` and
`focused-1-process-audit.json` bind executable/test identity and the later
process observation. Original failures are never replaced by a later result.

### Focused 2: partial execution, failed confirmation

The second and final A invocation used the identical executable and only the
reviewed diagnostic additions. It failed after 27,550 ms of business time and
150 ms cleanup; the supervisor exited failed without timeout. Actual Export
owner and chooser DPI receipts both report **120 DPI**. The recorded application
process was absent after cleanup; it was not a normal accepted lifecycle.

Completed A2 case receipts, before the final failure:

1. `EntrySettingsOnlyPreservesCleanOwnerAndOriginalCopy`: real accepted Unicode,
   protected two-space suffix and integer/decimal/bool parameters were executed;
   clean owner/history and exact original bytes were preserved. A bounded
   1.1-second observation produced no periodic copy. The Save-enabled command
   field was not exposed by this snapshot and is explicitly null, not false.
2. `EntrySettingsPeriodicWriterPreservesCommittedAssAndPendingDraft`: real body
   input committed the two selected rows and the actual periodic writer produced
   a 2,550-byte ASS copy matching the independent complete literal oracle at
   committed revision 27. The pending timing draft and complete owner were kept.
   The observed candidate inventory contained one file; no unobserved intermediate
   revision is invented.
3. `EntrySettingsRecoveryPickerAndDirtyCancelPreserveOwner`: actual picker Cancel
   and selected-copy dirty Cancel preserved the complete document/ASS/MRU/config;
   original-owner Undo/Redo checked exact event payload and Export map, then
   reinstated the same pending draft. The selected original periodic receipt was
   not relabeled as a new post-history writer.

The fourth case reached the actual Recovery picker selection and a native dirty
prompt. The exact No/Discard button (ID 7) was checked against native/UIA data,
posted, and the original prompt closed. However, a **new enabled owned
`#32770` window titled `AegisubGac`** remained over the disabled main window.
The five-second helper failure therefore reflects an actual subsequent modal,
not an old-path/content assertion falsely rejecting a completed adoption.
The new modal's child controls/error text were not retained, and the 19-record
application log contains no captured error message; the specific load/backup
failure remains unknown.

The selected actual copy path had 262 UTF-16 code units; the normal original-copy
backup destination derived by `BackupLoadedSubtitles` would have 271 and was
absent. The existing backup chain calls `agi::fs::Copy`/`CopyFile` without the
separate `NativePath` helper. This is a **candidate investigation lead only**,
not proof that path length caused this run's modal. No workaround, timeout
increase, further process probe or third GUI invocation was performed.

The isolated UIA client handled two requests but was aborted by failure cleanup
(exit -1, output drained); it did not complete normal shutdown. Recovery adoption,
rebuilt typed Export, normal Save As, every-change persistence and same-profile
restart remain **not reached**, not passed or skipped. The integration-only
composition mode was not run and must not be used as a disguised A3.

Artifacts are under
`build-dir/artifacts/lua05/focused-2/gacui-entry-persistence-429bce6ff21c48c29a482fdd1e36b686-profile Ω space`.
Important records are `recovery-initial-picker.json`, `recovery-initial-job.json`,
`recovery-initial-gate.json`, `recovery-periodic-{writer,project}.json`, the
expected/actual ASS files, the candidate inventory, `settings-old-owner-history.json`,
`settings-copy-discard-native.json`, `failure-startup-native.json`,
`uia-client-process.json`, `result.json` and `supervisor.json`.
Parent-directory `freeze-focused-2.json`, `focused-2-diagnostic.diff` and
`focused-2-process-audit.json` retain the identity, bounded changes and teardown
observations. The first input-guard failure did not recur here, but its cause
was not identified or repaired.

### Retained native input failure

The pre-action receipt identifies the same process and disabled Export owner,
its enabled owned `#32770` chooser, one visible enabled `Edit` (ID 1001), and the
Save button (ID 1). The existing `AttachmentShellInput::TypePath` failed its
strict descendant/PID/class/visible/enabled control guard. The ID argument is
`-1`, so this failure does not establish an ID mismatch. The 211-code-unit path
does not establish a path-length violation. Post-failure evidence retained the
chooser's top-level ownership, but not its child state or failed character
index. The exact changed field and root cause are **unknown**; this is neither
an identified Gac persistence bug nor a Win32 1175 reproduction.

The native helper originated at `52f7062372`, and `AssSettings-Picker` at
`9c211b2ac`; these are provenance, not proven bug-introducing commits. A narrowly
authorized diagnostic-only follow-up adds expected/actual control fields,
TypePath phase/UTF-16 character index, and actual owner/chooser DPI receipts.
The strict guard, selected control, character input, retries and deadlines are
unchanged. It does not count as a repair of the first failure.

## Not covered

A2 completed the first three named checkpoints only; the overall scenario is
failed and the remaining three checkpoints were not completed. Crash writer,
settings-only autosave policy change, other platforms or
DPI configurations, physical keyboard/IME/clipboard, media-reference relocation
and arbitrary filter payloads remain outside this scoped GUI acceptance.
Full core facade/Export metadata exclusion semantics are not broadened by this
scenario. Future work must retain the failed first attempt and keep diagnostic
success, absence of reproduction, product repair and end-to-end acceptance
separate.
