# Automation host port boundary

## Current integration state

The shared Lua implementation and feature lifecycle are now host-neutral in
`aegisub_core`. wx command, dialog and application adapters remain in the wx
executable. Gac uses the same engine registry, Lua loader and script collections;
it does not parse scripts or fabricate management metadata independently.

The Gac integration currently implements the manager, native dynamic macro menu,
Lua parameter forms and Automation export filters. Final whole-feature acceptance
is still pending. The restored Manager run passed twenty cases and exited
normally; the owner-only parameter probe passed eleven cases with fresh visual
review. A later macro diagnostic run completed fifteen cases before an actual
GPU-readback timeout, then exposed an upstream UI Automation shutdown defect.
The later Filename-column correction to wx leaf names has build/static evidence
but still needs a fresh Manager run. Other full suites need latest-source
acceptance; neither those partial
results nor compilation substitute for it.

The main program keeps `register_automation_script_factory = false`: that option
controls the legacy wx script factory, not Gac Automation availability. Workspace
registers the real neutral Lua engine once and binds services per session.

## Implemented Gac boundaries

- **Manager:** global/local loaded, failed and unknown-script metadata; actual
  Add, duplicate rejection, local-only Remove, Reload, autoload rescan and Info.
  XML `ez:Layout` owns the form and footer. List descriptions are one line; Info
  retains the complete diagnostic. Lua Workspace is not advertised as available.
- **References:** existing shared parsing/resolution and shortest-reference
  serialization; document adoption loads local scripts. Save As rebases references
  and restores them if saving fails. Missing references retain wx warn-and-skip
  semantics rather than invented failed-script rows.
- **Macros:** real Lua registration, menu validation and fresh validation at
  dispatch. Native menu actions defer dispatch until their originating callbacks
  return, so nested progress loops cannot destroy an executing menu handler.
  Pending subtitle input blocks execution without silently discarding the draft.
- **Publication:** edits execute against staged subtitle state. Completed execution
  checks document identity/revision before publishing history and selection;
  cancellation and failure do not publish staged changes. Initial history keeps
  an explicitly empty style list rather than inventing a default style.
- **Parameters:** script-defined positions/spans and real Lua values, XML control
  templates, text/multiline, checkbox, dropdown, integer/float and RGB/alpha
  controls. Modal and embedded export forms use the same adapter. Invalid numeric
  text remains visible and prevents acceptance/stepping; computed float steps are
  normalized without rounding manually entered high-precision values.
- **Services:** SDK file dialogs and messages, existing joined/cancellable Gac
  progress runner, clipboard adapter and real Windows text measurement. UI
  services resolve the currently owned manager/export/progress window and its
  lifetime at invocation; disabled or expired owners do not fall back globally.
- **Export:** real Lua filters and configuration forms with an export lease that
  keeps scripts/filters alive through worker completion. Source configuration is
  read from a clone. Accepted script settings persist only after successful
  output. Initial ordering uses filter priority, not a fabricated saved order.
- **Media:** runtime snapshots expose loaded audio/video and current frame-time
  mapping. Frame conversion uses checked APIs; unrepresentable results report an
  error without publishing staged subtitle changes.

Shared fixes are developed and validated in the exp checkout, then imported as
independent commits. Gac-specific presentation and ownership stay in the Gac
layer. A new parallel runtime, general transaction framework or alternate Lua
parser is not part of this port.

## wx management contract to retain

The list shows G/L scope, Name, Filename and Description; failed scripts have an
error background. Selection is single. Remove is local-only; Reload applies to
selected global or local scripts. Add checks duplicates across both collections.
The ordinary toolbar action opens the manager; Ctrl rescans autoload; Ctrl+Shift
rescans autoload and reloads local scripts too.

Local references use `|` separators, trimmed tokens and `~`, `$`, `/` location
markers. Serialization compares candidate string lengths, with Automation Base
winning ties before subtitle-relative paths. Preserve actual code behavior, not
the old comment suggesting directory-prefix priority. Path::MakeRelative's empty
base and different-volume behavior are part of this compatibility boundary.

Lua macro IDs use filename stem and registration name, not full path. Two scripts
with the same stem/name can both be loaded while only the first macro is
published. This follows the existing wx duplicate-publication guard; it is not a
second executable menu item or last-writer replacement policy.

## Reproducible acceptance

Build `gacui-automation-http-smoke` in the existing Gac build configuration, then
run from the repository root:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-automation-http-smoke.ps1 `
  -Executable build-gacui/RelWithDebInfo/gacui-automation-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/automation-integration -Suite manager
```

Run `manager`, `macro`, `dialog`, `export`, `startup` and `media` independently.
The supervisor has a finite 180-second bound, the worker a 165-second bound and
HTTP requests a 5-second bound. Each run writes its own `result.json`, supervisor
result, state snapshots and native captures. Tests use an owned inactive desktop,
isolated profile and SDK clipboard substitution; they do not send global input
or replace the user's real clipboard. The native-close cancellation path verifies
its private-desktop inventory, process ID, exact title and visibility before
posting a single `WM_CLOSE`.

Acceptance requires fresh native menu interaction, complete ASS/history checks,
three distinct parameter cancellation paths, terminal quit propagation from the
parameter nested loop, invalid inputs, embedded export
configuration and real CFR/VFR media. Review fresh manager/Info/progress,
multiline form and color-picker captures visually. Also run existing Workspace,
Preferences and Export suites, the complete C++ suite, changed-source clang-tidy,
and a production build with the Automation trial disabled.

### Actual Gac session without native windows

`gacui-automation-session-e2e` is a console process target using the actual
AutomationSession, SubtitleDocument and SubtitleHistory. The shared neutral
suite's test Host/History/Selection do not substitute for these Gac adapters.
The process uses Headless AppRuntime, explicit owner-thread queue hooks and the
existing inline runner. Unexpected UI services or graphical bootstrap throw;
it never constructs a native window or renderer and does not alter SDK behavior.

The final rebuilt `gacui_automation_session_process_e2e` passed all 32 checks.
Coverage includes the real macro's three Undo/Redo checkpoints with exact ASS,
IDs and selection; lease-blocked reload/removal/Save As with exact errors;
read-only configuration clones; revision rejection and context refresh; real Lua
filter output on the refreshed clone only; configuration retained across reload;
and host authority versus script/service lifetime after session destruction.
Three saved ASS files are reread against complete independent literals.

The CTest has a 90-second bound. Every invocation creates a unique run beneath
`build-gacui/artifacts/gacui-automation-session/e2e`; `latest-run.json` stores a
relative pointer to the result. JSON contains the individual checks, expected
errors and actual document/history snapshots, without overwriting earlier runs.

This proves the synchronous document/session/export-lease boundary. It does not
prove native menus/forms, modal ownership, asynchronous runner/worker join,
ExportDialog/file-dialog acceptance or its actual export writer integration.
Those remain separate GPU/native E2E requirements, not a CPU fallback.

### Deferred terminal-quit diagnostic

The explicit `-Suite quit -Port 8937` runner mode opens the real Lua parameter
window, retains an unaccepted edit, validates its HWND/title/PID and posts quit
once to that window's actual UI thread. It requires finite normal termination,
complete final ASS equality and unchanged revision/selection/history. It neither
consumes quit as a workaround nor treats SDK failure as success.

This newly prepared diagnostic is not included in `all` or the original six
CTest registrations: the user explicitly deferred modification of the upstream
SDK shutdown defect. It is not accepted, skipped-to-pass or evidence that terminal
shutdown works. Reevaluate it after the upstream SDK boundary is corrected.

### Owner-only parameter probe

A separate `gacui-automation-parameter-http-smoke` target instantiates the real
`LuaDialog` and parameter controls without constructing Workspace or video.
It verifies the two-column/two-row multiline form, numeric bounds/invalid input,
float steps, real dropdown popup selection, RGB/alpha, three cancel paths and
complete accepted Lua readback. It uses the same owned inactive desktop and
HTTP services, with a 100-second supervisor and 90-second worker bound.

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-automation-parameter-http-smoke.ps1 `
  -Executable build-gacui/RelWithDebInfo/gacui-automation-parameter-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/automation-parameter-owner
```

This is narrower component coverage, not a Workspace substitute. The latest
owner-only run passed all eleven cases and exited normally. Fresh captures were
reviewed for the two-line multiline viewport, actual dropdown selection,
invalid numeric state and separate RGB/ASS color and alpha controls. Complete
Lua readback preserved Unicode, line breaks, the high-precision double and
`#4050604D` alpha independently of the inherited serialization limit.

The runner uses native Enter to insert line breaks and clicks the actual dropdown
popup row. It does not send selection keys to the form's default button or mutate
control state directly. Previous failed runs remain artifacts: the original input
routing failure and the later GPU-readback timeout were not deleted or converted
to passes. The successful run confirms recovery for this Direct2D component, not
a CPU fallback or full Workspace graphics acceptance.

## Explicit gaps and limits

- GPU-restored native Manager, Macro, Dialog, Export, Startup and Media suites
  pass with normal exits. The actual Workspace and About integration scenes
  also pass after native queue/readiness fixture corrections. The surface has no CPU
  fallback; no assertion or deadline was relaxed for acceptance.
- UI Automation dispatcher shutdown can misinterpret pending `WM_QUIT` as a
  request pointer. The user explicitly deferred local SDK modification; see
  [GacUI SDK known issues](gacui-sdk-known-issues.md) for version, introducing
  commit, dynamic evidence and future upstream acceptance. Terminal-quit and
  exceptional teardown are not claimed as completed capabilities.
- Lua parameter readback preserves the entered double, but the inherited shared
  `LuaDialog::Serialise()` float format uses `std::to_string` (six fractional
  digits). High-precision readback is not proof of lossless saved configuration.
  Exp source/history review traced the original configuration precision loss to
  `c7c19ee8f05d1809e5ce99488019ef43aff8c048`; the neutral-runtime extraction
  retained it. The verified chain is SaveSettings and LoadSettings within the
  same AssFile. The current ProjectProperties writer does not emit
  `automation_settings`, so this is not evidence of disk save/reopen persistence.
  wx text and step controls also have separate display/quantization rules.
  A proposed exp-only repair needs round-trip float formatting and a matching
  locale-independent reader, legacy-input compatibility review and real
  SaveSettings/GenerateConfigDialog/LoadSettings/Lua execution evidence. This
  review was source-only; no shared repair or new runtime acceptance is claimed.
  The Gac UI port does not silently change the serialization contract.
- Plugin Bridge/.NET, Lua Workspace and Lua debugging are not claimed as ported.
- Export does not add a new atomic rename writer or guarantee cancellation after
  output writing has begun. Existing built-in export persistence timing remains.
- General Workspace partial-constructor exception safety remains a separate
  review item; avoiding duplicate engine registration is not proof of that
  broader lifecycle property.
- ZIP font collection is intentionally deferred; ASSDraw is outside this runtime
  split. Neither gap should be filled by a placeholder action.

Only settings with real consumers and verified application timing should leave
gray preview state. Spectrum cache memory has an existing Gac option subscription
and cache-budget calculation; its UI may be enabled only for a build with Gac
Skia audio, independently of the wx Skia build switch. Backup, command-row and
FFmpegSource settings require additional host/lifecycle work; a provider option
read alone does not provide wx-equivalent reload behavior.

## GPU-restored Export visual check

The XML options now form a top-aligned right column. Visibility-bound composition
minimum sizing collapses hidden framerate/script groups; control visibility alone
retained their child minimum heights. The Workflow binding uses the actual reflected
`presentation::compositions` enum name, not the C++ outer namespace.

The fresh five-case Automation export run is
`build-gacui/artifacts/gac-restored-validation/gacui-automation-http-14236850ea3745f0a9d2f98e737fd3c4/result.json`.
The complete built-in Export run is
`build-gacui/artifacts/gac-restored-validation/gacui-automation-export-http-3372ae003b5d4291aa857cdbea643fb5/result.json`.
Both exited normally. Original script-option and CFR-option images were reviewed:
options are top-aligned, fields and spinner arrows remain visible, and footer
buttons fit. This does not establish arbitrary third-party script layout acceptance.

## Final native queue integration

The complete 28-case Workspace scene passes in
`build-gacui/artifacts/gac-restored-validation/gacui-workspace-3ab95a9a2d1f45669bf3798b7320f04c`.
Startup waits for the actual enabled Automation toolbar, not just the preceding
initialization job. Native Info/Manager close waits process both posted Windows
messages and the application queue under their unchanged 20-second absolute limits;
condition-variable waiting alone did not dispatch the SDK's posted WM_CLOSE.
Exact no-document availability, owner restoration and all existing scenes remain.

Fresh About Workspace passes its actual Help popup, enabled item, credits and
active-modal host-destruction contract. The unopened item's cached state is not
a startup prerequisite; enabled state is still required after actual menu opening.
The matching CDB observation showed a live message loop, not a GPU deadlock.

All six default Automation HTTP suites passed again on the final layout in
`build-gacui/gac-current-automation-final-ctest.log`. The shared C++ suite passed
2866 cases with 23 conditional skips and zero failures; the owned-desktop fresh
report is `build-dir/gac-gpu-restored-full-desktop.json`. Manual quit remains
excluded for the documented upstream SDK issue; no local SDK workaround was added.
