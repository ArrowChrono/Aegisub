# GacUI ASS syntax style projection

## Boundary

`ApplyAssSyntaxStyle` is a synchronous adapter for an initialized, plain-text
`GuiMultilineTextBox`. The caller supplies an explicit `AssSyntaxPalette` and
invokes it on the control's UI thread. The adapter borrows the control only for
the call; it owns no subscriptions, timers, pending work or editor lifetime.

This is not automatic product highlighting. EditorWindow does not call the
adapter during ordinary editing, and the existing syntax-related Preferences
remain unchanged. Color policy, theme contrast, option bindings and when to
reapply the projection are future consumer responsibilities. The test palette
is deliberately distinctive, not a proposed product palette.

The adapter reuses the shared ASS tokenizer, drawing classifier and syntax
highlighter without a spell checker or karaoke-template mode. Paragraphs are
joined with synthetic ASS line breaks for classification; their original
native text and paragraph boundaries remain intact. UTF-8 token spans are
decoded back to native strings, rather than interpreted as UTF-16 columns.

## Publication and ownership

All projected paragraph runs are built and checked against the original native
text before any live run is replaced. Invalid shared ranges or a changed text
projection fail visibly. Publication replaces the paragraph run lists and uses
the native style-only paragraph notification, not a text edit or history
transaction. Existing paragraph objects, caret, selection and native history
are retained.

The supported input is a plain-text editor, not an arbitrary rich document.
The new runs carry foreground colors only: existing run-level fonts, emphasis,
hyperlinks, images and other rich formatting are not preserved. The adapter
does not load text, clear history, persist configuration or edit subtitle data.

## Behavioral verification

The existing bounded `gacui_editor_smoke` process requires both additional
assertion markers in order:

- `AssSyntaxProjectionPreservesNativeHistoryAndUnicodeRanges` uses a real,
  template-initialized native host. It checks repeated projection over CJK,
  non-BMP and accented text, paragraph boundaries, reverse selection, exact
  foreground spans, invalid drawing syntax, line coordinates, cubic control
  and endpoint coordinates, empty text, zero text/history events and complete
  pre-existing native undo/redo traversal. Its final projected editor is
  repainted and destroyed before the success marker.
- `AssSyntaxProjectionPreservesDocumentAndRendersColors` projects the actual
  EditorWindow body with a supplied palette. Final native captures require
  previously absent TAG-colored pixels, then an exact same-position blue to
  magenta glyph-mask change. It checks unchanged control/caret geometry,
  reverse selection, subtitle text, active row, revision, committed checkpoint,
  dirty state and document undo/redo, without creating body-local history.

The scene emits `ass-syntax-plain.bmp`, `ass-syntax-colors.bmp`,
`ass-syntax-recolored.bmp`, `ass-syntax-native-lifecycle.bmp` and
`ass-syntax-pixels.tsv` under its generated build-artifact directory. The
runner also records the strict result sequence and isolated process outcome.
These checks do not establish automatic highlighting, rich-text preservation,
other platforms, themes or rendering backends.
