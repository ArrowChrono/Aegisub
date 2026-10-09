# GacUI custom font selector

The GacUI inline `edit/font` entry now uses the custom selector rather than the
old face/size-only entry. It does not call the operating-system font dialog.

The compiled XML resource owns the dialog layout. The controller uses the same
platform-neutral family catalog, preferred-name model, variant policy and live
variant resolver as the wx custom selector. The editable face is the exact ASS
write name; choosing a catalog row retains its family identity so duplicate
aliases do not silently select a different family. Manual input instead uses
catalog resolution, including ambiguous and informational-name classifications.

The selector includes case-insensitive prefix/contains highlighting in an
unfiltered family popup, canonical variant choices, the 0–10000 size range,
bold/italic/underline, the existing optional compact vertical toggle, explicit-
weight/italic replacement permission, and selected-font information with Copy
All. The XML follows the wx custom form: one Font group with an editable family
combo, conditional read-only style combo and numeric spin; centred style
checkboxes and conditional status; a Selected Font Information group with a
read-only multiline field and Copy All inside its lower-right corner; and a
separate OK/Cancel footer. The localized-name and vertical-list preferences are
honored. No native/predefined font dialog is involved.

Inline previews always derive from the entry snapshot. They publish temporary
text changes to the document consumers without creating undo entries or
changing persistent modified state. Cancel, Escape and window close discard an
unsealed preview. OK makes a single final history entry. A revision, selected-row,
active-row, text-selection or rendered-text mismatch invalidates a stale preview
session instead of overwriting a newer edit.

The legacy face/size constructor and accessors remain available. Consumers that
need variants or revertible previews use the typed selection and hook overload.
A commit hook applies the selection once; the completion callback runs after the
owner's modal state is restored and must not apply it again.

## Reproduce native acceptance

Configure the GacUI host and process-test targets with `WITH_GACUI=ON` and
`WITH_SMOKE=ON`, then run from the repository root:

```powershell
cmake --build build-dir --config RelWithDebInfo --target AegisubGac gacui-font-picker-smoke --parallel 2
./tests/smoke/run-gacui-runtime-smoke.ps1 `
  -Executable build-dir/RelWithDebInfo/gacui-font-picker-smoke.exe `
  -ArtifactsRoot build-dir/artifacts -Suite font-picker -TimeoutSeconds 90
```

The dialog fits its initialized intrinsic layout before its first show and
ceil-rounds native client dimensions, so the 130-unit information minimum is
satisfied in the first owned native layout as well as later resized layouts.
`font-information-initial-minimum.txt` records these pre-capture bounds.

The supervisor creates a private, inactive desktop and an isolated output/profile
directory. The process installs and verifies GacUI's in-process fake clipboard
before creating any window. Native keyboard and mouse operations are addressed
only to owned windows; no global input or real clipboard is used.

The representative scenario edits a multi-row Unicode ASS fixture containing a
numeric explicit weight, explicit italic, a named style reset and an unselected
row. It exercises alias ambiguity, case-insensitive search, catalog row identity,
invalid size rejection, variants, explicit replacement permission, underline,
vertical writing, Copy All, live preview, Cancel, one final commit, Undo/Redo and
a stale edit. Action buttons and native targets are checked against the actual
window client bounds and every ancestor composition. The information viewport
uses the available field width as a minimum, independently of the first
paragraph length, while longer nonwrapping lines retain horizontal scrolling. Form screenshots and
bounding/DPI metrics separately verify the wx custom group/row structure.

The scenario also records short/long first-line changes, native End horizontal
scrolling, repeated expand/shrink layout changes, and real catalog-unavailable
information viewports. `font-information-viewport.txt` records actual viewport,
content and suffix-caret geometry alongside native screenshots.

Each run writes `font-picker-result.txt`, `supervisor.json`, native composition
captures for the initial/ambiguous/cancel/commit states, the generated input ASS,
and `font-picker-committed.ass`. The deterministic catalog is supplied through
the existing model boundary; selection policy, controls, document mutation and
history remain the production implementations. This scenario verifies native
chooser and document behavior, not pixel equivalence between subtitle-rendering
backends.

## Shared numeric input

The size field now uses the XML NumericSpinner already used by other Gac forms.
Its range remains 0..10000, decimal places are zero and the step is one. Invalid
or empty text is retained and explained by the status hint; it disables OK and
both step buttons rather than recovering to an earlier size. Correcting the text
restores stepping and preview. At a range edge only the inward step is enabled.
The chooser's public editor/button accessors still address the realized child
controls for owned native and HTTP automation.

The component-reuse Font HTTP scene verifies these cases before continuing the
existing preview, Cancel, complete commit and Undo/Redo oracle. Six fresh HTTP
captures cover the unchanged form, invalid hint, corrected value, Unicode
information scrolling and final Bold Italic selection. See
`gacui-component-reuse.md` for scope and actual acceptance producers.
