# Style Manager confirmation focus E2E

Run from the repository root after building Aegisub, with a **new** artifact subdirectory:

```powershell
dotnet run --file tests/gui-automation/style-manager-confirm-focus-native.cs -- build-dir/RelWithDebInfo/Aegisub.exe build-dir/artifacts/style-manager-focus
```

The driver follows the repository's private-desktop conventions: the real wx host runs on an
inactive desktop, the driver never types on the user's desktop, and every synthetic-input
lease switches to the private input desktop and restores the original desktop, cursor and
foreground afterwards (`input-desktop-evidence.ndjson`). Enter, Tab, Shift+Tab, arrow and
space are real `SendInput` keystrokes, so wx receives them through `IsDialogMessage` exactly
as a human keyboard delivers them. Focus is read from the host thread's GUI state
(`GetGUIThreadInfo`) **inside** the input-desktop lease: keyboard focus belongs to the active
input desktop's queue, and reads from the driver's own desktop report an unset focus.

## Scenario

The fixture defines `Default` plus a duplicate `Foo`/`foo` pair and two events with `{\rFoo}`
and `{\rfoo}` named resets; the storage catalog `Default.sty` pre-seeds a `Default` with a
different primary color. The Styles Manager is opened through the real Subtitle menu. For
each of the confirmation dialogs built by `CreateStdDialogButtonSizer(wxOK | wxCANCEL)` —
Transfer (both directions), Move review, Delete review and Clean review — the run:

1. Requires the Cancel button to own the keyboard focus after the dialog opens
   (`initial-focus.ndjson` records the observation), so merely opening the dialog cannot
   approve a change with Enter
   ([ass-style-identity](../../docs/ass-style-identity.md): Enter cannot approve a change
   merely by opening a dialog; Cancel stays the safe keyboard default).
2. Sends a real Enter immediately and requires the dialog to close with **byte-identical**
   saved subtitles (Save As oracle).
3. Confirms the change explicitly and requires the publication to appear where it belongs:
   the storage-direction transfer in the catalog bytes (against the captured pre-launch
   baseline), the other reviews in the saved ASS.
4. Drives real Tab and Shift+Tab navigation on the Move and Delete reviews and requires the
   dialog to stay open with its acceptance state unchanged.
5. For the Clean review, walks backward with Shift+Tab until it enters the strategy radio
   group on the current decision's radio (the preview's intentional navigation snap) without
   enabling Apply by itself, then forward with Tab, and confirms the strategy with a real
   arrow key before Apply.

The delete review legitimately requires an explicit decision per affected reference; the
driver confirms the pending `wxChoice` decisions through UIA and only then accepts.

Publication oracles compare complete saved ASS files between steps and the catalog against
its pre-launch baseline, so any silent publication is caught regardless of which control
claims the credit. Every check is fatal (`Require`); there are no advisory observations that
could coexist with a passing verdict.

## Evidence

`result.json` carries the full check list; `initial-focus.ndjson` records the observed focus
per phase (and per Tab step during strategy navigation); `driver.log` and
`actions.ndjson` keep the chronological narration; screenshots are not used because owner-
drawn list rendering is irrelevant to the keyboard contract.

The driver has a 180-second watchdog and writes `passed: false` with the failure before
forced cleanup. Artifact directories must be fresh; the private-desktop harness rejects
reuse.
