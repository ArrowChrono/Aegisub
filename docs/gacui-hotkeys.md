# GacUI Shared Hotkeys and Editor Commands

## Configuration boundary

`hotkey_config::Load` belongs to `aegisub_app_runtime`, not the document core.
Both hosts use the existing `agi::hotkey::Hotkey` parser, persistence, legacy
backup and migration behavior. The extraction retains the existing migration
order, context/key conflict checks, command renaming and completion markers.
It does not install the wx command registry in GacUI.

The GacUI editor loads `hotkey.json` from its isolated runtime user profile.
A valid file, including an empty map, remains authoritative: compiled defaults
are not overlaid into it. Existing version migrations still apply as before.
The optional default bytes accepted by the shared factory are only constructor
defaults for missing/invalid configuration, not a second preference layer.

GacUI extends the compiled defaults with its own `GacUI` context before loading:

| Command | Fresh-profile shortcut |
| --- | --- |
| `gacui/edit/apply` | Ctrl-Enter |
| `edit/redo` | Ctrl-Shift-Z |

This extension is not added to wx's default resource. It therefore does not
introduce an unknown-command entry in wx's shortcut preferences. An existing
valid profile without those entries does not acquire implicit bindings; the
buttons remain available. Hardcoded shortcut hints have been removed.

Matching uses the existing priority: enabled `Always`, focused context, then
`Default`. `Always` obeys `Audio/Medusa Timing Hotkeys`. The exact `GacUI` context
is considered only when the shared scan finds no command at all. A matched but
unsupported command never falls through to a differently named editor action.
In particular, migrated Ctrl-D means `edit/line/split/before`, not plain row
duplication; an unimplemented split is not silently replaced with Duplicate.

## One dispatch path

The editor's buttons, Rows menu and keyboard invoke the same command dispatcher.
Only actual implemented actions are registered:

- `subtitle/new`, `subtitle/open`, `subtitle/save`, `subtitle/save/as`;
- `subtitle/insert/before`, `subtitle/insert/after`;
- `edit/undo`, `edit/redo`;
- `edit/line/delete`, `edit/line/duplicate`, `edit/line/copy`, `edit/line/cut`,
  `edit/line/paste`, `edit/line/paste/over`;
- `grid/move/up`, `grid/move/down`;
- `grid/sort/{start,end,style,actor,effect,layer}`, with optional `/selected`;
- `time/snap/start_video`, `time/snap/end_video`;
- `gacui/edit/apply`, `gacui/edit/discard`, `gacui/subtitle/cancel-load`.

The subsequent background-task increment adds `gacui/tool/check-fonts`, with
no default shortcut. Its read-only snapshot action uses the same guards. The
dropdown is now labelled Tools; existing row entries keep their positions.
See [Background Tasks and Font Checking](gacui-background-tasks.md).

Recognized but disabled, modal-blocked or repeated commands are consumed without
mutation. Unknown commands remain unhandled, with no successful stub. File,
history and structural actions do not autorepeat. Ordinary grid navigation
remains in the grid and keeps its existing repeat/selection behavior.
Row commands require actual grid focus for keyboard invocation; menu actions
do not require grid focus. All routes retain the document/load/draft guards.
The field chooser's open and pending-completion states block owner commands.

## Event and ownership ordering

Pinned GacUI sends both KeyDown and KeyUp through `previewKey`, and its preview
arguments have no event-direction field. Application commands must not be
dispatched there: one gesture could otherwise delete or undo twice.

`KeyboardShortcuts` instead installs a derived `GuiShortcutKeyManager`. GacUI
calls its `Execute` only on KeyDown, before control events. Unhandled input is
delegated to ordinary shortcuts and the previous manager. Construction completes
before attachment; destruction restores the previous manager before releasing
the adapter. The window must outlive the editor/adapter. Nested adapters must
be removed in reverse order, with no independent manager replacement while
they are installed. Editor teardown invalidates its callbacks and detaches
keyboard routing before destroying the chooser and controller callbacks.

## Text and native-key limits

Context is derived from the actual focused composition and control ancestry,
not from the presence of an active subtitle. Text controls take precedence over
grid ancestry. Body and timing fields preserve ordinary text input, selection,
clipboard shortcuts (including Ctrl-Shift-V), navigation and word deletion.
Ctrl-Enter and shared Undo/Redo remain eligible for configured host actions.
Other controls use `Default`; the entire audio/video panel is not treated as a
media keyboard context, because combo boxes and sliders own their navigation.
The subsequent [workspace-media increment](gacui-media-commands.md) adds Audio
and Video contexts only for the exact focused display. It delegates recognized
media operations after the same single shared-map scan, without installing a
second shortcut manager or changing valid user maps. Native menu access keys,
owner popup/character suppression and modal guards are described there.

The converter uses the existing case-sensitive chord vocabulary and
`Ctrl-Alt-Shift-` modifier order. Letters, digits, function keys, named navigation
and numpad operators are mapped explicitly. OEM punctuation uses the current
thread keyboard layout through read-only `MapVirtualKeyExW`; dead-key and
non-ASCII results are rejected. Bare modifiers, unknown keys, IME process/packet
keys and the OS-super modifier are not converted into application commands.

Pinned native events lose scan/extended information. Keypad Enter cannot be
distinguished from Enter, nor can NumLock-off keypad navigation be recovered.
Ctrl+Alt in text controls remains with the control because AltGr cannot be
distinguished safely. These rules do not establish real IME, dead-key, non-US
layout, accessibility or cross-platform acceptance.

## Acceptance boundary

The dedicated smoke uses an injected row clipboard, explicit JSON maps, real
editor/grid controls and native-listener KeyDown/KeyUp IO. The native IO API can
activate its target, so the helper refuses the interactive desktop and requires
the existing private-desktop supervisor. It does not inject global input,
switch desktops or read/write the user's clipboard. A bounded native async
barrier is required: a `Queued` return is not completion. Clipboard-key routing
checks consume events at a text preview sentinel before native clipboard code.

Validation results and remaining gates are recorded in
[the progress tracker](gacui-probe-progress.md). This is an editor-command slice,
not complete wx command, media hotkey, mouse binding or shortcut-preferences UI
parity. Existing native clipboard environment prerequisites and the two deferred
video seek defects are unchanged.
