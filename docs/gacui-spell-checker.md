# GacUI spell checker port

The [dictionary directory Preferences](gacui-dictionary-preferences.md) apply to
new sessions. Applying a new path does not rebuild an already-open spell checker
or replace its pending word, replacement or native selection.

The production `subtitle/spellcheck` command opens the XML-defined modeless dialog after committing a valid editor draft. A repeated command raises the existing instance. The resource uses `ez:Layout`, generated observable `HasWord`, `CanAdd` and `CanRemove` properties, and the SDK selectable `DocumentViewer` for the read-only original word. Completion and backend errors use the existing GacUI notification sink and SDK predefined message dialog.

The dialog reuses `SpellCheckerFactory`, the unchanged Hunspell implementation, and the same ASS `TokenizeDialogueBody`/`SplitWords` pipeline as wx. Dictionary selection and skip settings use the existing options. Readable English display names come from the existing ICU locale metadata, while the original dictionary codes remain the indexed values and persisted preference. Unknown/bogus locale metadata falls back to the code. ICU/CLDR descriptions are not a promise of byte-identical wording to every wxLocale metadata release; the known `en_US` label/code pair is independently checked by the scenario. Ignore-all and replace-all are exact-word, per-dialog maps. Dictionary additions/removals use the existing custom dictionary persistence. Cancellation closes the session without reverting already accepted replacements.

Scanning starts at the active editor caret, wraps to the beginning, and checks the starting line again from its beginning, matching wx traversal. Override tags, drawing tokens and ASS line-break escapes are not spelling candidates. The scanner keeps UTF-8 token byte ranges; selection and post-replacement caret bookmarks are converted to UTF-16 code units for the GacUI editor, including supplementary characters. Explicit replacements have their own undo entry; consecutive automatic replacements during a single search share the existing history coalescing mechanism. No shared spelling or history algorithm is changed.

The Gac-only document adapter validates the current revision, active dialogue identity, complete text and replacement range before mutation. Document and active-line signals mark the displayed word stale; the next dialog action prepares the owner input and restarts scanning rather than applying the old word replacement. Timing/metadata-only changes retain the current word when its identity and complete text remain unchanged; the session retains no borrowed dialogue pointer between callbacks. Undo, reload and removed rows therefore cannot leave a stale pointer eligible for replacement.

The modeless owner remains editable. Before each traversal or mutation, the dialog asks the editor to prepare its current input using the existing Unicode/IME, loading and timing/audio boundaries. Valid pending timing is committed; invalid/incomplete input blocks the action without dropping the draft or bookmark. The XML `OwnerReady` property disables the guarded actions and options visibly, while the callback remains the mutation boundary. Owner document events do not synchronously reload the editor from inside a native text-input transaction. Same-active-line spelling selection only refreshes grid/caret projection; accepted text mutations and active-identity changes reload the owner. Every accepted explicit or automatic replacement publishes that refresh immediately, including the last replacement before completion. Cancel/Escape do not prepare or discard unresolved input.

## Native HTTP E2E

Build `gacui-spell-checker-http-smoke` with `AEGISUB_GACUI_AUTOMATION_TRIAL=ON`, `WITH_HUNSPELL=ON` and the existing GacUI host configuration. Run from the repository root:

```powershell
./tests/smoke/run-gacui-spell-checker-http-smoke.ps1 `
    -Executable build-gacui/RelWithDebInfo/gacui-spell-checker-http-smoke.exe `
    -ArtifactsRoot build-gacui/artifacts -CaptureDialogs -Port 8897
```

The runner owns an inactive desktop, isolates the user/local profile and temporary directories, and copies repository-relative ASS and actual Hunspell `.aff`/`.dic` fixtures into its artifacts directory. The native fixture computes the runtime dictionary option as the absolute `dictionaries` directory beneath its artifact working directory, satisfying the existing Windows Hunspell extended-path contract; repository fixture sources remain relative. This fixture setup does not change backend support for relative dictionary paths. It exercises the production editor command and actual SDK HTTP control tree/input, not a fake spelling engine or direct dialog action calls. Missing Hunspell or dictionaries fails the scenario explicitly rather than reporting no spelling mistakes.

The representative script includes metadata, a comment, an uppercase unknown word, override tags, a drawing, an ASS line break, an emoji and an accented word. The runner independently compares every ASS event and the UTF-16 selected range, exercises Ignore/Replace/ReplaceAll/IgnoreAll and custom dictionary Add/Remove, verifies hosted completion, undo/redo, cancel, Escape and reload invalidation, and saves the final ASS. Additional native owner input while the dialog is open covers invalid/valid timing and live body changes. A second representative script exercises terminal Replace and automatic ReplaceAll, comparing complete ASS events, owner body text, actual realized grid label elements and the explicit replacement Undo selection bookmark. HTTP requests have a five-second timeout, individual state waits are bounded, and the supervisor kills the process tree after its 85-second worker deadline. Artifacts include input/final ASS, actual dictionaries, isolated user dictionary, request/response records, published states, `result.json`, `supervisor.json`, `fixture-result.txt`, logs and optional captures.

## Accepted integration evidence

Fresh RelWithDebInfo builds of `AegisubGac`, the Spell fixture, Editor,
Document Ops and Search fixtures passed. Both the direct Spell native run and
its CTest entry completed normally. The related five-test gate includes Editor,
Document Ops and both Search coverage runs; all targets were rebuilt before that
gate. The final full C++ gate ran 2825 cases: 2789 passed and 36 skipped.
Separate-database clang-tidy ran on the changed C++ sources without new owned
modernize/performance findings.

Actual captures were inspected, not inferred from XML generation: the two
label/input rows have independent tracks from the lower suggestion/action panel,
the action column uses natural width and 28-DIP buttons with five-DIP spacing,
and a percentage spacer prevents Cancel from absorbing extra height.

The runtime scenario uses actual Hunspell and native SDK input. It verifies
invalid ordered timing is retained and blocks actions, a corrected draft is
prepared, custom dictionary Add/Remove reaches the persisted file, explicit and
automatic terminal replacements refresh both body and realized grid cells,
and Undo restores complete events and the original UTF-16 word bookmark.
Native Cancel/Escape, reload invalidation and the final saved ASS are included.

A second real dictionary is selected through its observed native popup row.
The British dictionary accepts `typo`, so its next misspelling is independently
expected on row 2 rather than the US dictionary's row 0. Actual popup identity,
loaded dictionary log, complete untouched events and pristine history accompany
the label/code check. This proves a backend switch, not just an option change.

The fixture input literals use canonical unpadded event margins because the
production serializer prints integer values. A same-word dictionary removal
waits for exactly one native action sequence increment and the final capability;
title/geometry publication differences are reconciled with exact identities and
finite waits. These fixture corrections do not alter shared production spelling,
serialization or timing behavior.

Incomplete IME/body input, dictionary I/O failures, suggestion double-click,
Help, multiple DPI/resizing and closing with a pending asynchronous load remain
explicit coverage limits, not claimed passes.
