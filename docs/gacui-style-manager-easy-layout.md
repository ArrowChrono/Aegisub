# Styles manager easy-layout migration

The Manager window uses easy-layout descriptors for all thirteen authored
Tables: the catalog, side-by-side storage and current-script groups, lists,
bitmap button rails, transfers, action rows and footer. Single-column groups
use columns containing rows; matching-spacing groups share descriptor owners.
The resource is 336 lines instead of 435 and retains seven easy-layout owners.

One explicit Table remains in the reusable prompt. Its named messageCell and
entryCell are GuiCellComposition instances consumed by the controller's
mode-dependent minimum-size policy. Replacing them with descriptor objects or
Bounds would change the generated field types and require a controller change.
The prompt's shared choices/preview cell also keeps its two mutually exclusive
controls. Keeping this Table is a deliberate resource/controller boundary,
not incomplete migration of an otherwise interchangeable grid.

The prompt footer is easy-layout. Its original NoLimit minimum policy, outer
30-DIP row, flexible leading column and two absolute 90-DIP button columns
remain unchanged. Main-window gaps and inset remain 5; list/rail gaps remain
zero. The lists retain 240 by 250 preferred minima, and both five-button
bitmap rails retain 24 by 24 button minima and equal percentage spaces above
and below. No control, font, tooltip, icon or interaction has been replaced.

## Native allocation comparison

A fresh baseline and after-run retain eighteen successful captures with node
visibility, bounds, minimum sizes and minimum policies. All eighteen match
control-record multisets and logical/physical client sizes and DPI. Duplicate
records are counted, not collapsed into a set. Composition ancestry is not a
frozen contract.

Six Manager-window captures additionally match 32 named controls by type,
caption, enabled/visible state, bounds, minimum size and minimum policy. Nine
prompt captures match eight named references, including both named Cells,
across entry, multi-choice import and selectable Clean-preview modes. The
remaining three captures cover nested Colour and FPS choices. All 43 authored
reference names/types and non-layout properties remain unchanged.

At the captured 120 DPI, thirteen images are byte-identical. Five Manager
images differ only in thirty pixels on the bottom antialiased edge beneath
the storage Sort button, with maximum channel delta one. The ten bitmap-button
body crops match exactly in each of the six Manager captures. This is not a
claim of byte equality at every boundary or coverage at every scaling factor.
The ignored build directory retains manifests, original captures, detailed
comparisons and the repeatable comparison script.
