# GacUI Workspace Media Commands and Native Menus

## Scope

The main workspace adds Audio and Video menus and connects already implemented
media operations to the shared hotkey map. This is a host command/focus increment,
not a new playback, seek, provider, waveform or FFT implementation. The existing
audio/video controllers remain the only owners of those operations.

The menu row uses native GacUI toolstrip menus. Audio and Video expose the
framework's `A` and `V` Alt-access keys; leaf items have distinct access keys.
There is no replacement keyboard-navigation framework. General arrow-menu
navigation and complete wx command/preferences parity are not claimed here.
The row takes the skin's intrinsic menu height, not an extra fixed toolbar
budget that collapses the subtitle grid at the existing minimum window size.

## One shortcut resolution

`EditorWindow` retains the single `KeyboardShortcuts` manager and shared
`agi::hotkey::Hotkey` configuration. An optional workspace extension provides a
media-display context and handles commands not owned by the editor. The key is
scanned only once: enabled Always, focused context, Default, and only when no
shared command matched, the existing GacUI fallback. Unsupported matches do not
fall through to a different command or a second scan.

No new default chords are installed. Existing valid or empty user maps remain
authoritative, and live remapping still uses the same map. Shared defaults such
as Ctrl-P, Video Left/Right, and Audio R/H can reach the implemented commands.
Other commands remain available through the menus or an explicit user binding.

Only the exact waveform or video-display focus selects Audio or Video. The
video display is now a focusable custom control, with a normal native mouse
handler establishing that focus. Provider choices, seek/volume sliders, buttons
and their descendants do not become media contexts merely because they are
inside a media panel. Native activation/navigation keys remain with those
controls. Body and timing editors retain typing, selection, navigation,
Ctrl-Space and AltGr protection.

## Supported semantics

This table records the original command increment's subset, not the current
complete inventory. The current dispatcher also includes the later exact audio
consumers described below; the [migration ledger](gacui-migration-ledger.md#audio-video-and-presentation)
separates real operations from missing shared-command routes and acceptance.

| Command | Existing operation |
| --- | --- |
| `video/open`, `video/close` | Existing source open/close and provider choice |
| `gacui/video/cancel-open` | Cancel the current asynchronous open |
| `video/play` | Toggle the coordinated transport; waiting/finishing also count as active |
| `video/play/line` | Play the applied document line |
| `video/stop` | Stop the coordinated transport |
| `video/frame/prev`, `video/frame/next` | Seek relative to the requested frame, not the asynchronously displayed frame; disabled during active transport |
| `audio/open`, `audio/close` | Existing audio open/close and provider choice |
| `gacui/audio/cancel-open` | Cancel the current asynchronous audio open |
| `audio/play/current`, `audio/play/line` | Freeze and audition the current editable timing range |
| `gacui/audio/play-applied-line` | Audition the applied document timing, without applying a draft |
| `audio/stop` | Stop audition and coordinated playback |
| `audio/view/spectrum`, `audio/view/waveform`, `audio/opt/spectrum` | Select or toggle the configured Skia display, when available |
| `gacui/audio/pan-left`, `gacui/audio/pan-right` | Existing half-viewport pan |
| `gacui/audio/zoom-in`, `gacui/audio/zoom-out` | Existing viewport zoom |
| `gacui/audio/fit-selection` | Fit the current range with the existing margin |

The distinction between draft and applied timing is intentional: wx dialogue
`audio/play/line` obtains the current timing markers and freezes them with
PlayRange. It is not the same as the probe's original Play applied line button.
Karaoke's separate whole-line/syllable semantics remain outside this increment.

At source `a69b80fc5`, dynamic-end `audio/play/selection`,
`audio/play/toggle`, `audio/play/to_end` and the before/after/begin/end selection
sections are implemented in `workspace_media_commands.cpp`. They do not silently
alias fixed-range audition; see [playback consumers](gacui-audio-playback-preferences.md#playback-consumers).
Exact `audio/scroll/{left,right}` moves by 128 pixels, and `audio/go_to` centers
without changing zoom. The host-only pan/fit actions remain separate because
their semantics differ. Earlier absent-route descriptions are superseded, not
new runtime acceptance. Missing Shift+wheel amplitude input, navigation/command
compatibility and other retained media gaps are named in the ledger.

## Guards, popups and lifetime

Menu opening refreshes enabled and checked state from the actual controllers.
GacUI collects enabled Alt actions before `BeforeSubMenuOpening`, so root menu
buttons also refresh in `GetActivatingAltHost()` before delegating to the native
implementation. This makes the first keyboard-opened menu work without mouse
prewarming. Root and leaf access keys do not collide: the Audio root uses `A`,
while Play applied line uses `D`, preventing a held root access key from becoming
a playback action after entering the submenu.

Execution checks again, so an item that was enabled before a source/state change
cannot execute against stale assumptions. Only frame steps and viewport pan/zoom
allow repeat; open/close, playback, cancellation and mode changes execute once
per key-down gesture. Recognized disabled/repeated commands are consumed.

Media commands do not apply or discard subtitle drafts or add history entries.
Read-only audition can use a valid draft; applied-line audition continues to use
the document. Invalid/empty ranges stay unavailable. The existing editor modal
and pending-completion guard also protects media commands.

Native GacUI popups are non-activating and can leave keyboard focus in the owner.
The owner must not route its normal application shortcuts through an open popup.
Owned popup detection follows native ownership, excludes tooltips and unrelated
workspaces, and includes closing-but-still-visible popups. Escape dismisses the
popup; ordinary combo dropdown navigation remains native. The character phase
is also protected from leaking into a retained body/timing editor focus. Menu
leaf execution is distinct from this keyboard-only gate: a real leaf click can
still run while its asynchronous close is pending.

Workspace teardown unregisters the extension first, clears the root buttons'
borrowed preparation callbacks, disables/closes/detaches media menus, then
destroys playback and source adapters. The editor restores the
previous shortcut manager. No menu callback should keep a destroyed workspace
or media source alive.

## Validation boundary

The media command smoke uses the existing `OwnedKeyIo` helper and private-desktop
supervisor. It exercises actual controls, native menu windows, the shared hotkey
map, a real subtitle document/history, controlled video pixels and a silent
worker-owned audio player. Fixtures and logs stay in each run's artifact
directory. The process has a 120-second total bound and CTest has 135 seconds;
there is no global input, desktop switch, interactive clipboard or audible
fixture. A direct repeat-flag check supplements, not replaces, native down/up
gestures because the official IO driver rejects duplicate key-down state.

Execution results, failures and exact case names are recorded in the
[progress tracker](gacui-probe-progress.md). This does not close the previously
reported real-video seek defects, dynamic audio timing, native clipboard/IME,
physical A/V synchronization, other GPU/session environments or full migration.
