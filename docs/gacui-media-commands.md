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

## UI-09 global Help commands

Status: implemented and focused-native accepted in an uncommitted candidate
based on `e1764a000`. This is not a mainline or post-merge acceptance claim.

The default Help menu exposes Contents, Changelog, Visual Typesetting, Website
and Bug Tracker. Visual Typesetting follows Changelog before the separator;
this fifth visible entry is intentional even though the inspected wx default
menu does not mount its registered `help/video` command. About and Log retain
their existing owners. Forums and Check for Updates remain disabled; language
selection and update checking are outside UI-09.

| Command | Preserved destination |
| --- | --- |
| `help/contents` | `https://mirimirim.github.io/aegisite/docs` |
| `help/changelog` | `https://mirimirim.github.io/aegisite/changelog/` |
| `help/video` | `http://docs.aegisub.org/3.2/Visual_Typesetting/` |
| `help/website` | `https://mirimirim.github.io/aegisite` |
| `help/bugs` | `https://github.com/AmusementClub/Aegisub/issues` |

The platform-independent `help_urls` helper is shared with the existing wx
commands and HelpButton manual-page URL construction. Legacy protocol, path,
trailing slash and fragment placement are preserved rather than silently
modernized. wx browser flags remain unchanged; its debug crash gestures are
not copied to Gac.

All five Gac entries use the existing command binding, captions, shared hotkeys
and modal/pending/repeat gates. They are global operations and do not require a
subtitle document. The existing default F1 resolves to `help/contents`; this
batch adds no new default chord and does not override authoritative user maps.
The Windows host owns synchronous default-browser dispatch. Launch failure is
reported through the existing command error sink, not silently retried.

### UI-09 verification record

The independent `build-ui09` configuration is Windows x64 RelWithDebInfo with
wx, GacUI, unit tests, smoke tests and Gac Skia audio enabled. Existing build
folders are not reused for writes. The complete C++ run has 2,832 cases in 281
suites: 2,786 passed, 46 skipped, zero failed or disabled. The four new tests are:

- `help_urls.global_commands_preserve_exact_destinations`
- `help_urls.manual_pages_preserve_trailing_slash_without_anchor`
- `help_urls.manual_pages_insert_slash_before_first_anchor`
- `help_urls.global_commands_reject_unknown_and_near_match_names`

The final candidate04 full `gacui_media_commands_smoke` run passed: one CTest,
32 exact ordered PASS markers and `STATUS passed`, in 42.6763 seconds
(43.2420 seconds outer process time), with no timeout or automatic retry.
The complete marker inventory was read from `media-commands-result.txt`, not
the CTest-truncated JUnit system-out. All three UI-09 markers passed:

- `MediaUi09NativeHelpUrlsAndDefaultF1PreserveDraftHistoryAndMedia`
- `MediaUi09HelpRepeatModalPendingAndLauncherErrorsPreserveState`
- `MediaUi09NativeHelpRemainsAvailableWithoutDocument`

The no-document fixture now constructs an independent default empty document
and fresh Workspace, matching real startup. Only the new Help leaf helper and
fixture setup changed (40 additions, 19 removals relative to candidate03).
All five no-document assertions and three native leaf assertions are preserved
apart from their local owner names; the existing Reset and frozen navigation
and editor-menu methods are unchanged. All five empty-workspace launches have
exact URLs, counts 1 through 5 and unchanged zero revision/committed revision.
The original 15-second scene, 120-second runner and 135-second CTest bounds
remain unchanged. Build04 and the changed smoke TU's full clang-tidy both
completed successfully. No new modernize/performance or analyzer diagnostics
were introduced; retained readability and prior analyzer findings do not imply
a warning-clean build. Unchanged unit/other TU checks were not repeated.

All three predeclared native launches are consumed:

| Attempt | Actual result |
| --- | --- |
| 1: complete media candidate03 | Failed with unhandled C0000005 after 11 PASS markers; no-document and later scenarios did not finish. |
| 2: same-binary CDB | Diagnostic capture only, 71.5781 seconds; first-chance read at 0x90, with offline matching-PDB evidence that metrics Reset received a null file. Not an acceptance pass. |
| 3: complete media candidate04 | Passed all 32 markers, including the corrected no-document setup and all later scenarios. |

The first fixture attempted live `Adopt(empty)` on an already loaded workspace.
That published COMMIT_NEW to a grid observer which assumed a non-null AssFile;
`3044645c3a` introduced that metrics call. The production publication contract
has not established this loaded-to-null conversion as a supported operation.
The observed crash is diagnosed but not repaired: this test-only correction
does not change product code, define an unload operation or silently return
from the failing observer. The first failure, CDB log/minidump and original
EXE/PDB remain preserved. Candidate03 and candidate04 are different harnesses;
no unchanged-harness red/green or post-merge acceptance is claimed.

The native scenarios use a recording launcher. They exercise actual Help menus
and native F1 with the real shared default hotkey map, a multilingual document,
multi-row selection, an unapplied timing draft, simultaneous Undo/Redo, and
loaded/drawn media. They also check repeated input, About and Paste Over
modal/pending boundaries, a throwing launcher, and the no-document state.
They do not prove actual `ShellExecuteW` success/failure, default-launcher
restoration, a browser window opening, or remote page loading. wx interactive,
non-Windows, other locale/DPI and post-merge behavior remain unverified.

All build, static-analysis and native attempt records are retained under
`build-ui09/artifacts/ui09`; individual native fixtures remain under their
runner-created artifact directories. The first build failed because the new
Windows launcher included `shellapi.h` without its Win32 prerequisite; the
corrected candidate built all four requested targets. Initial static-analysis
PCH and generated-header setup failures are retained separately from source
findings. They are not reclassified as passing attempts.
