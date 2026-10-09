# Main toolbar command bindings

The 29 wx main-toolbar commands retain their existing XML order, eight separators,
icons and tooltip text. All currently registered routes are now bound: 18 Editor
commands and five Media commands, including Video Jump. Properties, Attachments, Styling
Assistant, Preferences and Video Jump no longer remain dead toolbar entries.

Existing Translation Assistant, Resample, Spell Checker and Shift Times XML menu
placeholders also route through their existing command registrations. Menu,
toolbar and keyboard dispatch reuse capability and modal guards rather than
creating separate document operations.

Preferences close posts only command-state notification after modal completion.
It must not refresh committed metadata over pending actor/effect/layer/margin
text. The complete Preferences E2E preservation oracle exposed that distinction;
the final handler restores Video Jump enablement without rewriting inputs.

## Earlier registration acceptance

The native workspace scenario exercises toolbar Properties edit/Undo, invalid
timing blocking Attachments and subsequent recovery, modeless Styling, modal
Preferences, Video Jump to frame 10 and native return to frame 0. It preserves
subtitle revision and selection and writes five dialog BMPs. Exact supervisor
inventory includes the new check; no old assertion or scene was removed.

The final `build-gacui/media-batch-accepted-native-ctest.log` records 11/11 passes
including Workspace and Media Commands. Current capture directories are recorded
by that run's native producer logs. Styling/Properties/Attachment/Preferences/Jump
compositions require primary original-image review, not only route checks.

## Video toolbar continuation

Zoom In/Out now use additive 0.125 steps, including custom zoom values, with a
0.125 minimum and the existing representable-geometry limit. They are attached
commands: detached fitting is not changed, and playback is not explicitly stopped.
Line-start/end jumps read committed active-line times through the existing shared
navigation plan; END conversion is not replaced by START seeking. Toolbar,
Video menu and keyboard routes share capability and modal guards.

Native evidence covers actual 456-by-257 viewport geometry at 142.5%, minimum
zoom, CFR start/end frames 25/69, irregular VFR frames 24/68, detached guards,
Ctrl+1 and pending timing preservation. Real grid clicks prepare the active line
and require the edit-box text to match that committed line. Screenshots and
`main-toolbar-video-navigation.tsv` are produced by the workspace scenario.

Six routes remain disabled: snap scene, shift-to-current-frame, timing alignment,
Automation metadata, ASSDraw, and tag display cycling.
The separate Tools compatibility menu is audited in `gacui-tools-menu-audit.md`;
its removal remains a separate layout change.

## Visible subtitle selection

Select Visible stops playback, reads the displayed frame and selects committed
lines using START/END frame boundaries. Like wx, the first matching line becomes
active (comments are not excluded); no match clears selection but retains active.
No source, loading, modal ownership and pending timing drafts prevent execution.
The timing-draft guard avoids silently discarding an unapplied range on selection.

Native coverage verifies the actual toolbar, active edit-box synchronization,
first-match selection, empty matching, and disabled-draft preservation. Selection
legitimately advances the grid projection revision; content snapshots, zero
content/commit notifications and unchanged modified/Undo/Redo states prove it
does not edit subtitles. `main-toolbar-visible-selection.tsv` records this split.
