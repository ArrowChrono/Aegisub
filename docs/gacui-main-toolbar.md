# Main toolbar command bindings

The 29 wx main-toolbar commands retain their existing XML order, eight separators,
icons and tooltip text. All currently registered routes are now bound: 17 Editor
commands and one Media command, Video Jump. Properties, Attachments, Styling
Assistant, Preferences and Video Jump no longer remain dead toolbar entries.

Existing Translation Assistant, Resample, Spell Checker and Shift Times XML menu
placeholders also route through their existing command registrations. Menu,
toolbar and keyboard dispatch reuse capability and modal guards rather than
creating separate document operations.

Preferences close posts only command-state notification after modal completion.
It must not refresh committed metadata over pending actor/effect/layer/margin
text. The complete Preferences E2E preservation oracle exposed that distinction;
the final handler restores Video Jump enablement without rewriting inputs.

The native workspace scenario exercises toolbar Properties edit/Undo, invalid
timing blocking Attachments and subsequent recovery, modeless Styling, modal
Preferences, Video Jump to frame 10 and native return to frame 0. It preserves
subtitle revision and selection and writes five dialog BMPs. Exact supervisor
inventory includes the new check; no old assertion or scene was removed.

The final `build-gacui/media-batch-accepted-native-ctest.log` records 11/11 passes
including Workspace and Media Commands. Current capture directories are recorded
by that run's native producer logs. Styling/Properties/Attachment/Preferences/Jump
compositions require primary original-image review, not only route checks.

Eleven commands remain genuinely absent from both Gac registries and therefore
disabled: zoom in/out, jump to line start/end, select visible, snap scene,
shift-to-current-frame, timing alignment, Automation metadata, ASSDraw and tag
display cycling. Existing zoom primitives are not registrations of those command
names. The separate Tools compatibility menu is not part of wx's 29-command bar;
removing it needs its own reachability audit, not repurposing wx icons.
