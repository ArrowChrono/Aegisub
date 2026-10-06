# Style editor easy-layout migration

The style editor form uses GacUI 1.5.0.0 easy-layout descriptors throughout:
the main columns and footer, the eight group boxes, and ten numeric spinners.
The authored resource no longer contains explicit `Table` or `Cell` elements;
it is 805 lines instead of 1006. GacGen builds the ordinary compositions from
the XML. The controller and its model bindings are unchanged.

Independent control containers and spinners retain their own layout owners
where their padding and border rules differ. Descriptor nesting is used within
those owners rather than duplicating arbitrary layout construction in C++.

## Preserved constraints

- The left column retains its 350-DIP minimum; the preview remains 400 by 128
  with its original image element and input/background controls.
- Each spinner has one two-column, two-row grid. The text box spans both rows
  and the arrow column remains 20 DIP wide, without new padding or border gaps.
- Fixed and anchored content keeps a stretched outer payload and the original
  inner bounds. This matters because easy layout stretches ordinary payloads:
  directly supplying the old anchored bounds would stretch margin spinners and
  lose the footer's right alignment.
- Font variant, vertical and warning controls retain direct grid-cell parents
  for the controller's visibility-dependent minimum-size policy.
- All named payload types, contents, fonts, tooltips and event references remain
  unchanged. No interaction logic is moved into the layout descriptions.

## Native acceptance

The existing style editor, font picker, colour picker and styles manager native
suites passed after the conversion. They retain their original assertions and
finite timeout bounds.

Successful captures also record allocations. Eleven representative states cover
initial and edited forms, resize, primary entry, saved size/location restoration,
offscreen clamping, pending metadata drafts, an unknown assigned style, a
nonlocalized font model, and an unmatched overlong family with hidden variants
and a visible warning.

Across these states, control-record multisets, logical/physical client sizes,
DPI and associated composition minimum sizes match the baseline. In eight
style-window states, 75 named controls additionally match by reference, type,
caption, enabled/visible state, bounds and minimum size. All 80 named XML payload
subtrees match after formatting normalization. Composition ancestry and traversal
order are intentionally not frozen, since their simplification is the purpose
of the change; duplicate control records are retained in the comparison.

The captured DPI is 120. Three primary-window images are byte-identical; the
remaining images differ at four or five text-edge pixels with maximum channel
delta two. Original images and unfiltered differences were reviewed, without
claiming byte-level equality for every image or coverage at every scaling factor.

The build directory retains the baseline/after manifests, comparison reports,
reproducible comparison script, bounds and rendered captures. HTTP style-editor
coverage is a separate behavioral migration, not an implied result of compiling
this XML.
