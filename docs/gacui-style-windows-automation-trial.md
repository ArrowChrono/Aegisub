# Style Editor HTTP automation trial

This opt-in fixture extends the existing WindowsAutomationService trial with
the production StyleEditorDialog, its nested ColorPickerDialog, and a real
SubtitleDocument. It does not add production UI fields or enable production HTTP.
The existing color scenario remains the runner default and retains its limited
completed-callback/committed-color scope.

Enable `AEGISUB_GACUI_AUTOMATION_TRIAL` with the normal GacUI smoke configuration
and build `gacui-style-windows-automation-smoke`. Run from the repository root:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-windows-automation-smoke.ps1 `
  -Executable build-dir/RelWithDebInfo/gacui-style-windows-automation-smoke.exe `
  -ArtifactsRoot build-dir/artifacts -Scenario style -Transport http -Port 8888
```

The HTTP prerequisite and security boundary are the same as the color trial:
an already usable localhost HTTP.sys registration, no authentication or
cross-process ownership protection, and no production exposure. The fixture
reuses the same prefix in a separate, serial process. Do not run the listener
beside untrusted local processes. No URLACL, permissions, firewall, global proxy,
clipboard, or interactive-desktop changes are made. Direct service transport is
available as a separately marked auxiliary run, never a substitute HTTP pass.

## Representative behavior

The runner copies repository `unicode.ass` into the owned artifact directory.
The fixture loads that document and selects its Default-style dialogue. Its
fixture-only owner buttons open the real StyleEditorDialog and invoke the real
document Undo/Redo operations. All button activation and field input use the
mandatory owned WindowsAutomationService, not control setters.

The scenario edits font size, left margin, outline width, horizontal scale,
bold, underline, and alignment. It opens the production nested color picker,
enters an RGB-only ASS color (which must preserve alpha), changes independent
alpha, and cancels. The original style draft color must return and the document
must remain unchanged. It reopens the picker and accepts another RGB/alpha pair;
only the live draft changes until Apply.

Apply calls `SubtitleDocument::ApplyStyle("Default", edited, false)`. The name is
not changed, so rename-reference behavior is outside this fixture. The runner
checks the entire serialized ASS style, including all unchanged fields, exact
revision increment, undo/redo availability, dirty state, unchanged dialogue
serialization/IDs, and style count. Apply leaves the dialog open. A later font
size draft is canceled without another document mutation. One Undo restores all
baseline styles and events plus the clean checkpoint; one Redo restores all
applied styles and events. The runner reopens the real dialog, checks its complete
draft, cancels, and exits the owner through normal `!Exit`.

The fixture independently constructs the complete expected style list from the
baseline: it replaces only Default with the known intended field edits. Apply,
Redo, and final state must match that list, including the untouched second style
and original order. Capturing an actual Apply result is not used as the oracle
for subsequent Redo.

## Observation and bounded cleanup

The small common fixture header owns only the mandatory plugin and UTF-8/error
helpers; it is not a selector or test framework. Load depends on the existing
default skin plugin, substitutes both services before Utilities, and does not
call their getters. GuiMain verifies identity and availability. HTTP Start/Stop
ownership covers fixture construction, execution, and exceptions.

The runner reacquires actual native IDs from the current control tree and checks
each target's observed composition bounds against actual tree bounds before
clicking. `Queued` is only acceptance. Every step waits for observed controls,
draft, or document state; requests and observations each have a five-second
deadline, within the existing ninety-second supervisor limit. State serializes
copies of actual style fields for observation, never modifies the live draft.
Closing performs an owned UI barrier and drains deferred callbacks before native
destruction. The Style dialog and any nested color dialog are destroyed while
their owner's native window still exists. Reentrant owner close is vetoed during
cleanup. The first failure reason and stage are saved before attempting close;
an unrecoverable cleanup failure fails the bounded process rather than allowing
native destruction followed by a second invalid-lifetime access. A successful
state artifact is not enough: actual normal process
exit is also required.

Observation publication uses the common immutable numbered-snapshot transport.
The comparison includes actual preview readiness and an observed image version;
the latter changes when the production preview replaces its native image. Keeping
the previous observed image alive during that comparison prevents allocator
address reuse from hiding a new preview. Updated preview state is therefore not
lost merely because other draft fields remained equal. Numbered files are never
overwritten; the final `state.json` is only a last-observed summary.

Actual style preview image dimensions must match its viewport. Existing
CaptureWindow supplies native rendered BMPs; the fixture crops the real preview
viewport, counts pixels differing from the configured background, and records a
fingerprint. The scenario requires visible non-background content and a changed
preview after representative draft edits. This checks that the real libass
preview route produces/update-renders content; it is not an exact font layout,
glyph shape, antialiasing, or pixel-reference comparison. Missing/stale-sized
asynchronous preview state remains pending for bounded observation rather than
being silently declared successful.

Artifacts include raw control trees, IO trace, stage state and BMP captures,
preview observations, `style-input.ass`, the final committed `style-applied.ass`,
fixture and supervisor results. Imported-library experiments must retain the
actual frozen production/resource revision and input hashes, not infer production
identity from the fixture checkout. Record results only after fresh execution.

## Initial experiment diagnostics

The first import bootstrap copied top-level runtime DLLs but missed the normal
`runtimes/ass.dll` staging layout. The real preview reported No subtitles
provider. Initial fixture error teardown then destroyed the owner before its
open Style dialog, hiding that reason behind a second destructor access violation
and WER wait. Bounded non-invasive CDB inspection identified that teardown chain.
The fixture-only lifecycle fix preserves the first error and destroys child
dialogs before the owner; the ignored bootstrap now copies/hashes libass in the
same layout as the normal target's existing staging function. Neither change is
a production libass/rendering fix. Original failure, stage, provider logs, and
CDB evidence are retained separately from successful runs.
