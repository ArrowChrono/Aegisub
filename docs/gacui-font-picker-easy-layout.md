# Custom font picker easy-layout migration

The custom font chooser uses GacUI 1.5 `ez` descriptors for its authored grid
tracks. It does not introduce the system font chooser, new controls, controller
layout construction, or changes to font selection and preview behavior.

## Structural scope

The original form has eight authored tables and twenty-two explicit cells. The
migration replaces those with seven easy-layout roots. The size spinner combines
two nested tables into one two-column, two-row grid; the text field spans both
rows and the existing 20-DIP arrow column retains two equal-height buttons.
The other layouts describe their existing row/column tracks without separate
option lists and numeric cell sites. This is a structure/ownership change, not a
line-count claim: the original XML was already compactly formatted.

All twenty named payloads retain their control types, attributes, fonts, tooltip
content and nested payloads. Group boxes, editable family entry and popup lists,
variant selector, checkboxes, status, selectable information field, Copy All and
the OK/Cancel footer remain the same controls. The existing window size policy,
row/column weights, fixed dimensions and spacing are unchanged.

## Geometry and controller boundaries

Every easy-layout root explicitly uses the original padding and `Border="false"`.
Easy-layout's default exterior spacing is not a drawn group frame and must not
add an inset to the existing form. `GuiEasyLayoutComposition::BuildLayout` resets
its own alignment to the border-dependent inset, which is zero with
`Border="false"`; authored root alignment is therefore not retained. The original
10-DIP outer inset, 8-DIP group insets and first input row's one-sided anchor
instead live on ordinary Bounds boundaries outside the easy-layout roots. Each
boundary has a zero-aligned outer payload and an inner Bounds with the exact
original alignment, so payload attachment cannot overwrite the original inset.
The easy-layout roots inside those boundaries are zero-aligned.

Ordinary payload attachment uses zero alignment. Copy All therefore has an outer
zero-aligned minimum-size boundary while its existing inner right/top anchor and
90-by-28 preferred size remain intact. This preserves the button inside the
information group instead of stretching it across the row. The checkboxes and
status label likewise retain their original implicit control alignment inside
zero-aligned boundaries, rather than acquiring easy-layout payload stretching.

The controller still manages the immediate parent minimum policy of the compact
vertical checkbox and variant selector. Generated easy-layout cell/bounds
ownership must preserve the effect of `NoLimit` when these payloads are hidden;
this requires actual hidden/visible geometry comparison, not only a name/type
check. No production controller changes are part of this migration.

The information control retains its 130-DIP preferred height, selectable mode,
nonwrapping document viewport and the controller's existing viewport-width
listener. Its internal container/viewport tree is not replaced. Its minimum must
hold immediately after the first Show, before any capture or extra rendering.
Long-line horizontal scrolling and short/long/short and resize transitions must
continue to realize complete subsequent-line suffixes without lazy clipping.

## Acceptance boundary

The migration is compared with the accepted pre-migration allocation and bitmap
artifacts at the same native capture points. Comparison includes logical/physical
client sizes, DPI, visible control bounds, payload minimums and minimum policies;
composition depth and ancestry may intentionally change as authored tables are
lowered through easy-layout. All original ancestor containment assertions remain.

Required cases include initial 130-DIP information allocation, group/footer and
Copy All placement, checkbox spacing and compact vertical visibility, exact size
spinner stepping, information selection/copy, horizontal scrolling, repeated
resizing, preview/cancel/accept, live owner behavior, history and caret bookmarks.
The existing finite native suite and consumer checks must pass without weaker
assertions, retries, extra render masking, or compensating font/bounds/padding.

Builds and private-desktop execution are coordinated centrally. The first
candidate lost the original insets because of the easy-layout root alignment
reset; it was rejected despite all five native suites passing. The XML-only
boundary repair restored those original insets without changing controller code,
fonts, padding, bounds values, assertions or capture timing.

The repaired candidate passed all five native suites. All twenty-two Font capture
groups and all eleven Style capture groups match the accepted baseline exactly
for DPI, logical/physical client size and the complete control multiset
(caption, enabled/visible state, bounds, minimum size and minimum policy).
Vertical's direct-parent visibility, bounds, minimum size and minimum policy also
match at every capture, including hidden compact-mode cases. Composition ancestry
is intentionally not an equality requirement.

Primary-agent visual acceptance used the original baseline and repaired bitmaps:
initial layout, long-line End scrolling, resize, short-after-long information and
two hidden Style font cases. Original group insets, the information field, Copy
All/footer placement and hidden controls matched without image masking. The
comparison reports and native captures remain in the build artifacts; formatting
cleanup is separately checked by normalized XML equality and the final native
gate is rerun against the exact source to be committed.
