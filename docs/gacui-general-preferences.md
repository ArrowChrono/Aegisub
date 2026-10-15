# GacUI General preferences and runtime consumers

General settings use the existing shared C++ options and native Preferences
Apply, Cancel and confirmed Restore boundaries. They do not create a second
configuration store or alter the caller-owned isolated profile lifecycle.

## File history capacity

The Files control edits the existing `Limits/MRU` integer using the original
0..16 UI contract and default 16. Negative, above-maximum, nonnumeric and overflow
text remains visible and cannot be applied. The separate Find/Replace history
limit is unchanged.

The existing `agi::MRUManager` remains responsible for pruning and persistence.
Applying a smaller capacity does not eagerly rewrite existing lists. A new
accepted insertion or loading a persisted list uses the current limit; reopening
an existing entry rotates it without duplicates. Capacity zero affects history,
not whether the file or its Timecodes mapping can be loaded.

A dedicated real-entry scene uses native Preferences, a real subtitle document,
dummy video, four distinct Timecodes sources and exact Recent submenu/file
oracles. It covers invalid and inclusive-boundary input, Apply/Cancel/Restore,
pruning versus rotation, actual frame-to-time conversion, complete document
preservation, and a second process using the retained isolated profile.

Run from the repository root after building the trial entry:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-gacui-entry-trial/RelWithDebInfo/AegisubGac.exe `
  -ArtifactsRoot build-gacui/artifacts/general-mru `
  -Port 8935 -GeneralMru
```

The MRU variant has its own finite 110-second worker, 120-second supervisor and
130-second CTest bounds. The original complete entry scene retains its existing
bounds and behavior. Both retain private Windows folders, native desktop and
Discord IPC isolation. No real user profile or Visual Tools work is involved.
The dedicated MRU run completed eight named assertions across two normally
exiting real-entry processes in 35.34 seconds. Six native final-composition
captures include invalid overflow input with disabled acceptance and the restored
16-entry default. The shared C++ test target ran 2866 cases from 287 suites:
2843 passed, 23 skipped and zero failed. Both changed C++ files returned zero
from clang-tidy using a fresh matching compile database; existing included-header
warnings remain and no owned modernize/performance/compiler findings were found.

The native confirmation is the ordinary Windows message box owned by Preferences.
Its PID, private desktop, direct owner, class, standard Yes/No button ID and
visibility/enabled state are verified before input. HTTP tree requests resume
only after that synchronous native dialog closes. Recent-menu checks use an
explicit pointer leave/re-enter so a reused popup's retained hover chain cannot
substitute for a new enter event. Accepted Timecodes loads have a five-second
exact-order disk observation fence; picker closure alone is not treated as proof
that asynchronous adoption and MRU persistence finished. Failed diagnostic runs
remain artifacts rather than passing results; no deadline or oracle was relaxed.

On the same MRU version, the complete generic Preferences scene passed all 13
behavior groups in 87.94 seconds under its unchanged 110-second worker bound.
The original real-entry persistence CTest passed all 27 assertions in 35.49
seconds (36.92 seconds including its supervisor), with two normal process exits
and eight native captures. Its 13 expected command-line rejection cases also
returned the required errors without a visible fallback window.

## Undo Levels

General Undo Levels now edits the existing `Limits/Undo Levels` option with its
original inclusive 2..10000 range and bundled default of 50. All Gac document
history recording paths, including Automation commits, use the shared option
through the existing `SubtitleHistory` service. The legacy headless fallback
remains 100 when the configuration service is unavailable.

The capacity includes the current state: three states allow two Undo actions.
Apply does not eagerly prune existing history; the next new record applies the
new capacity. Shared amendment and Redo behavior are unchanged. The setting is
persistent, but document Undo history itself is not persisted across launches.

The fixed 100-state adapter originated in `dbec38f8c`; `c08da79bb` reused that
constant for Automation records. Reading the same configured limit at all three
record sites closes that runtime gap without duplicating history logic.

The dedicated two-process real-entry scene can be reproduced with:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-gacui-entry-trial/RelWithDebInfo/AegisubGac.exe `
  -ArtifactsRoot build-gacui/artifacts/general-undo `
  -Port 8936 -GeneralUndo
```

It retains finite 110/120/130-second worker/supervisor/CTest bounds and isolated
profiles. The oracle saves after native structural edits, Undo and Redo, checking
the complete ordered Dialogue/Comment sequence, styles and fixed script metadata
rather than inferring history from a configuration value or an enabled button.

The accepted Undo run passed seven named behavior assertions in 23.12 seconds,
with two normal process exits, five native captures and exact saved ASS/event
artifacts at each edit/Undo/Redo checkpoint. The directly affected MRU scene
passed eight assertions again in 33.07 seconds. Complete generic Preferences
passed thirteen groups in 85.68 seconds; original real-entry persistence passed
27 assertions in 33.47 seconds. All original deadlines remain unchanged.
The complete C++ target again passed 2843 cases, skipped 23 and failed none.
All four changed C++ files completed clang-tidy successfully after resource
generation; existing findings outside the changed lines remain.

The first diagnostic Undo attempt sent Open while startup Automation discovery
still owned a modal window and correctly failed to observe a picker. The scene
now observes the live private main window enabled and Automation modal absent
before any input; it does not retry the lost key or relax picker ownership.
That failed run remains separate from the accepted result.

## Save subtitle UI state

General Save UI state in subtitles files now controls the existing
`App/Save UI State` option (default true). Ordinary ASS Save/Save As and Save on
Every Change use the same shared writer policy. Only Video Zoom Percent, Scroll
Position, Active Line and Video Position are filtered by this option; project
media/timeline references, aspect-ratio settings, Automation/export metadata,
styles, events and used extradata remain independent.

The existing workspace pre-save callback now captures the actual grid viewport
and active document row, alongside its existing video/frame/zoom capture, instead
of retaining grid values from the loaded file. Automatic original-file writes
capture the option on the UI thread in their existing request snapshot; their
worker never reads the mutable configuration service. Periodic `.AUTOSAVE.ass`
recovery copies deliberately retain UI state regardless of the ordinary-save
option, so recovery metadata is not discarded.

The manual writer hardcoded UI-state output starting in `dbec38f8c`, and the
original-file automatic writer did the same in `dc3dc356c`. Both now consume the
configured policy without replacing the existing writer or path services.

Reproduce the real-entry save-policy scene from the repository root:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-gacui-entry-trial/RelWithDebInfo/AegisubGac.exe `
  -ArtifactsRoot build-gacui/artifacts/general-save-ui `
  -Port 8937 -GeneralSaveUi
```

This scene has finite 190/200/210-second worker/supervisor/CTest bounds for its
manual Save, Save As, original-file automatic write, periodic recovery and
fresh-process interactions. Existing generic and entry-scene bounds are not
changed. Its 120-event source retains Unicode/comment rows, styles and used
extradata, while actual native grid navigation, video frame/zoom and aspect-ratio
controls supply nonzero state. Recovery is checked against the last captured
pre-save state, not misrepresented as a new periodic viewport capture.

The accepted save-policy run passed all six named assertions in 29.15 seconds,
with two normal real-entry exits and two native final-composition captures.
The manual native scene independently observed row 119, first visible row 108,
video frame 10 at 0:00:00.700 and 50% zoom before Save. The periodic oracle uses
the pre-notification request snapshot: active row 120 with the prior viewport
108/frame 10, while separate native observations show the later viewport 109
and auto-seek to frame 299. This explicitly distinguishes queued state from
subsequent UI movement.

Complete generic Preferences passed thirteen groups in 87.58 seconds; original
real-entry persistence passed 27 assertions in 33.30 seconds. MRU and Undo
specialized regressions also passed. The full C++ target passed 2843 cases,
skipped 23 and failed none. All six changed C++ files completed clang-tidy;
existing warnings outside changed lines remain, with no new owned
modernize/performance findings after the final changed-line fix.

The strict option-only fence starts after a real native Preferences OK commits
the isolated merged profile, asserting every explicitly seeded leaf first.
It does not confuse first-write serialization of default keys with a feature
mutation. Subsequent Apply compares the entire configuration excluding only
`App/Save UI State`; Cancel compares complete raw bytes. Failed diagnostic runs
remain separate artifacts, not successful acceptance evidence.
