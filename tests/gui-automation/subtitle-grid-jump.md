# Conditional subtitle jumps

Run from the repository root with a fresh GUI test profile. Use the [folding scenario setup](subtitle-grid-folding.md) with `subtitle-grid-jump.lua` as the only autoload script and `subtitle-grid-jump.json` as the scenario. The command test needs no clipboard, video or desktop input.

The fixture creates a collapsed group from rows 4 and 6. Selecting rows 1 and 2 excludes actors A and B. The next different actor is C on the hidden comment at row 5. The validators check selection, active row, project position and persistent fold markers through navigation, including failed jumps, history and anchor return. Two undos must remove the fold and fixture.

## Native checks

- With the same fixture, hover over **Subtitle → Jump by Condition** or press Right to expand its submenu. Check that the seven next-line commands appear above the separator and the seven previous-line commands below it. Escape should preserve the pair. Choose the third item by keyboard to reveal row 5, then the third item below the separator to return to row 4. Check both against the directly bound actor commands.
- In a long document, give rows 10 and 11 style A and row 12 style B. Select 10 and 11, Alt-click 12 and scroll it off screen. Jump to the next different style. Only row 12 should be selected and visible. Scroll away and use Ctrl+G to show row 12 again. Back should skip both same-line operations. Also check a different line, a frame and a time in Ctrl+G.
- With video playing, changing active line should stop and seek only when subtitle sync is enabled. Repeat with the target already active, mixed start times, no match and Escape. These should leave playback alone. Check that successful and unsuccessful jumps leave a saved document clean.
