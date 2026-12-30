# ASS style identity and repair

Style pickers offer portable event names. The Styles Manager exposes every stored definition in file order under the [project compatibility rules](../DESIGN.md). Open [style-demo.ass](ass_samples/styles-manager.ass) in Aegisub to try the Foo and Missing scenario from the [offline prototype](prototypes/styles-manager/index.html). Only the native application reads ASS, evaluates the complete document and writes changes. Scenario switches in the prototype simulate failures and document changes.

## What the author sees

Consider a script with these definitions in file order. The manager shows each position at the right edge of its row. Fonts are included here to distinguish the example records.

| Row | Stored name | Font | Manager status | Ordinary event choice |
| --- | --- | --- | --- | --- |
| 1 | `Default` | Arial | Effective | `Default` |
| 2 | `Foo` | SimSun | Shadowed by row 3 | — |
| 3 | `*Foo` | SimHei | Effective for `Foo`, conflicts with row 2 | `Foo` |
| 4 | `foo` | Microsoft YaHei | Effective | `foo` |
| 5 | `default` | KaiTi | Reachable through a named reset only | — |
| 6 | `*Title` | Arial | Compatibility spelling | `Title` |

The edit box offers four choices. An event stored as `**Foo` selects `Foo` and **Edit style** opens row 3. A user selecting row 2 in the manager edits SimSun. Applying a size change to row 2 keeps that row selected, even though it does not control the appearance of an ordinary `Foo` event.

The desired state is **one physical definition per logical event style, and one independently selectable event style per physical definition**. Multiple events and legacy spellings can reference that same style. A valid style may have zero uses. Preserve exceptions on load and expose them for repair. Opening a document, moving the selection, refreshing a list and saving unrelated edits must leave the stored style names, order and references alone.

## Three distinct questions

| Question | Source of truth | Result |
| --- | --- | --- |
| Which record did the author select? | Ordered definitions in the current script or catalog | One physical row, even if its name and fields are duplicated |
| What does this reference use? | Stored spelling, reference kind, ordered definitions and renderer rules | A definition, fallback or unresolved result for each renderer |
| What should a new event be able to select? | Ordinary event names with an unambiguous, portable target | One choice per effective name, ordered by the effective definition's position |

For identical duplicate bodies, show a single choice and all duplicate rows. If the renderers retain different copies, group them as equivalent for assignment. Ask the user to pick a physical row in the manager before editing either copy. Changing just one copy can make the difference visible.

Keep the raw spelling alongside the resolution. A fallback can produce a visible subtitle while the original reference is still broken. A renderer's built-in default has no editable script row. A generated alias has no independent definition in the file.

### Renderer behavior

The following comparisons use libass 0.17.5 and xy-VSFilter 3.2.0.810 through CSRI on Windows. Each row describes a separate script or event. These are observations for those versions, with styles declared before events. The outcome describes the selected style color, not general pixel equivalence.

| Definitions in order | Event or override | libass | xy-VSFilter |
| --- | --- | --- | --- |
| `Default`, `Foo`, `foo` | Event `Foo` / `foo` | Row 2 / row 3 | Row 2 / row 3 |
| Same | Event `FOO` | Falls back to row 1 | Warns and falls back to row 1 |
| `Default`, `Foo`, `*Foo` | Event `Foo` or `**Foo` | Row 3 | Row 3 |
| Same | `Default` event with `{\rFoo}` / `{\r*Foo}` | Row 3 / event style | Row 3 / event style |
| Same, rows 2 and 3 differ | Event `Foo2` or `Default` event with `{\rFoo2}` | Fallback or event style, row 1 | Row 2 |
| `Default`, `Foo`, `Foo` with different colors | Event `Foo` / `Foo2` | Row 3 / fallback | Row 3 / row 2 |
| `Default`, `default`, `Test` | Event `default` | Row 1 | Row 1 |
| Same | `Test` with `{\rdefault}` / `{\rDefault}` / `{\rMissing}` | Row 2 / row 1 / row 3 | Row 2 / row 1 / row 3 |
| `default`, `Foo` | Event `Default` or `default` | Built-in default | Built-in default |
| `Default`, empty name, `Test` | Event `Default` or empty name | Row 2 | Row 2 |

For ordinary events, remove leading stars and treat case variants of `Default` specially on lookup. Preserve case for other names. Definitions lose leading stars for matching. An empty definition name can participate as `Default`. A lower-case `default` definition keeps its spelling. A bare `\r` restores the event style. A named reset matches the renderer's stored name strictly. A failed named reset restores the event style and remains diagnosable.

**Duplicate names require a second check.** With different bodies, xy-VSFilter can give the earlier definition a generated name. With `Foo2` already occupied, `{\rFoo3}` reached the earlier `Foo` in xy-VSFilter and the event style in libass. Two identical `Foo` definitions did not produce the same `Foo2` effect. Compare the full ordered set, including occupied suffixes and identical bodies. Guessing a `2` suffix from two matching strings is unsafe.

The picker uses the portable choices regardless of the active preview provider. Do not offer generated aliases or fallback-only references as new styles. For an existing reference with divergent targets, show its stored spelling and both outcomes. Offer to inspect the affected rows in the manager. Disable direct editing through the picker when there is no single explicit target. Mark an unverified mapping as unknown. Switching providers must never rewrite a document.

## Using styles

- **Edit box and Styling Assistant.** Share the same choices. Select by resolved identity. Preserve exact case-sensitive completion before prefix suggestions, including `Title` versus `TitleLong`. Keep the original spelling available in the grid and in the details for the current choice. Indicate a missing or divergent reference separately from the selectable list.
- **Assignment.** On an explicit change, write the portable name to the targeted events. Compare each event separately. Reselecting its current logical style preserves an equivalent legacy spelling. Accepting an unchanged choice may advance the assistant without creating history or clearing Redo. Assigning `Default` to a broken reference is a real repair even if the fallback looked identical. A mixed selection updates only rows that need a change.
- **Reset tags.** Use the separate reset rules for completion and reference edits. Never expand a bare `\r` into a named reset. Keep the event's original style as the reset baseline.
- **Literal filters.** Search, timing processing and karaoke timing copy currently compare stored names. Preserve the rows these commands match. Offering `Foo` as an assignment must not silently expand an existing filter from `Foo` to `*Foo`. Keep raw names and ordering visible to Lua, including [karaskel's name lookup and first-style fallback](../automation/builtin/automation_karaskel_auto4.lua).

## Managing definitions

### Window and controls

Keep one [modeless manager](../src/dialog_style_manager.cpp) per main window. Opening it again focuses that instance. The manager stays bound to its own project. A repair preview is modal to the manager. Closing the manager does not replay or discard edits already applied.

Keep the [existing layout](../src/dialog_style_manager.cpp), sizing and command positions. The catalog selector and its New and Delete buttons stay above two comparable name lists. Keep move and sort controls beside each list, transfers and editing commands below, and Help and Close at the bottom. Both lists show original names in file order. On Windows, right-align a muted one-based position such as `#12` at the end of each row in both panes. Place conflict and compatibility icons immediately before the position so every name starts at the same inset. Other platforms use a native text row with the position appended. Each pane counts its own definitions. Renumber after moving, sorting or deleting, retaining selection by physical record. Keep the name first and omit separate columns for font, use counts and status. A healthy script has no extra panel or warning labels.

- **Catalog.** List catalogs by their actual names. Age has no meaning here. If [some records could not be read](../src/dialog_style_manager.cpp), explain the risk of losing unread records on save and protect this catalog from writes. Allow copying readable rows. A load failure is a separate error.
- **Script.** Show the reason alongside each affected name. Use **Shadowed by #12** and **Effective - overrides #11** to identify the relationship. **Clean** reviews every issue, including missing references without a physical definition.
- **Inspection on demand.** Use the **Details** button or the matching context command to inspect definitions and references together. Use **Go to line** to reveal a subtitle without changing its style. The script context menu offers **Issues only** for filtering the list. **Show all** clears it.

Keep the existing window usable at high scaling and with long translations. Let full names wrap in details and confirmations. Use native controls, system colors, translated labels and accessible descriptions. The mockup colors illustrate outcomes. Actual renderer calls are unnecessary for displaying the manager.

### Selection feedback and tooltips

Use the available footer space to the left of Close and Help. Follow the active list and its selection, including keyboard navigation and switching between lists. Moving the pointer alone never changes this information. Refresh it after Apply, a move, deletion, undo or redo. Keep both lists’ selections independent. For a single definition, show the font family, face and size in that order. Use one face label from Regular, Bold, Italic or Bold italic. Keep the footer on exactly one line. Reserve space for contextual buttons, Close and Help. Ellipsize the status at narrow widths and expose its full text through a tooltip and accessible name.

| Active selection | Footer content and actions |
| --- | --- |
| None | Total definitions in that pane |
| One catalog record | Font details only, with no script usage counts |
| One healthy script definition | Font details, distinct event lines and named reset occurrences, or **Unused**, plus **Details** |
| One affected script definition | Font details, concise reason, **Locate effective definition** when shadowed, and **Details** |
| Multiple records | Selection count. In the script, include the number of conflicting definitions when relevant. |

Right-clicking a selected row preserves the selection. Expose the same reference, navigation and review actions from the context menu and keep them keyboard-accessible.

Use overflow help in both lists. Only show a row tooltip when the name or diagnostic text is actually clipped. Show that text in full without repeating the position, font details or counts. Re-evaluate after a resize, font change or display scale change. Dismiss on exit, scroll or selection change. Keep tooltips and accessible names for the icon-only move and sort buttons. Full text must also be available to keyboard and assistive technology users.

### What counts as an issue

The list follows physical file order. Keep stars and case in the original name. Use one-based file positions in diagnostics, even when filtered. An empty name has a localized placeholder. Never include a warning glyph, row number or placeholder in pasted data, style names or serialized output. Show the shadowing relationship first, followed by strict-reset or compatibility information when no conflict takes priority. Details list the other reasons. Renderer disagreements and unknown references appear in the reference view.

Count a physical row once even if several diagnostics apply. Count each event field or named reset occurrence once. Two named resets on one line are two uses on one line. A reference resolved differently by the two backends counts as one disagreement, even if one backend falls back. A reference missing on both counts as one missing use. A bare `\r` contributes no named use. Separate comments from rendered uses. List unresolved references by raw spelling and kind, outside the physical rows. Never create a fictitious style to represent a missing name.

**Issues only** keeps marked definitions in original order, including the effective member of each conflict. Hidden rows leave the selection. If only references are missing, use **Clean** even when the list is empty. Show all restores the full list without restoring hidden selections.

### Inspecting a definition

When opening the manager, select the active event’s unique physical target if one exists. Otherwise leave the selection empty. Later changes to the active subtitle leave the inspected styles selected. Selecting a style never assigns it to the subtitle. **Locate effective definition** selects the winning record and focuses the list. **Go to line** updates the subtitle selection and returns focus to the list. Preserve the inspected definition through a known edit or move. Clear stale selections after replacement or undo. After deletion, focus the list without selecting another target.

Keep the stored name in the details heading. Below it, label the ordinary event choice separately. For row 2 in the opening table, explain that `Foo` uses #3. The footer button locates the effective `*Foo` row. For row 3, show `Foo` as the event choice. For row 5, show **Named resets only**. Display ordinary uses, named resets and comments separately. An occurrence that reaches the row through only one renderer carries that renderer’s name. Inspecting a `\rFoo2` occurrence on line 12 must leave row 2 available even when that line's event style is `Default`. The two results identify the event-style fallback and the generated alias separately. Show the raw parameter, target row and reason in text, including cases where both fonts look alike.

### Commands and keyboard

Each pane has its own selection. A transfer button always names its destination. Clipboard commands use the focused list. The explanation for an unavailable action is visible in the footer and available to assistive technology.

| Selection or condition | Available actions and limits |
| --- | --- |
| No rows | New, paste and import where supported and writable. Review remains available for outstanding issues. |
| One physical row | Edit, duplicate, delete, copy and transfer as permitted by the destination. Double-click and Edit use the same existing Style Editor for the selected physical record. |
| Several rows | Show the selection count and number of affected definitions. Copy, transfer or delete the exact selected rows in file order. Disable Edit and Duplicate. |
| Continuous selection, full list | Move the block up, down, first or last within bounds. Disable moves past either end. Sort applies to the entire writable list and requires at least two rows. |
| Noncontiguous selection or hidden rows | Disable block moves for disjoint selections. Disable all reordering, including sort, while rows are hidden. Explain how to restore the full list. |
| Read-only or partially readable catalog | Allow inspection, clipboard copy and transfer of readable rows to the script. Disable all writes to the protected catalog, including keyboard paste and delete. Show read failures separately from an empty catalog. |

Tab and Shift+Tab move among pane controls, lists, details and footer. Keep native arrow, range and additive selection behavior. Preserve the existing [Delete and platform Copy/Paste bindings](../src/dialog_style_manager.cpp). Input fields keep text editing keys. Delete opens a review of exactly the selected rows and their references. Enter cannot approve a destructive change merely by opening a dialog. Escape cancels the innermost preview or editor first, then closes the manager. Restore focus to the initiator on cancel or the surviving result on success. Status updates must be available without hover or color.

### Diagnostics and editing

| Condition | Indication and action |
| --- | --- |
| Different definitions compete for a name | Mark both the effective and shadowed rows. Show the effect of moving, renaming or deleting either one. |
| Identical definitions compete | Offer a merge preview after comparing all style fields and reference outcomes. |
| A unique starred definition works | Show the compatibility spelling and offer an optional rename. |
| Empty name or a Default variant that ordinary events cannot select independently | Show the fallback and any strict reset uses. Offer a distinct name or an explicit replacement. |
| A reference is missing, divergent or uncertain | Show the raw reference and affected lines. Offer navigation, creation or an explicit target where applicable. |
| `Foo` and `foo` each work, or a valid definition is unused | Treat as valid. A zero use count alone never justifies deletion. |

**Editing and transfer.** Keep the [double-click handlers for both lists](../src/dialog_style_manager.cpp) and the [existing Style Editor](../src/dialog_style_editor.cpp), including its fields, preview, OK, Apply and Cancel. An issue marker never intercepts editing. Apply keeps the editor open. Cancel discards only changes since the last Apply. Keep the same physical row selected on return. Do not introduce a field-specific editor or open repair automatically. Copy, delete and move the selected physical records. An unchanged name may survive a field edit in an already conflicted group. Recheck effects if the edit changes whether two bodies are identical. New names and renames must check both exact duplicates and renderer collisions. An import or paste shows the selected source, exact destination candidates and effective target. Offer a distinct name, explicit replacement of an identified row, skip or cancel. Never infer consent to overwrite the last matching definition.

Copy a batch directly when every name is new and no existing reference changes resolution. Otherwise show the source records, matching destination rows and actions side by side. List changed properties for each replacement, including replacements that retain the same physical target. Skip an identical replacement. A conflicting name blocks acceptance until the author skips that input, enters a unique name or chooses an existing physical row to replace. Two inputs cannot replace the same row. Resolve collisions between incoming records by renaming or skipping one of them. Cancel discards the batch. Skipping all rows leaves no change. A successful transfer reveals the destination rows. A catalog write error preserves the candidate for retry and leaves the published list unchanged.

**Definition changes.** Compare all in-memory properties when deciding whether two bodies match. Include the exact name when deciding whether an edit, replacement or resample changes a definition. For example, spacing values of `-3` and `0` both serialize as zero. Lua exposes the original spacing until an explicit edit or a save and reload. Opening the editor and accepting its rounded display preserves the original values. An explicit edit participates in Undo even when the ASS row stays identical.

Motion tracking checks the definitions reached by the event and its reset tags before applying results. A change to an unrelated definition leaves the result usable. The debug bundle uses the same selection. Perspective retains its own checks on captured geometry inputs.

**External catalogs.** Keep catalog-local case-insensitive collision checks and preserve individual source rows. Preview destination conflicts under the destination's rules. During default document creation, an exact `Default` can replace the built-in definition. A lone `default` must leave the built-in `Default` addressable and retain its own spelling. Diagnose ambiguous defaults before any destructive replacement. Preserve partial catalogs as read-only, with copying of readable definitions available. Catalog publication is independent of document undo. Compare ordered serialized rows with the last loaded or successfully published output to decide whether to write. Preserve the original bytes on an unchanged save, including line endings, blank lines and BOM presence.

Before replacing or deleting an existing catalog, compare its bytes with the exact input last read or published. An unverifiable or changed file blocks the operation. The editor can keep the pending changes, save them under a new name or explicitly discard them and reload. Confirm deletion again after a reload. New catalogs use exclusive publication. Existing-file checks leave a race between the final read and the filesystem operation.

### Deletion and order changes

Use the same comparison as repair. Identify rows by their original positions throughout the review and show proposed positions in the move summary. Evaluate a multi-row action as one change. In the opening example, consider ordinary `Foo` events and a `Default` event containing `{\rFoo2}`.

| Request | What the confirmation must explain |
| --- | --- |
| Delete #2 | Ordinary `Foo` still uses the original #3. The generated alias disappears. The reset loses its xy-VSFilter target even though #2 was shadowed. |
| Delete #3 | Ordinary `Foo` now uses the original #2. The generated alias disappears. Show both the ordinary uses and the affected reset. |
| Delete both | No explicit `Foo` remains. Show the resulting fallbacks and offer a surviving target or an explicit decision to retain broken references. |
| Move #2 below #3 | The original #2 wins. Re-evaluate the generated alias and all affected references even though the text and definition count are unchanged. |

Never propose a row scheduled for deletion as a replacement. Name the final action and count in the confirmation button, for example **Delete 2 definitions**. Keep Cancel as the safe keyboard default. A move with no change in resolution needs no extra confirmation.

## Repair and review

Enable **Clean** whenever there is an issue to inspect. A healthy script leaves it disabled. An unused style alone is not an issue. Open on the inspected group if available. For multiple groups, show the current group and total, a selector for direct access, and **Previous** and **Next**. Keep one group visible at a time. Preserve choices when navigating. Mark chosen groups in the selector and show their names and count before applying. Allow clearing one choice or cancelling the entire review. Apply only chosen groups in one transaction. Include other groups affected indirectly, with a reason. A pending decision must never make another group eligible for silent deletion. Show the definitions and proposed names together, followed by the available repair strategies as radio buttons. Place each reference decision beside its spelling and count in the relevant group. Mark groups with pending decisions in the selector. An unresolved reference can be left alone. When a proposed change alters an ambiguous target, explicitly keep the spelling or choose a destination. Enable the confirmation button only when the selected actions form a valid change. A review with no safe proposal still provides navigation and an explanation. Prefer retaining distinct definitions under unique names. Keep the original document untouched until the author accepts a concrete change.

1. **Choose the scope.** Select a conflict group or missing reference. Show each physical row and its actual uses. Include indirect effects on fallback, generated names and unrelated-looking suffixes.
2. **Choose the intended result.** Rename to preserve both definitions, merge equivalent records, select a new effective definition, create a missing style or redirect selected references. Allow an explicit decision to leave unresolved references untouched.
3. **Preview the complete result.** Re-evaluate the proposed ordered table and every affected event and reset, including unchanged strings. Show old and new names, targets per renderer, affected lines, changes to style bodies and order, deletions and remaining issues. Distinguish unchanged appearance, deliberate visual changes and unknown effects. Report script-visible name or order changes even when colors match. Do not promise equivalence for arbitrary Lua scripts.
4. **Resolve ambiguity.** If renderers disagree, require a target choice for each affected set before changing it. Unsupported or ambiguous syntax cannot be rewritten automatically. Leave it intact and report the limitation. Reordering alone requires confirmation when it changes which definition wins. Avoid a second prompt for a change already shown and accepted.
5. **Apply once.** Revalidate the document and inputs after the preview. If stale, discard the proposal and recompute. Publish definitions, event fields and targeted reset edits in a single document transaction. Preserve unrelated tags and text. Cancel, failure and a no-op leave contents, selection, dirty state and undo/redo history unchanged. One Undo restores the previous definitions, order and references. Redo restores the accepted result.

### Preview states

Move, sort, script transfer, deletion and repair previews compare current and proposed targets side by side. Use one row per reference group. If any result differs between renderers, show libass and xy-VSFilter columns under both current and proposed outcomes. Otherwise combine the renderers. Highlight changed results with a tinted background and bold text. Each target keeps the original position and name, or a new-definition label. The reference column shows spelling changes. Review divergent outcomes first.

Group by reference kind, original and proposed spelling, and the complete pair of renderer outcomes before and after, including fallback reasons. Separate comments. Show distinct subtitle lines and occurrence counts for each group and for the full scope. Two identical resets on one line count as two occurrences on one line. Do not add per-group line totals to obtain the distinct total. Offer all lines in the selected group, 20 per page with direct page access. **View original text** displays the chosen subtitle without changing selection or limiting the scope of the operation. The repair summary counts changed lines, occurrences and comment references separately and flags remaining issues.

| State | Primary action and feedback |
| --- | --- |
| Inspecting only or no changes | Disable Apply. Explain what can be inspected or changed. |
| Pending, invalid or unsafe decision | Disable Apply. Mark confirmed choices and retain valid decisions when switching groups. |
| Ready | Enable Apply with a summary of the exact scope, visible effects and whether the operation changes the script or a catalog. |
| Source changed | Discard stale proposals. Reopen the operation against the current document before accepting. |
| Applied | Close the preview, refresh issues and announce what changed. Keep the manager open. |
| Failed | Report the cause. A failed catalog save offers a retry with the same candidate. |

### Worked repair

Start with `Default` (red), `Foo` (green), `*Foo` (blue). Give the green row the unique name `Foo_old` and the blue row `Foo`. Ordinary `Foo` events stay blue. A `Default` event containing `{\rFoo2}` needs a decision.

| Result for that reset | libass | xy-VSFilter |
| --- | --- | --- |
| Before repair | Red | Green |
| Keep `{\rFoo2}` after renaming | Red | Red |
| Rewrite to `{\rFoo_old}` | Green | Green |

Neither repair preserves both prior outputs. Show this difference before accepting. Keeping a missing reference also keeps its warning. An author who wants the red result can explicitly select `Default` here.

### Native acceptance checks

Use a disposable script with the definitions in the opening table, an event named `Missing` and the reset in the worked repair. Include two named resets on a single line and a comment using the same name.

| Action | Expected result |
| --- | --- |
| Resize the manager with #2 selected, then switch lists | Status stays on one line. Locate effective definition selects #3 without changing the event. Catalog feedback omits script counts. |
| Select #2 and #3, open Details, filter issues and restore the list | Both physical rows remain inspectable. The event and reset counts exclude comments. The filter preserves original row numbers. |
| Choose a repair, visit another group, return and cancel | The choice survives navigation. Cancellation leaves the file and history unchanged. |
| Skip the duplicate group and create the missing style | Only the new definition is appended. Undo restores the original order and references. |
| Redirect the worked reset and create the missing style together | One Undo restores both changes. Redo restores the accepted preview. |
| Give `Default` and `MissingA` events the same `{\rMissingB}` reset, then redirect `MissingA` to `Title` | The second reset now falls back to `Title`. Confirmation stays disabled until the reset decision is explicit. Repeat with reversed line order. |
| Copy case variants to a catalog | The second incoming conflict blocks acceptance. Skipping one row or giving it a distinct name resolves the conflict. Cancel publishes nothing. |
| Replace a specific script definition from the catalog | The chosen row keeps its spelling and position. Undo restores the script while the catalog remains unchanged. |

## Style serialization

After changing public fields, call `AssStyle::UpdateData()` on the candidate before publishing it. The editor checks the name after replacing commas with semicolons. Reference updates use the same substitution. A named reset uses the definition key without the leading compatibility stars. Transfers reject commas in a proposed new name. Font changes are prepared and verified on a copy before `SwapFontState` exchanges the font, weight flags and cached row without allocating.

| Consumer | Representation |
| --- | --- |
| ASS, catalog rows, clipboard and renderer input | Read the cached ASS row. Keep the exact compatibility spelling and ASS colors. Write negative scales, spacing, outline and shadow widths as zero. Line endings and container headers vary. |
| Lua | Read the same row through `raw` and the live values through individual fields. Assignment rebuilds the row from those fields. |
| SSA | Write the V4 fields directly with decimal colors and SSA alignment. SSA omits scale, spacing, rotation, underline and strikeout and has a different set of color fields. |

Copying a definition leaves the source and its cached row untouched. A preview that needs different margins, alignment or a temporary name updates its own copy. Consume references returned by `GetEntryData()` before modifying, swapping or destroying the style.

## Implementation boundaries

Extend the existing [style resolution graph](../src/ass_style_resolution.h) to derive choices, usages and diagnostics from the same ordered definitions. Keep matching and repair preparation independent of wx and renderer availability. The [manager](../src/dialog_style_manager.cpp) owns presentation and user decisions. A row index or borrowed pointer is valid only for the document snapshot it came from. Resolve again on replacement, undo, redo or catalog reload. Never persist a row number or add a style ID to ASS.

Keep definition changes separate from usage changes. Selection changes need only look up the current event. Avoid reparsing all dialogue text during navigation or on each completion keystroke. Keep [ASS compatibility](../src/ass_compat.h), public Lua and SDK contracts, and the distinct [history and selection ownership](../DESIGN.md). This workflow preserves mixed-content catalog editing, serialization caching or live synchronization of the assistant's text.