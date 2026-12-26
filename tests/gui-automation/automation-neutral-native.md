# Native Automation runtime E2E

Run from the repository root after the actual wx executable has finished
building. The artifact argument must be a new subdirectory of
`build-dir/artifacts`:

```powershell
dotnet run --file tests/gui-automation/automation-neutral-native.cs -- build-dir/RelWithDebInfo/Aegisub.exe build-dir/artifacts/automation-neutral-native
```

This .NET 10 Windows scenario launches the real application with a private
profile and the existing `PrivateDesktop` helper. The driver and application
remain on their own inactive desktop. Every native action targets an observed
window of the launched process; the scenario does not use global input,
activate the desktop, or operate on the clipboard. The saved
`private-profile-settings.json` records the two paste command types removed
from the private profile's normal `menu.json`. Normal menu refresh validates
all commands, and these unrelated paste validators otherwise probe the shared
window-station clipboard. Automation and Undo retain normal menu behavior.
The default application configuration and user profile are untouched.

Each headless comparison has a 30-second process deadline.
The driver has a 180-second watchdog and the helper supervises it with a
210-second process limit. Normal waits have ten-second deadlines, host
readiness has a twenty-second deadline, native synchronous messages have
one-second deadlines, and the Lua cancellation loop fails after twenty-five
seconds. A timeout fails the run and terminates only the owned processes.
The run requires exclusive access to its executable and artifact directory;
do not rebuild or replace the executable while it is running.

The checked-in fixture contains four complete ASS events: three dialogue
events and a comment, with Unicode, commas, override tags, different layers,
times, actors, margins, and effects. The Lua script registers seven real
macros and two export filters through the application runtime. Expected accepted
and exported event files are explicit fixtures, independent of the driver.

| Case | Required evidence |
| --- | --- |
| `ValidationAndToggle` | Baseline save equals every original event field. Real menu refresh disables the validation macro and clears the Lua toggle. Highlighting the observed command displays the Lua validation help in the native status bar. No undo history exists. |
| `DialogAcceptAndSelection` | Edits string, multiline string, integer, float, checkbox, and alpha controls in a real mixed-control Lua dialog. Lua verifies their returned types and values, the dropdown selection, and the RGBA default. Save matches the exact accepted events and active-row property. A second real macro inspects the two selected rows and active row before showing an acknowledgement. Validation, dynamic help, toggle, and the named undo entry all change. |
| `DialogCancelRollsBack` | Lua changes the first event, stages a named undo point, changes the tail, and opens a parameter dialog. The driver edits its text and clicks the actual Cancel button. Lua requires a false dialog result and cancels the invocation. Saved events, dirty state, selected/active rows, and the prior undo entry remain intact. |
| `ProgressCancelRollsBack` | Lua stages the same changes and reports title, task, and progress while polling a bounded cancellation loop. The driver waits for the actual task text and clicks its Cancel button once. The complete event, selection, dirty-state, and undo comparisons repeat. |
| `RuntimeFailureRollsBack` | Lua stages changes and raises a distinct error. The actual progress log must contain that error before the driver closes it. The complete rollback comparisons repeat. |
| `UndoAndSave` | Exactly one ordinary Undo consumes the accepted macro entry. Save restores every original event field; validation/help/toggle revert. Another real Lua invocation inspects the restored data and presents its success acknowledgement. |
| `ExportConfigurationAndExecution` | The real Export dialog edits the fixture filter's delimiter-rich UTF-8 prefix, integer, and boolean. The saved order overrides registration priority and skips an unavailable filter. The first export matches all expected event fields and preserves the comment. Saving the live document proves copy isolation and unchanged undo history. Reopening Export reconstructs the dialog from serialized accepted settings; the controls and a second identical export prove readback. After reopening the saved project, the driver explicitly adds the script before a third export verifies disk restoration. |
| `SingleFilterSession` | A fresh project selects only Native Finalize. The same input and script run through `headless run` with a case-insensitive name. Require an empty Lua table, all four expected events, matching summary counts and identical ASS bytes. Also check summary-only runs, missing filters, mandatory configuration, unknown extensions and a locked target. |
| `LegacyFilterNames` | Close the owner first, then load two scripts in each order. Verify the callback and parameter chosen by the same suffixed record, the unresolved pipe tokens and their ordinary save. |

`result.json` has these nine stable names, explicit case outcomes, and the
individual checks. A zero driver exit requires every expected case to contain
at least one check and pass; the driver parses the completed result before
returning zero. Previous completed cases remain distinguishable from an
incomplete later case if the run fails. The result also records scope limits.

Artifacts retain the copied Lua/input/expected fixtures, isolated profile,
all saved and exported ASS documents, event comparisons, menu/help observations,
runtime-error text, action log, driver log, screenshots of real dialogs, and
desktop/process identity records. On failure, `failure.json` and available
window screenshots preserve the observed host state. An unexpected completed
progress log encountered while finishing a macro is captured in
`unexpected-progress-log.json` and its screenshot and fails immediately with
the actual Lua diagnostic. Runtime artifacts may
contain resolved fixture paths, while checked-in sources use repository-relative
paths. No content hashes or integrity manifests are generated.

The driver adds the Lua script manually to the first project. A second project without a
script reference uses the same registered filter. The configuration label
reports the current project filename and Lua checks it again during the slow
export. Both project frames must be disabled during configuration, file
selection and execution. Modal loops still dispatch file-watch notifications.
While the second project runs the filter, the driver modifies the owner's ASS
on disk. It checks that the reload prompt stays out of the running filter,
cancels through the progress dialog and accepts the deferred prompt after
both dialogs close. It checks the second project's save, closes that window
first, explicitly adds the script again after the external reload and verifies the owner's accepted settings. It never posts commands to
disabled frames. The reverse close order is exercised in LegacyFilterNames.

The native host does not load startup autoload scripts or exercise the
Workspace session guard. Modal disabling alone does not prove those contracts;
the separate neutral runtime E2E owns those checks. Existing
`local-script-references-native.cs` covers inert metadata, manager
add/remove/reload, feature publication, and reference save/reopen behavior.
Dropdown and color controls retain nontrivial initial values here; their Lua
readback is checked, but the native color picker is not manipulated.

Ordinary Save As persists the selected names and Lua configuration. The driver
opens a script-free document to unload the owner, then reopens the saved
project, verifies that its macro is absent, adds the fixture through Automation Manager and exports again. Every ASS export must omit project metadata.

### Legacy name compatibility

`Export Filters: Same (1)|Unavailable` selects the installed display name
and retains the missing token. `Automation Settings Same (1): value:stored`
addresses the same current name. Neither record identifies the original
script. The following cases use filters that prepend their tag and value.

| Registration order and input | Observed result |
| --- | --- |
| Two `Same` filters A then B, or B then A | `Same (1)` receives `stored` in B or A respectively, even across separate scripts. |
| A named `Same`, L named `Same (1)`, B named `Same` | Selecting `Same (1)` then `Same (2)` produces `B[default]L[stored]`. |
| Lua `Fix Styles` alongside the built-in | `Fix Styles (1)` runs Lua in English. In Simplified Chinese the built-in has a different name and this selection is missing. |
| `One` and `Two` joined by a literal pipe in a single Lua name | The selection splits into two tokens. The encoded settings key `One#7CTwo` survives, but the callback does not run. |
| Unknown token, ` Leading`, then `Empty` with an empty payload | The leading space after the separator belongs to the name. The empty payload uses defaults. A successful selected export records those defaults. |

Keep the legacy representation for older readers. Even a collision warning
cannot recover the original owner after a script disappears. Fixed built-in
IDs would need a rule for translated names shared with Lua. Script-declared
IDs would need a Lua contract and a downgrade policy. Do not infer either
from paths or translations, or migrate settings on open or cancellation.

### Execution boundaries

| Stage | Interactive export | Automation session |
| --- | --- | --- |
| Selection | Ordered checked names in the registry | One filter in the requested script, case-insensitive fallback |
| Preparation | Select writer and validate all selected settings before running | No configuration request. Lua receives an empty table and supplies any defaults. |
| Processing | Work on a copy and propagate each filter's output frame rate | Work on a copy and summarize events before any output request |
| Output | Accept settings only after writing succeeds | Optional. Create the parent and resolve the writer after processing. |

A missing session filter exits with 42 before invocation. Lua cancellation,
errors and missing mandatory configuration exit with 43. An unknown extension
also exits with 43 after the callback and summary, and may leave a new directory.
A writer failure caught during export exits with 42. Preserve these observable
boundaries when changing either entry point. A GUI-issued automation scenario
uses the session path too.

### Windows driver details

The small native declarations follow the existing driver's `DllImport`
convention without adding an AOT requirement. HWND/HMENU values are borrowed
from the owned application and never released by the scenario. UTF-16 calls,
explicit Win32 BOOL marshalling, pointer-sized message parameters/results,
bounded synchronous messages, and rooted enumeration callbacks are used.
