# GacUI Video Script Resolution

## Runtime before Preferences

The initial workspace video integration (`dafd23966`) accepted providers and
refreshed subtitles but did not apply video properties to the Gac document. The
readonly Preferences migration (`293d3617e`) consequently exposed previews without
a reachable first-video/mismatch workflow. This closure connects the real open
callback first, then enables the four Script Resolution controls. It adds no
Visual Tools behavior and changes no shared wx policy.

`VideoSession` builds the existing `VideoPropertyUpdateInput` from the accepted
`AsyncVideoProvider` and document. `WorkspaceWindow` uses the shared
`PlanVideoPropertyUpdate`, request builders and choice resolver. Decisions use the
native XML-backed `SingleChoiceDialog`; no second policy or resampler is added.
The update is bound to the file identity, document revision and video-open revision
at the start of the request. Replacing/editing the subtitle document while a video
opens leaves the new document untouched even when the video itself is accepted.
Late choices are likewise rejected after document or video changes.

The property workflow completes before automatic scene-change/associated-media
continuations. Closing the workspace retires the choice and weak UI lifetime.
Set/Resample supplies both PlayRes and LayoutRes, so it does not show a redundant
LayoutRes prompt. Cancelling mismatch only declines that resolution decision:
shared color-matrix handling and the independent missing-LayoutRes choice retain
their existing semantics. Never does not disable the independent LayoutRes prompt.

The shared policy also preserves equal/integer-multiple resolutions and intentional
PlayRes differences whose LayoutRes aspect matches the source. Always resample can
act automatically for matching aspect ratios; changed aspect still asks whether
to stretch, add borders or remove borders. Providers which do not request property
updates (including Dummy Video) do not exercise ordinary mismatch handling; a
script with no resolution can still adopt its first video dimensions.

## Effective time and persistence

| Control | Consumed by | Effect of Apply/OK |
| --- | --- | --- |
| Use resolution of first video opened | Existing default-ASS creation | Subsequent New omits resolution headers when enabled; a later accepted first video supplies them. It does not remove or rewrite current headers. |
| Default width / height | Existing default-ASS creation with Auto off | Subsequent New uses the stored dimensions. Auto disables the editors without clearing remembered values. |
| Match video resolution on open | Each successful video-open property plan | Changes the next open's decision; it does not reprocess the already-open video or current script. |

The default values remain Auto=true, width=1280, height=720 and Ask. Both native
spinners accept the wx range 0..2147483647 with unit steps. Invalid/negative/
fractional/overflow text stays visible and disables Apply/OK; enabling Auto does
not bypass an already-invalid draft. Cancel discards unapplied form edits.
Confirmed Restore persists defaults through the same options transaction; a later
Cancel does not undo that confirmed restore.

UI order is Never, Ask, Always set, Always resample. The shared serialized enum is
Ignore=0, Prompt=1, Resample=2, Set=3, so the Gac control maps the last two choices
explicitly rather than saving the UI index. Unknown stored enum values remain
visible/preserved until a valid selection is made.

## Document transaction

The existing resample copy/validate/publish path is reused for video properties.
It prepares changes before publishing, keeps event addresses/IDs and selection,
and records one existing document-history transaction. Resampling reports script
info, styles and full dialogue changes, which refreshes the editor, subtitle
renderer and saved file. Set-only changes avoid reloading pending editor input.
Automatic resampling refuses pending subtitle drafts/metadata rather than silently
discarding them; commit or discard those edits before repeating the open.
No-content-change plans add no history transaction. One Undo and one Redo restore
the complete prior/result document, not just four resolution headers.

## Representative native E2E

The dedicated `-ScriptResolution` scene uses a real FFV1 960x360, 73-frame video at
30000/1001 fps, plus a four-row ASS with Unicode, comments, overrides, drawings,
explicit line breaks, independent margins/styles and unrelated Script Info.
Independent full event/style expectations distinguish Stretch, AddBorder,
RemoveBorder and same-aspect scaling. Every resample path checks stable IDs and
selection, native Undo/Redo, document revision and rendered-frame invalidation;
the final native Save is checked against the independently verified content.

Preferences acceptance starts with pending timing, actor/effect, invalid layer and
margin text and a UTF-16 body selection. Full owner snapshots and an exact four-key
configuration diff prove Apply does not rewrite the script or retire those edits.
Cancel, OK, Restore No/Yes, both numeric boundaries and invalid input partitions
remain separate named cases. No-op video paths additionally compare revision,
modified state and Undo/Redo availability, not only document bytes.

A fixture-only condition-variable gate pauses a real provider after creation and
before acceptance. Native New replaces the document, then a native release button
allows the original video to finish. The new document must retain complete content,
selection, IDs, drafts and history state. The gate has a five-second bound and does
not implement an alternate video or property path.

The real `AegisubGac` entry scene retains its existing launch/shortcut/media/failure
coverage. Its new checks serialize the complete current ASS through two native
Save As operations before/after Apply, then compare bytes. A second process checks
all four persisted values/types, actual controls and Auto's disabled-edit behavior.
It does not invent a checked field absent from the native control schema.

## Reproduce

Run from the repository root, preserving the existing build-directory configuration.
The validation output must contain the configured FFmpegSource runtime. The existing
production runtime can be staged explicitly; compare its SHA-256 with the source
copy and retain that hash in the closure manifest. This is decoder deployment,
not a substitute provider or a change to the isolated user profile:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo `
  --target gacui-preferences-http-smoke AegisubGac --parallel 4
Copy-Item build-gacui/RelWithDebInfo/runtimes/ffms2.dll `
  build-gacui-preferences-validation/RelWithDebInfo/runtimes/ffms2.dll
pwsh -NoLogo -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/script-resolution-special -Port 8945 -ScriptResolution
pwsh -NoLogo -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/script-resolution-generic -Port 8941
pwsh -NoLogo -NoProfile -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/AegisubGac.exe `
  -ArtifactsRoot build-gacui/artifacts/script-resolution-entry -Port 8942
cmake --build build-gacui --config RelWithDebInfo --target AegisubGac --parallel 4
cmake --build build-dir --config RelWithDebInfo --target test-aegisub --parallel 4
```

The dedicated/generic worker remains bounded to 110 seconds, supervisor 120 seconds
and requests five seconds. Real-entry bounds remain 310 seconds for the supervisor
and three seconds per request. Runs use isolated profiles/inactive desktops, no
global input and no real clipboard. Named JSON states, native final-composition
captures, before/after configs and saved ASS stay under the artifact root.

## Diagnostic boundaries

Retained diagnostic runs exposed fixture setup/observation problems rather than
reasons to relax acceptance: the compact seed lacked an App object; Script
Resolution had not registered the native Preferences capture observer; the SDK
file picker needed a basename relative to its already-selected media folder; the
validation output lacked the real FFmpegSource DLL; and New's document snapshot
preceded the editor projection by one observed state. The final driver verifies
actual file acceptance, provider errors and complete default-editor readiness
before establishing its baseline. Decoder DLL hashes are retained.

The entry driver also distinguishes root Video from Advanced/Video using exact
TreeView identity and sibling indentation. Opening two files with identical body
text now waits for the exact document title as well as body contents before native
HWND capture. Repeated New/load operations additionally wait for the document
revision/identity to advance, so an identical clean document cannot satisfy a new
operation's fence. A later 30/32 diagnostic hit the original 110-second worker
bound; the driver was reduced to meaningful form changes instead of repeatedly
retyping identical values. Required native Apply/OK/Cancel/Restore interactions,
all 32 cases and complete content/history assertions remain in place. Uniqueness,
failure cases and all original timeout bounds remain intact. Diagnostic roots are not accepted evidence.

## Accepted final-version verification

| Target/run | Actual result | Recorded duration | Original bound |
| --- | --- | --- | --- |
| Script Resolution native workflow | 32 unique cases, normal zero exit | 89.514 s worker | 110 s worker / 120 s supervisor / 5 s requests and source gate |
| Complete generic Preferences | 13 behavior groups, normal zero exit | 107.190 s worker | 110 s worker / 120 s supervisor / 5 s requests |
| Real AegisubGac entry persistence | 29 assertions, two normal zero-exit launches | 42.442 s worker | 310 s supervisor / 3 s requests |
| Existing manual Resample HTTP workflow | 6 complete behavior groups, normal zero exit | 18.451 s worker | 85 s worker / 90 s supervisor / 5 s requests |
| Complete test-aegisub | 2866 tests / 287 suites: 2843 passed, 23 skipped, 0 failed | 41.711 s tests | existing target |

Every accepted supervisor reported zero worker exit, no timeout, an inactive
isolated desktop, no global input and no real clipboard. The real-entry portable
configuration check uses an isolated application copy/profile, not the user's
actual default profile. Production AegisubGac built with trial disabled;
validation AegisubGac and native fixtures built with trial enabled, all in
RelWithDebInfo. All ten modified C++ sources completed clang-tidy against the
independent compile database. New modernize/performance findings were fixed;
an existing unrelated Shift Times callback value-parameter warning and dependency
warnings remain in the recorded logs.

The existing manual Resample fixture now explicitly selects Never for automatic
video matching. Its 320x200 script / 320x180 YUV4MPEG source previously inherited
Ask without a Gac consumer; the new correct prompt blocked its unrelated playback
setup. Explicitly separating automatic matching from this manual-operation test
preserves every existing transformation, extradata, identity and history assertion.
The dedicated 32-case workflow independently covers Ask and all mismatch choices.
Reproduce the direct regression with:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo `
  --target gacui-resample-windows-automation-smoke --parallel 4
pwsh -NoLogo -NoProfile -File tests/smoke/run-gacui-windows-automation-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-resample-windows-automation-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/script-resolution-manual-resample -Scenario resample -Transport http -Port 8946
```

The accepted run paths, exact case IDs, final ASS, complete configuration diffs,
native captures and source/binary/evidence SHA-256 hashes are indexed in
`build-gacui/artifacts/script-resolution-preferences-closure-manifest.json`.
Main-agent visual review checked the real Preferences controls, disabled remembered
dimensions after Auto and the rendered resampled workspace. The native saved ASS
and final fixture ASS are byte-identical. Diagnostic roots, including the 30/32
deadline run, remain separate and are not counted as passed evidence.

The owner-preservation test records revision/history availability rather than
claiming to inspect arbitrary pre-existing Undo stack internals. Pixel captures
show actual native composition; exact resolution/content/history claims are
proved by their paired states, independent event/style oracles and saved ASS.
