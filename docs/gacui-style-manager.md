# GacUI Styles Manager

The owned modeless XML manager remains single-instance and follows the active
dialogue style while leaving the main editor usable. Auxiliary prompts and the
Style Editor block the main owner until their modal completion.
Editor-owned cleanup is deferred until native close completion and checks the
closing instance lifetime and identity before releasing its holder.

The main form uses three actual group boxes, twelve-DIP control typography,
five-DIP spacing and content-derived storage/current columns. It fits its XML
minimum without a fixed large default size and does not expose a resize border.
Movement controls use the existing arrow/up-stop/down-stop/sort bitmap resources
and wx tooltip text. Native fitting rounds outward at the window boundary so
fractional DPI conversion cannot shrink the form below its measured minimum.
Window placement restores and saves physical screen coordinates through the
existing Style Manager Last/X and Last/Y options. An unset position centers on
the owner; restored positions use the wx monitor fallback and work-area clamp.
Width, height and maximize state are not restored for the nonresizable form.

The compiled XML manager presents the same catalog, storage/current multiselect
lists, transfers, New/Edit/Copy/Delete, Import, Clean, five reorder/sort actions,
Close and Help as the wx manager. Keyboard Delete and Ctrl-C/Ctrl-V are scoped to
the style lists; double-click edits a single selected definition. The existing Subtitle menu and main toolbar slot are bound to
`tool/style/manager` with loaded/loading/modal guards and a current font-family
selection model. Closing the modeless manager preserves live editor drafts.

Storage uses `AssStyleStorage` and its existing case-insensitive lookup and
atomic save path. Catalog creation sanitizes the same Windows forbidden name
characters, warns when normalization changes the name, and refuses a
case-insensitive collision. The final catalog cannot be deleted. Catalog
selection remains project metadata without a script undo entry.

Current-script actions use a typed ordered-style snapshot transaction. Dialogue
objects, IDs, selected rows and UTF-16 caret bookmarks are not rebuilt for a
styles-only edit. Deleting a style intentionally does not repair its references.
Clean rebuilds the existing resolution/clean plan, shows its complete copyable
preview, protects strict reset-tag references and publishes one combined
styles/dialogue transaction. Script style editing uses the shared indexed Style
Editor API, including exact duplicate-definition identity and Yes/No/Cancel
reference-renaming decisions. Script lookup retains the last compatible definition;
storage lookup retains the first case-insensitive definition. Conflicts are
rejected before the reference-renaming prompt. The nested editor shares the
manager notification sink for owned-window error presentation; it does not add
an inline error row. Storage editing never alters the script.

Import uses the existing neutral subtitle-format readers, wildcard registry,
encoding detector and an owned asynchronous single-choice bridge for encoding,
FPS and track choices. Closing the manager stops outstanding choice waits and
rejects late publication. ASS/SSA and the existing core readers are available.
TXT now opens the owned pre-worker options form before import; the old explicit
TXT rejection is superseded by the [Manager TXT port](gacui-text-import.md).
Its shared parser/lifecycle limits remain, and this does not enable ordinary
File Open for TXT or claim arbitrary multibyte/multicharacter delimiter parity.
See the [current migration ledger](gacui-migration-ledger.md#tools-dialogs-scripts-and-export).
In the existing MicroDVD
reader, cancelling FPS leaves its default style available; the manager preserves
that behavior and still requires a separate accepted style-import selection.

## Reproduce native acceptance

Run from the repository root with GacUI and smoke targets enabled:

```powershell
cmake --build build-dir --config RelWithDebInfo --target AegisubGac gacui-style-manager-smoke --parallel 2
./tests/smoke/run-gacui-runtime-smoke.ps1 `
  -Executable build-dir/RelWithDebInfo/gacui-style-manager-smoke.exe `
  -ArtifactsRoot build-dir/artifacts -Suite style-manager -TimeoutSeconds 90
```

CTest registers `gacui_style_manager_smoke` with a 105-second bound around the
90-second supervisor. The supervisor supplies an inactive private desktop and
isolated profile/output paths. The process installs and identity-checks the
in-process fake clipboard before any window. All input targets owned windows;
no global input, user clipboard or external Help browser is used by the test.

The scenario uses thirteen styles, compatibility conflicts, Unicode dialogue,
strict reset tags, noncontiguous dialogue selection and caret bookmarks. It
covers owner centering, physical move/reopen persistence, partially and fully
offscreen restoration, catalog naming/deletion, independent persistent storage editing,
multiselect transfer collisions, current style history, Clean confirmation and
copying, reorder/sort enablement, New/Edit/Copy/Delete, injected nested-editor
notifications, compatible script conflicts before rename prompts, rename decisions,
nested primary-color preview/Cancel/Accept with RGB-only ASS input, independent
alpha, and Style Apply Undo/Redo,
multiselect ASS import, actual MicroDVD FPS choice cancellation and unique
clipboard paste. It asserts actual client and ancestor clipping bounds at
startup/minimum sizes and saves complete native composition captures, the final
ASS, final catalog, exact Clean text and supervisor/result/action logs.


The workspace acceptance scenario opens the manager through the existing native
Subtitle menu, raises its singleton through toolbar slot 14, exercises the main
editor while modeless, checks modal child blocking, and closes without changing
its timing draft, body caret, document or history. Manager style replacement and
Clean retire any active transient font preview before staging persistent changes.
