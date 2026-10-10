# Legacy Gac font override selection repair

## Scope and cause

`72515628c2` introduced `SubtitleDocument::ApplyFontOverride` with an end-position
calculation that added a UTF-8 tag insertion delta to the original UTF-16
selection end, then interpreted that sum as bytes. The start already used a
byte snapshot. Non-ASCII selected spans could therefore retain correct text
but publish a shortened selection and the wrong undo/redo bookmark.

The repair captures both original endpoints in bytes before mutation and uses
each byte endpoint plus the existing active-row delta before converting back.
No tag-writing, font/style policy, transaction or preview behavior changes.
The production chooser calls `ApplyFontSelection`, not this legacy method;
this is not a claim that its native preview had the same defect.

## Test-first app-process scene

The existing editor scene was extended before implementation with two selected
rows having different tag prefixes, mixed CJK, accented text and non-BMP emoji,
plus an untouched comment. Font face/size writes add 19 bytes to the active row
and seven to the other row. Independent UTF-16 literals require the original
range 9..14 to become 28..33, with final insertion point 33. Expected text,
all event fields, identities, selection, script metadata, source-file bytes and
one-step Undo/Redo bookmarks are checked.

An initial test snapshot incorrectly copied `AssDialogue`, whose copy
constructor allocates a fresh Id. The corrected oracle snapshots
`AssDialogueBase`, retaining source identities. This did not remove or relax
the identity assertion. Its failed artifact is retained. With the corrected
oracle and the old production method, the scene failed on the exact bookmark
assertion in
`build-gacui/artifacts/gacui-editor-f7ff96203955463bbd645ca89dce104e/editor-result.txt`.
The subsequent minimal fix passed the complete scene without changing expected
coordinates or text.

The new case calls the document API inside the real application process before
the scene's native editor workflows. It is not native chooser-interaction
coverage. All existing native workflow assertions remain in the strict result
sequence; the runner explicitly expects the added case rather than allowing
unknown extra results or weakening failures.

## Acceptance

- `gacui-editor-smoke` built in RelWithDebInfo and `gacui_editor_smoke` passed
  in 3.58 seconds, with normal process completion. Fresh evidence is in
  `build-gacui/artifacts/gacui-editor-85ac70ecc7cc4014a1432da0d0bb104f`.
- Full C++ has 2,828 passes, 23 conditional skips and zero failures in
  `build-dir/override-unicode-e4-cpp-results.xml`, after configured fixture setup
  and within a 180-second process limit.
- Full-rule clang-tidy succeeded for the changed document and scene through a
  separate compilation database, with no new modernize/performance diagnostics.
- Production AegisubGac was rebuilt. Automation trials remain OFF.

The correction is Gac-local and independent of the exp per-line primitive
relocation. It must not be incorporated as an incorrect unit convention in a
future selected-row preparation API.
