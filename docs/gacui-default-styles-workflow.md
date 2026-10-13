# Gac default style catalogs

Gac Preferences exposes the five default style catalog choices from wx: new
ASS files, MicroDVD, SRT, TTXT and plain-text import. This change does not add
ordinary Open entries for other subtitle formats.

Each time Preferences opens, every choice receives the same list from
`AssStyleStorage::GetCatalogs()`, plus `Default` and all five configured names.
Names are converted to wide strings, sorted and deduplicated, including the
empty name and configured catalogs that are missing from disk. The list remains
stable during Apply. Cancel discards uncommitted selection changes. Apply and
OK use the existing Preferences transaction and persist all five strings.
Confirmed Restore Defaults resets the editable settings and reopens the dialog,
so the candidate list is rebuilt from the restored configuration. All five
catalog defaults are the literal string `Default`.

Changing a catalog preference does not restyle an open document or commit an
editor draft. The next New ASS, ordinary SRT Open or accepted external SRT
reload uses `LoadDefaultAssFileWithAppOptions` through the existing shared
initialization path. An existing catalog replaces its matching styles and
appends its other styles. A catalog without `Default` therefore retains the
built-in `Default` style. A missing or empty catalog name uses the built-in
fallback; the configured string remains unchanged.

SRT saving still uses the shared `CanSave` and writer. A custom definition named
`Default`, together with unused extra style definitions, does not itself require
ASS Save As. Unsupported event styles, tags and attachments keep the existing
ASS Save As decision. ASS/SSA/SRT ordinary opening, asynchronous loading,
atomic saving, drafts and external-file detection are otherwise unchanged.

## Reproduce native validation

Run from the repository root after building the
`gacui-preferences-http-smoke` target with the existing RelWithDebInfo
configuration:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/default-styles -DefaultStyles
```

The runner uses an owned desktop and actual native HTTP input. It preserves
five-second request/state bounds, the 190-second worker deadline and the
200-second supervisor timeout. The fixture publishes complete styles, events,
exact event milliseconds, editor drafts, history, selections, source identity
and native control geometry. Fixture-only commands are limited to explicit
preconditions; Style Manager catalog creation, transfer, style editing and
color selection are actual UI actions, as are Preferences, New, Open, Save,
Save As and reopen.

Artifacts include `result.json`, `supervisor.json`, native IO requests and
responses, complete snapshots named by requirement, open/adoption generations,
whole subtitle files, actual `.sty` catalogs and native window captures.
The suite uses independent literal styles, events, timestamp arrays and
whole-file SRT byte oracles. It also exercises a 300,000-entry canceled SRT
load, a malformed SRT read, missing-catalog fallback, external reload No/Yes,
self-save baseline and isolation of the former source after ASS Save As.

The shared SRT parser still checks cancellation around parsing and before
publication rather than on every parsed line. The cancellation artifact reports
actual latency and source size; completion does not promise instantaneous
parser interruption.
The native suite creates and edits catalogs through Style Manager, including an
accepted ColorPicker change. That earlier color dialog updates its recent-color
and position options in memory without immediately flushing the global config.
Before measuring the Preferences transaction, an explicit fixture-only Config
fence calls the existing shared `Options::Flush`. The suite preserves whole
config files and complete document/RAM snapshots before and after this setup
step and checks that only those prior color-dialog values are persisted.
This is a test preparation action, not a Preferences user flow. The subsequent
Apply comparison removes only the five catalog keys and compares every other
configuration value, including all ColorPicker fields, unchanged.

## Recorded validation

The final implementation, including the shared atomic IO correction below, was
built with the existing RelWithDebInfo configuration and the `AegisubGac`,
`gacui-preferences-http-smoke`, `gacui-document-ops-smoke`,
`automation-neutral-runtime-e2e` and `test-aegisub` targets. The default-style
native suite passed all 23 named requirements with normal exit. Its final
300,000-entry cancellation sample contained 21,488,898 bytes and completed
cancellation in 483 ms.

| Gate | Actual result |
| --- | --- |
| Default styles native workflow | 23 passed, normal exit |
| Generic Preferences native workflow | 13 passed, normal exit |
| SRT native workflow | 29 passed, normal exit |
| External changes native workflow | 43 passed, normal exit |
| Save on Every Change native workflow | 18 passed, normal exit |
| Periodic native workflow, original artifact-root length | 12 passed, normal exit |
| Backup native workflow | 14 passed, normal exit |
| Document operations, isolated desktop | 14 passed, exit 0, 60-second total timeout |
| Neutral real save/restore/Lua runtime | 29 cases, 201 checks, success true, exit 0, 120-second total timeout |
| Complete `test-aegisub`, RelWithDebInfo | 2,843 passed, 23 conditional skips, 2,866 total |
| C++ clang-tidy | Shared two commands exited 0; unchanged Preferences three results reused; no compile errors or new modernize/performance warnings in changed hunks |

All seven accepted native runs have normal exit, worker exit 0 and no supervisor
timeout. The final native result paths are explicit in
`build-gacui/artifacts/default-styles-final-gates/summary.json`, with an
eight-source manifest bound to each gate. The summary selects only the accepted
GUID for each final run. Historical runs in the same directory are not counted
as passing evidence. Successful native result objects have no `error` field;
this is distinct from an explicit JSON null. The neutral result schema instead
has `success=true`, `failure=""` and `passed_checks=201`.

### Shared atomic temporary-path boundary

Two earlier Periodic runs failed their original eight-second recovery oracle.
The first lacked a recovery file during the pseudo-script-token scenario; the
bounded quiet recheck lacked it during a real font preview. The original
results, requests and states remain in `pre-shared-summary.json`,
`periodic-failure-diagnosis.md` and the two failed run directories.

The follow-up investigation found a shared IO boundary: atomic-save temporary
names retain the target stem and extension while inserting `_tmp_` plus eight
random characters. The temporary path is therefore 13 characters longer. A
valid Windows destination of length 247 or 248 produced a temporary path of
length 260 or 261; the legacy `CreateFileW` call could reject that temporary
path. Thus a missing recovery file did not demonstrate a missing timer tick,
a Preferences click failure or CPU contention. A diagnostic run using a shorter
artifact root could not validate this boundary for the original long root.

The correction was committed first on exp as `00bc00610` and integrated into
Gac as `96f8c4631`. Shared `agi::io::Save` converts Windows temporary paths at or
beyond `_MAX_PATH` to an extended absolute path, including UNC handling. It
preserves the temporary naming, extension, same-directory atomic transaction
and short-path behavior. The independent real-file scenario
`atomic_ass_save_temporary_path_boundary` proves save, reader reopen and complete
content at the temporary-path boundary.

After integration, the formal Periodic suite was rerun with the original
`build-gacui/artifacts/default-styles-final-gates/native-periodic` artifact root,
its original eight-second oracle, unchanged assertions and original total
process deadline. The accepted GUID is
`gacui-preferences-http-367e367f4b1a48a19518bd9990dd0b5c`; all 12 requirements
passed with normal exit. This is the formal gate, rather than a shorter-root
trace run. The old failed runs remain preserved.

The separate, previously observed Preferences click/state-publication issue
remains UNKNOWN. Its finite debugger diagnostics are not counted as passing
native gates. The IO correction and final Periodic pass establish neither a
cause nor a fix for that earlier observation.
