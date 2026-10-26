# Gac font CLI entry alignment

## Scope and ownership

This increment starts at `9c211b2ac`. It adds the existing `fontcollector`
entry to `AegisubGac`; it does not add a new command protocol. The available
subcommands remain `check`, `collect`, `validate`, `list`, `normalize`, and
`inventory`. The font-use inventory is **`fontcollector inventory`**, not a
second top-level alias. ZIP collection and additional platform support are
outside this increment.

The existing parser, executor and immediate-exit handling now belong to
`aegisub_standalone_cli`. The wx plain-process host and Gac entry both use it.
The Windows argument capture and parent-console attachment are shared without
wx types, wx initialization, or `AppRuntime` initialization. Redirected standard
handles retain the existing policy; the scope only detaches a console it attached.

Gac's application-specific `WinMain` recognizes the exact first argument
`fontcollector` before calling `RunNativeEntry`. Other arguments continue through
the unchanged Gac startup parser. The default native entry remains available as
a separate static-library object for probes and smoke executables. No changes
were made to subtitle aggregation, single-media inference, `--media`, project
intake, or GUI profile loading.

The missing entry was an integration gap, not a newly established shared-core
bug. The initial experimental host is `6fe4ea06c`; the project-owned native entry
arrived with `5aac6279f` and its exit-code handling with `6134f79ce`. These are
architecture provenance, **not introducing commits for a proven regression**.
The existing CLI sources had remained registered only on the wx executable.
There is no shared-core behavioral repair to migrate through exp first.

## Baseline and retained failures

Before production edits, the two newly built hosts ran `fontcollector --help`:

* wx: exit 0 and the existing command help.
* Gac: exit 2, `Unknown command-line argument`; two native top-level handles
  were observed during its old renderer-first path. No profile write was observed.
* This was one narrow baseline, two processes, 1.216 seconds. It is not a
  successful Gac CLI scenario and is separate from the two full CLI attempts.

Full CLI attempt 1 stopped after 6 of the planned 26 processes, at 1.712 seconds.
The output difference was confined to the `font_backend_info` event's `message`
and `text`: the same system DirectWrite module was reported as `dwrite.dll` by
wx and `DWrite.dll` by Gac. The module version and SHA-256 were identical.
`DescribeModule` in `src/skia_runtime/dwrite_runtime.cpp` reports the Windows
module path directly; load-spelling differences are consistent with wx's explicit
system loader and Gac's static DirectWrite import. No dynamic loader trace was
collected, and the inference is not an audio/video or font-matching failure.

The authorized scenario correction permits only those two fields of the
corresponding type-0 `font_backend_info` event to differ in the spelling of the
`dwrite.dll` basename. The directory, prefix, module version and module bytes must
match. Each replaced JSON scalar must be unique; the entire remaining raw output
must still match. Original stdout/stderr bytes are retained. Offline checks
against the failed output rejected changed module versions, changed font requests,
and additional raw whitespace. Production output and the provider were not changed
to satisfy this oracle. Attempt 1 remains failed.

Other retained setup/analysis failures are the first configure without local SDK
headers, the first two wx translation-unit tidy attempts without an analysis PCH,
and two `performance-avoid-endl` diagnostics in the extracted dispatch code. The
independent analysis configuration disables PCH, and the extracted diagnostics now
write newlines to the existing `std::cerr` stream. Their original logs are retained.

## Actual verification

Configuration: Windows x64, MSVC, `RelWithDebInfo`, both hosts enabled,
`AEGISUB_GACUI_AUTOMATION_TRIAL=ON`, `WITH_TEST=ON`, `WITH_SMOKE=ON`, and
`WITH_PLUGIN_BRIDGE=OFF`. The existing default configure preset is `release-x64`;
`relwithdebinfo-x64` is a build preset, not a configure preset.

| Requirement | Evidence |
| --- | --- |
| Shared real font CLI, not a second parser | `font-help`, `inventory-help`; exact exit/help output and all six commands |
| Multiple files and Unicode | `multi-check`, `unicode-list`; schema 2, both source results, original font request and U+4E16 |
| Recursive font-use inventory | `recursive-inventory`; schema 1, complete two-file aggregate, repeated-interval deduplication, usage count 2, low-frequency and missing-font classifications |
| Read-only normalization | `readonly-normalize`; requested target and unchanged source bytes |
| Failure and argument contracts | `strict-validation` (20), `partial-input-failure` (6), `unknown-option`, `negative-threshold`, `missing-subcommand`, `profile-option-rejected` (64) |
| Actual collection | `collect`; one `arial.ttf` per output directory and identical copied font bytes; only the explicitly different destination is normalized in this comparison |
| No CLI profile initialization | All 26 processes: isolated profile trees remain empty; default profile root metadata and six known configuration/MRU/hotkey paths are compared; arbitrary nested default-profile bytes are not comprehensively audited |
| No GUI observed during CLI | All 26 processes: no top-level windows observed by 10-ms `EnumWindows` sampling; this is not an exhaustive OS trace. The source-level early return establishes that renderer, GUI HTTP startup and media sessions are not entered |
| Existing GUI startup still works | `EntryStartupCliSyntaxRejectsBeforeProfileOrWindow`, `EntryStartupRelativeUnicodeAssBeforeOptionsAdoptsCompleteSource`, `EntryStartupEditTagsTimingSaveRetainsCompleteFoldedAss`, `EntryStartupTerminatorDashUtf16TtxtAdoptsWithoutPicker`, `EntryStartupSameProfileRecentReopensSavedAss`, `EntryStartupMissingFilePrunesOnlyAttemptedMruAndRecoversSrt`, `EntryStartupMalformedFileRetainsEmptyOwnerAndRecoversAss`, `EntryStartupRecoveryDirtyCancelAndSaveComposeAcrossFourProcesses` |
| Shared build/runtime boundaries | Existing `host_boundary_policy.shared_headless_entry_bootstrap_sources_live_in_named_cmake_pack` retains exact ownership checks and checks the new shared parser/executor owner and both host/test links |

Full CLI attempt 2 passed all 13 paired cases / 26 processes in 10.290 seconds,
under a 180-second total and 15-second per-process deadline. Five cases used the
approved module-path identity comparison. Exit-code inventory is fourteen 0,
two 6, two 20 and eight 64. All are expected outcomes, not skipped failures.
The two complete CLI slots are consumed; there was no third run.

The separately authorized single existing `StartupWorkflow` passed all eight
stages, fifteen syntax-rejection probes, and four normal GUI process lifetimes.
The scenario report records 33.474 seconds; its external immutable 600-second
watchdog records 35.148 seconds, no timeout and no forced cleanup. Cleanup was
separately bounded at 60 seconds. This is separate from CLI process equivalence,
not one same-session workflow joining CLI and GUI.

`AegisubGac`, `Aegisub`, and `test-aegisub` built/executed successfully. The full
C++ XML contains **2979 cases: 2939 passed, 40 skipped, 0 failed, 0 disabled**.
The difference from historical 3012-case configurations is the 33 tests in the
six files conditionally registered by `WITH_PLUGIN_BRIDGE`; that option is off
here. Optional-runtime skips are retained in the XML and summary. They are not
runtime acceptance. All eight changed C++ translation units completed clang-tidy
using a separate `build-tidy/compile_commands.json`; new-line modernize/performance
diagnostics are zero, while existing source/header diagnostics remain in logs.

Gac's direct PE dependency receipt contains no wx DLL. The shared CLI target has
no wx target dependency. A fresh wx-host-disabled product build was not performed
in this worktree; this full-test configuration requires the wx target. Source and
direct-import evidence must not be described as a separate no-wx build pass.

Unrun boundaries: mixed multi-file GUI aggregation, implicit single-media startup,
`--media` container ambiguity, real interactive parent-console attachment,
other platforms/DPI, release packaging, and all physical input/audio output.
The existing parser/unit tests do not replace those GUI/environment checks.

## Reproduction and evidence

Run commands from the corresponding repository root and use a fresh artifacts
directory. With the required existing local dependencies configured:

```powershell
cmake --build build-dir --config RelWithDebInfo --target AegisubGac Aegisub test-aegisub --parallel 8
pwsh -NoProfile -File tests/smoke/run-gacui-font-cli-smoke.ps1 `
  -Executable build-dir/RelWithDebInfo/AegisubGac.exe `
  -ReferenceExecutable build-dir/RelWithDebInfo/Aegisub.exe `
  -ArtifactsRoot build-dir/artifacts/font-cli/reproduce -Mode Full
```

The existing GUI runner is
`tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 -StartupWorkflow`;
its separate replay must be scheduled with desktop exclusivity and an external
600-second deadline / 60-second cleanup bound. The original runner's internal
supervisor is not enlarged by this change.

Workline receipts live under `build-dir/artifacts/font-cli/`:

* `baseline/report.json` and `baseline/identity.json` bind the failed baseline.
* `freeze.json` and `freeze-full2.json` bind the pre-commit Git source trees and
  two key binaries. The latter source tree is
  `39ef359fcfea59730584b2e27c73114555da4c7e`; documentation added afterwards is
  not a binary/source change.
* `full1/`, `full2/`, `full2-summary.json`, and `oracle-preflight.json` preserve
  both full attempts and the narrowly reviewed oracle correction.
* `build-final-and-unit.log`, `full-unit.xml`, `full-unit-summary.json`,
  `tidy-summary.json`, all `tidy*.log`, and `gac-dependents.txt` retain build,
  complete test, analysis and direct-import evidence.
* `startup-outer.json`, `startup-summary.json`, and
  `startup1/gacui-entry-persistence-524388cd85dc483e9b93734193d31d45-profile Ω space/`
  retain the actual GUI report, native receipts, images, saved documents and
  shared-profile lifecycle.

Validated binary SHA-256 values:

* `AegisubGac.exe`: `E1F8CE58606F7A2E6604532C31FB69D94DED87CC0AFAA5D564D9A4A536F058B8`
* `Aegisub.exe`: `FACD80EA420C62EF7F8AE53C99280409C9751EC7C4FCA72204EE98FC2F22A081`

These workline results do not establish integration-worktree acceptance. The
actual combined source and rebuilt binaries require their own bounded checks.
