# Subtitle search and replacement boundaries

- Keep the empty-match cursor in searchable coordinates on an unchanged
  field. The document, active line, row selection, editor selection and
  query listeners invalidate continuation. After insertion, remap the
  original-field cursor on the edited text. Reject only the initial empty
  match so a consuming alternative at that position remains available.
- Preserve the NFC offset map and the distinct plain and tag-skipping
  accessors. Original byte ranges can overlap or change order. Stable
  source ordering puts empty hits before consuming hits at the same start.
- Keep first-hit search lazy. A later regex complexity error must not
  defeat an earlier valid match. Report query errors at the search UI
  boundary and disarm failed live recomputation without interrupting other
  document listeners.
- Find Next and Replace Next traverse beyond a singleton selection. Find All
  and Replace All respect the exact selection, including an empty selection.
- Keep the query and continuation in the engine. Transfer reports to the
  results panel per operation. Pure searches ignore the replacement history
  so they never expand regex replacements.
- Replace Next expands captures in match-only context. Replace All uses
  search context and prepares every affected field before publication.
  AssDialogueBase copies preserve identity through preparation and undo.
- Share original and final line strings across hits. Keep a line ID index
  for incremental updates. Find reports realign existing hits on edits.
  Replacement reports retain historical ranges and disable edited rows.
  After undo or redo, restore navigation only when every reported ID and
  field agrees with the same snapshot. Identical snapshots cannot determine
  direction. A mixed snapshot or a missing line invalidates the report.
