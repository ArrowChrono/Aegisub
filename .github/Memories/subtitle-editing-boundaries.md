# Subtitle editing boundaries

- In one override block a style reset hides earlier emphasis and color tags.
  Global alpha also hides earlier individual alpha assignments. Edit the active
  channel after the last such assignment and keep shadowed tags in place.
  Toggle `\i1\i0` to `\i1\i1`. Patch only the final argument in source
  bytes. Reserializing the whole line can shorten a later `\b        1`
  and move the end of an earlier selection before byte zero. The
  color picker places the caret at the end of the written value, even when an
  earlier primary color uses the other spelling. At 640×360 and 500 ms,
  libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7 distinguished all four
  controls in `subtitle_edit_ops.active_override_*`. With `\i0(1)` italic is on,
  `\i1\r` clears it, `\rAlt\c&HFF0000&` overrides the reset color and
  `\alpha&H80&\1a&H40&` gives the primary channel 40 hex. See manual 02,
  libass ass_parse.c 567, 749, 805 and 831 and pinterf RTS.cpp 2234, 2267,
  2504 and 2620. The same three backends distinguish the appended
  switch in `\i0\ i(1(0))\i0` and the appended channel in
  `\1a&H10&\ alpha&H80&\1a&H40&` from edits before the padded command.

- At 640×360 and 500 ms, libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7
  matched `\q2` for `\ q2`, `\q0(2)` and `\q(,2)` and matched `\q0` for
  `\q2(0)`. With script wrap 2, `\q0\q` restored a soft line break. The
  opposite wrap mode differed in each control. `\ p1` and `\p0(1)` both
  drew a rectangle. After `\t(0,100,\p1)` the same drawing was visible.
  With script wrap 0, all three matched `\p1` for `\t(0,100,\p(1))`,
  `\p0` for `\t(0,100,\p1(0))` and `\q2` for `\t(0,100,\clip(0,0,640,360)\q2)`.
  Preserve balanced source ranges for static consumers. Font collection
  enters the transform, while STL skips the full modifier list.
  Keep drawing and wrap independent of a missing font baseline. See manual
  07, libass ass_parse.c 901–910 and pinterf RTS.cpp 2606–2617.

- EBU STL uses one alignment slot per source event before composing overlapping cues. At 640×360 and 500 ms, libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7 matched `\an7` for `{\an7}A{\a3}B`, `\an3` for `{\a3\an7}C` and `\an9` for `{\alpha&H00&\an(,9)\an1}D`. The last command gave different frames in all three cases. See manual 02 line 67, libass ass_parse.c 586–604 and pinterf RTS.cpp 2277–2290. Check both VP and JC in the exported TTI record.
- The source block reader keeps unmatched opening braces in separate literal runs for caret compatibility. An empty pair counts as an override and a comment still occupies the first block. Clear Text keeps the original braces, comments and drawing bytes. Stripping keeps only the complementary plain runs. Neither operation serializes parsed tags.
- A shared font can collapse two distinct Foo definitions into identical
  styles. VSFilter then drops the displaced Foo2 alias and its users fall
  back to Default. Resolve all event and reset references on a staged copy
  before preview and after confirmation, even if Foo2 never referenced the
  definition being edited. Compare ordinals since copied dialogues get new IDs.
- For [local property changes](../../docs/ass-language.md#editing-final-properties),
  restore each alpha channel and each border axis independently. Two runs with
  equal values can have different sources. Keep earlier text untouched when a
  winning tag also reaches that text. Reject a restoration that works for only
  one target. Check the reverse style index against the full usage scan and
  include repeated named resets even when they share one event ID.
- In this wx build, narrow translation keys pass through FromAscii. Keep them
  ASCII. The modal hook must check for children before reading a preview since
  an assertion can open a different dialog with an empty child list.
- SubtitleHistory owns document revisions independently of wx and file I/O.
  SubsController owns file monitoring and autosave. Undo moves the current
  revision while the allocator stays monotonic across branches and documents.
  Opening a document binds its saved baseline to the next allocated revision.
  An amended entry must carry its newly allocated revision through undo and redo.
- Keep PreparedRecord for preflight before Motion Track installation. Keep
  AssDialogueBase snapshots to preserve IDs across replacement. Copying an
  AssDialogue directly creates a new identity.
- SelectionController owns the active dialogue. Its cached ID survives the
  removal of a borrowed row. Reordering preserves identity but changes the
  row saved in ASS project properties and exposed to automation. Refresh the
  position before autosave without adding a selection or history event.
- History bookmarks restore selection, active dialogue and editor caret.
  Selection changes alone update the current bookmark without adding a
  document transaction. For joins and recombination, install the surviving
  selection before recording history and publish it afterwards. Retain the
  removed objects through both document and selection notifications.
- Selection navigation history and the pinned dialogue ID are independent
  of document undo. Grid Shift selection uses a positional anchor. Rebind
  it to the active row after structural edits, preserving it across
  successive Shift gestures and ordinary metadata changes.
- Grid projections have their own revision for layout, selection and frame
  changes. Borrow the source row map for width projection. Keep display IDs
  for scroll restoration through folds and reorderings, skip full width
  measurement for pure sorts, and retire row borrows on document replacement.
  Keep the deferred reveal guard for pre-commit selection notifications.
  On Windows, test both measurement and paint failures against a direct wx
  start. A failed DirectWrite grid must rebuild wx geometry before editing.
- Grid listens to commit details, which run before ordinary commit observers.
  Inject early Motion Apply failures on the details signal to exercise the
  retired state. Font metrics and brushes must update immediately during
  retirement. Project columns and adjust scrolling only after rows rebind.
  The [native fault probe](../../tests/gui-automation/motion-apply-publication-fault.md)
  compares measured line heights on both sides of Undo.
- Language targets are independent of the subtitle provider and installed DLLs.
  Default to libass and VSFilter. Include Mod only on request. An empty set
  keeps syntax and syntactic completion without resolving styles. Mod has
  model and [version-specific frame evidence](../../docs/ass-archive.md#table-3--version-real-frames),
  but no grant for the restricted static rewrites. For operations using
  [CheckTargets](../../docs/ass-language.md#edit-permissions-and-evidence),
  select libass, VSFilter or both. Compare each candidate to each selected family's original. The
  blur cap differs, so preserving 100 and 120 respectively is valid.
  Changing targets must invalidate a pending confirmation even if the original set returns.
- When adding an ASS action, first identify the fact it reads, the intended change and the protected remainder. Use [the existing operation contracts](../../docs/ass-language.md) before adding a parser or granting a write. Source edits accept `\xbord` independently of `\bord`. The `PlanScalars` final-property grant remains limited to `blur`, `bord` and `alpha`. Keep `TargetFailure` details through Lua and export. Omit unavailable values, preserve the rejected row and never return a rejected candidate as applicable text.
- With event border 2 and Alt border 5, edit only B in `{\rAlt\bord9\bord}ABC`. Restore C with `{\bord}` so libass keeps 5/8/5 and VSFilter keeps 2/8/2. A fixed 5 breaks VSFilter and a fixed 2 breaks libass. Check C and unselected events after save/reopen, then undo once. Distinguish the [R02 source query](../../tests/tests/lua_assfile.cpp#L103) at byte 12 from [the macro](../../tests/gui-automation/automation-neutral-runtime/fixtures/ass-cycles.lua#L222) sampling C in the edited candidate. Never transfer offsets between fixtures.
- Restoring the final value may still change line behavior. Inserting the first `\fs` can raise pinterf placement to Soft even after a reset. Surface `PropertyPreview::position_class_changes` without widening the grant or promising a pixel change. Rebind each candidate against its own Text. Hover uses active scrolling, geometry protects recognized malformed or suppressed commands, and operations using `CheckTargets` protect any nonempty Effect. Shared font edits check references and selection separately. See [renderer examples](ass-renderer-boundaries.md).
- ASS language hints are opt-in. Evaluate the active buffer with its own tree
  and the matching event context. Keep static diagnostics separate from the
  sampled hover. Collect tree and evaluation issues together for each event
  version. Keep event-style and named-reset references in display order.
  When Mod can intercept resets through a Lua header, keep the structural
  references but withhold a definite reset destination even for a buffer-only view.
- Missing delimiters point to a zero-width insertion site. For both the marker
  and hover hit test use the related opening delimiter from each selected
  target’s syntax tree. Keep the original site available for insertion.
  A nonempty conflict stays on the rejected command.
- The ASS Problems window owns the scan. Commit details invalidate borrowed
  iteration and style data before another batch. Check request, document,
  revision, targets, event ID and source before navigation. A buffer version
  overrides its committed event, including when the buffer has no issues.
  Recheck the bound editor after synchronous selection notifications. Pass
  UTF-8 bytes directly to TextSelectionController. Keep browsing read-only.
- Duplicate-position previews share the editor's live selection guard and full-event transaction. Keep the filtered problem identity separate from the enabled targets. Only the reviewed intent may be published. Video and style navigation share the first departure and invalidate it on commit, including undo. A point query owns its event cursor and style graph only until invalidation. See [quick fix and video sources](../../docs/ass-language.md#quick-fix-and-video-sources).
- ASS completion uses an STC user list. Its labels can contain spaces and target names. Insert only the suffix of a freshly validated choice. Deleting the prefix first would expose a partial event to history and save-on-change. Keep completion invalidation separate from reference browsing and its return location. Restore the STC anchor and caret explicitly after rebinding, since wxTextEntry sets ordered endpoints. See [editor preview](../../docs/ass-language.md#editor-preview).
- Compare hover anchors, writes, sources and per-field impact before formatting.
  R02 has the same text span but only libass keeps the reset as the border
  source. In O12 only Mod includes fscx in the outer transform's scope.
- Hover reports writes, which can be overridden before any visible text. In
  SplitBorder at 500 ms, X goes from 6 to 8 and Y from 2 to 6. A global alpha
  can write equal bytes over different previous channel sources. Keep each
  field's value, previous source and uncertainty together. A missing video
  time must not be interpreted as the event start.
- A matching history revision and matching bytes do not restore authority to
  a stale menu or modal confirmation. Invalidate on commits and selection
  changes, then check the same view, snapshot, active row, selection, effect
  and document identity before acting. A hover never authorizes a repair.
  See LanguageActions in tests/smoke/subs_edit_stc_smoke.cpp and the
  [renderer notes](ass-renderer-boundaries.md) for timing and parser edges.
- A selection change can keep the same active row. Cancel the parameter list
  immediately because CommitText writes through the current selection. A seek
  happens on every playback frame and should invalidate only the timed hover.
  Preserve static style and position commands during playback. Display BGR
  values in ASS hex so adjacent colors remain distinguishable.
- In `{\bord2\xbord5}ABC` changing the first number affects only Y. Setting
  both axes must also change X. Preserve the explicit override and its spaces.
  Keep strict internal numeric conversion separate from public tag writability.
  The model accepts a narrower grammar than player numeric-prefix parsing.
  [Static border previews](../../docs/ass-language.md#static-border-previews)
  document the three independent mask references and target limits.
- Do not retain live dialogue pointers across confirmation. Resolve selected
  rows again and compare their bytes and event snapshots, including styles.
  BorderStyle 3 draws a box where 1 draws an outline. Capture BorderStyle,
  ScaledBorderAndShadow and both PlayRes and LayoutRes independently. The
  preferred resolution hides LayoutRes changes when PlayRes is present.
  Only promise script-pixel border widths with explicit scaled borders.
  A failed bookmark capture precedes history installation. Swap all text back
  in that case. Once SubtitleHistory assigns the commit ID, a later observer
  exception must leave document and history in agreement.
  With duplicate Outline definitions, VSFilter can resolve Outline2 to the
  displaced style while libass falls back to Default. Recheck both even
  when the text and revision are unchanged. Report the affected target and
  field with the preview and current values. BorderActions in
  tests/smoke/subs_edit_stc_smoke.cpp exercises pre-install failure and undo.
- In `{\bord3\xbord5\ybord3}ABC` both axes supersede the first write.
  Removing that write invalidates the reason to drop the equal Y override.
  When combining cleanup and axis simplification, keep the last shared border
  available even if both axes initially mask it. This lets the same candidate
  reduce `{\blur1\blur2\bord3\xbord3\ybord3}ABC` to `{\blur2\bord3}ABC`.
  Check axis simplification against the surviving prefix, then compare each
  [output copy](../../docs/ass-language.md#comparing-optimized-output-copies)
  directly with the original. Compare decimal spellings after trimming zeros.
  Binary64 equality alone can conflate 9007199254740992 and 9007199254740993.
  The independent libass case uses ordinary widths and separate axis and color
  controls. The large integers exercise only the lexical check.
- ASS serialization uses centiseconds. An unselected 1234 ms timestamp can
  change on readback. Compare milliseconds, extradata IDs and payloads, style
  properties and every event by ordinal before publishing a new file. Parsed
  dialogue IDs are local to the newly read document. Keep editor state and
  project paths out of the exported subtitle. Validate the preset even when
  every selected event is plain text or skipped.
- Keeping both event count and order rules out merging adjacent identical
  lines or fitting frame sequences. Equal text alone says nothing about layer,
  collision order, style references, metadata, effects or local animation time.
  Preserve overlapping fades, transforms and karaoke verbatim. A run-level blur
  budget accumulates against each target's original across the whole event.
