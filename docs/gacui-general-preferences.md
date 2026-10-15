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
