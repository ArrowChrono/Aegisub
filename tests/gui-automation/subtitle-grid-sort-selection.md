# Selection after sorting

Run `subtitle-grid-sort-selection.json` with the matching Lua file as the
only autoload script in a fresh GUI test profile. The scenario checks that
sorting by actor moves C from the first row to the third. The active line,
selection and zero-based project position must agree after sort, undo and
redo. One more undo after undoing the sort must restore the initial document.

## Native range selection

The command scenario does not deliver keyboard or mouse events. For the
native check, use an unfolded grid with all rows visible and actors A, C, B,
D in document order. Keep A fixed at the top so restoring the viewport cannot
move the click target.

1. Select C alone and sort by actor. C is now third.
2. Shift-click A. The selection must include A, B and C. Deleting the
   selected rows must leave only D.
3. Repeat from the original document. After sorting, press Shift+Down.
   Only C and D should be selected. Shift+Up must shrink the range to C.
