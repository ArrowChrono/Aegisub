# Native local script reference E2E

Run from the repository root with the actual built wx application and a new
artifact subdirectory:

```powershell
dotnet run --file tests/gui-automation/local-script-references-native.cs -- build-dir/RelWithDebInfo/Aegisub.exe build-dir/artifacts/local-script-references-native
```

The .NET 10 Windows driver creates its own inactive desktop through the existing
`PrivateDesktop` helper. It never switches the input desktop, sends global input,
or reads or writes the clipboard. Every native command targets an observed
window owned by the launched host; UI Automation reads and selects the manager's
real list rows. File dialogs use their observed native filename edit and action
button. The Automation menu is read directly from the actual window menu.

The driver has a 180-second total watchdog, supervised by the helper's
210-second process limit. Normal GUI waits take at most ten seconds, host startup
readiness twenty seconds, and text messages one second. Failures preserve the
artifacts and stop only the driver's owned host. Run after the executable build
finishes and do not replace the executable during verification.

| Case | Required behavior and evidence |
| --- | --- |
| `ReferencesStayInert` | Opens an ASS containing valid, malformed, missing and failing script references. Both open and Reload All must leave the manager and macro menu empty without diagnostics. The isolated File menu exposes the existing am/reload command. |
| `ManualAddPreservesOrder` | Adds four scripts from different directories through the manager and checks their order, local flags and macros. |
| `ManagerAddPublishesMacro` | Adds a fifth working script with the real Add/file dialog flow. Checks its appended list position and newly published macro. |
| `ReloadUsesChangedLua` | Changes a physical Lua script's name, description, and macro; selects the original manager row and clicks Reload. Checks the changed row and exact menu contents, then changes the script again and verifies Reload All. |
| `ManagerRemoveUnregistersMacro` | Removes the tail script and checks the remaining rows and macros. |
| `SaveAndReopenReferences` | Checks that Save As retains the original reference string and all events after manual edits. Reopening leaves the manager empty and a second save preserves the same data. |
| `ReopenEmptyClearsMacros` | Manually adds a script, opens an empty ASS and checks that all local rows and macros disappear. Adding a script to this document and saving must leave script metadata absent. |

Fixtures and the isolated English-language profile are generated inside the
artifact directory. The ASS contains two dialogue lines plus a comment with
Unicode, commas, override tags, distinct layers, times, actors, and an effect.
The absolute reference is constructed at runtime. The fixture includes unknown prefixes and empty segments to detect accidental reserialization.

`result.json` contains seven stable case names and individual assertions. A pass
requires all seven cases to have successful nonempty evidence. The driver parses
its own completed result before returning zero. It also retains `driver.log`,
`actions.ndjson`, list/menu JSON observations, manager PNGs, generated Lua and
ASS files, saved/roundtripped ASS, and the helper's desktop/process identity
records. `failure.json` and failure window PNGs are produced when a live host can
still be inspected. Runtime artifacts may contain the fixture's resolved paths.

The scenario validates real wx manager behavior and ASS persistence. It does not
test interactive desktop focus, keyboard accelerators, Lua macro execution, or
the Automation engine's internal implementation.
