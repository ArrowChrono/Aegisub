# Subtitle search and replacement boundaries

- Foundation owns Unicode folding and optional StringZilla acceleration.
  Core owns subtitle matching, report construction and replacement calculation.
  The GUI and tests link these implementations. The GUI handles navigation,
  error presentation and document commits.
- Core pairs VobSub IDX/SUB by normalized extensionless paths, folding case
  on Windows only. This is a lexical drop heuristic. The GUI chooses the
  first logical subtitle, counts companions and opens the selected file.
- Keep the empty-match cursor in searchable coordinates on an unchanged
  field. The document, active line, row selection, editor selection and
  query listeners invalidate continuation. After insertion, remap the
  original-field cursor on the edited text. Reject only the initial empty
  match so a consuming alternative at that position remains available.
- Preserve the NFC offset map and the distinct plain and tag-skipping
  accessors. Original byte ranges can overlap or change order. Stable
  source ordering puts empty hits before consuming hits at the same start.
- Map the normalized cursor through the hidden intervals for the complete
  field. A prefix ending inside a closed block would expose its opening
  brace and skip the next visible hit. Adjacent hidden blocks share a
  searchable offset. An unfinished tail stays searchable. Skip Tags uses
  raw brace pairs even after a backslash and retains drawing bytes.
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
