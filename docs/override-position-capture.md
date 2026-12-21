# Override position capture

`OverridePosition` in `src/subtitle_edit_ops.h` captures a selection endpoint
before a selected-row operation starts rewriting text. It is a data value, not
a document transaction, row owner or preview session.

## Units and lookup

- `original.raw` is the exact input UTF-8 byte position in the complete ASS text.
- `original.plain` counts UTF-8 bytes outside raw brace blocks, including drawing coordinates. Tag insertion uses this coordinate.
- `characters` is the existing ICU character-boundary/grapheme count used for
  other-row projection. It is not a byte, UTF-16-unit or codepoint count.
- `CaptureOverridePosition` computes normalization and counting once.
- `ForLine(line, true)` returns the captured original pair. It does not re-read
  or normalize already-rewritten active text.
- `ForLine(line, false)` maps the grapheme ordinal to the target source byte first, then normalizes that byte for insertion. An ordinal beyond the target clamps to the end.

Hosts convert their native positions before capture and convert the final
operation-specific result back afterward. The helper does not move an active
caret to a visible-text anchor, mutate rows or decide which row is active.

Capture and remapping walk the same display ranges before word splitting. They skip complete override blocks and drawing payloads. An unfinished text override remains literal. A caret inside a complete block counts the preceding text, even if the closing brace lies beyond the caret. Line escapes count as their source spelling for editing.

## Adapter boundary

The wx immediate toggle path captures both range endpoints before its row loop.
Color preparation captures its insertion endpoint before its row loop.
The toggle reads the same effective switch argument as static emphasis export.
For example, `\i0(1)` enables italic, so toggling it writes `\i0`.

Within the chosen block, the editor replaces only the last active assignment
to a channel. A later reset or broader assignment requires a new tag.
Commands with spaces or tabs between the backslash and name contribute
to the current value. The editor preserves those bytes and writes a new
value after the command. Changing primary alpha after `\alpha` leaves
earlier alpha tags intact. The primary color spellings `\c`
and `\1c` share one channel. The picker places the caret after the final
matching tag in the written block. The editor patches the original bytes
and reparses the changed block. Unrelated formatting after the selection
cannot shift its closing tag. The wx host owns commit amendment, Cancel and Undo.

Font insertion-point reads, pristine preview snapshots, identity/lifetime checks,
rendered-versus-committed changes and preview restoration are not unified by this
value. No callback-based batch framework or additional revision state is added.

## Acceptance

The original three capture tests were written before implementation. Their
interior-block projection literals were updated for the separately accepted
counting repair; active identity, frozen capture, Unicode byte units, target
clamping and non-mutation checks remain strict.

RelWithDebInfo builds of `Aegisub` and `gtest-run` passed. Full C++ ran after
fixture setup on an inactive private desktop within a 180-second process limit:
2,789 passes, two conditional skips and zero failures. Evidence is
`build-dir/tests-runtime/override-capture-restored-full-results.xml`.

Both native multirow scenarios passed with complete independent ASS metadata,
actual selection ranges, preview/Cancel, Undo/Redo and normal exit:
`build-dir/artifacts/override-capture-restored-normal` and
`build-dir/artifacts/override-capture-restored-interior`. They do not establish
rendering or glyph correctness solely from serialized text. Changed translation
units received full-rule clang-tidy through the separate `build-tidy` database;
new code introduces no modernize/performance diagnostics.
