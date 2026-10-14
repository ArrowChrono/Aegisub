# Discord Rich Presence

The optional C++ integration connects to the local Discord desktop client over
IPC. It does not require the Discord Social SDK, .NET, a bot, an access token,
or an OAuth login.

## Configuration

Open **Preferences > General > Discord** and configure:

- **Application ID**: the public ID of an application registered in the
  [Discord Developer Portal](https://discord.com/developers/applications).
  Official builds use `1546931732245123245`; forks can override it.
- **Application display name**: the name displayed on Discord; defaults to
  `Aegisub`. An empty value also uses `Aegisub`.
- **Large image asset key**: the Discord Developer Portal asset key used for
  the large Presence image; defaults to `aegisub`.
- **Connect to Discord**: enables publishing. This is disabled by default.

Apply the changes to connect or update the presence without restarting.
Discord must be running and its activity sharing must be enabled. The settings
page reports connection status. Application IDs are public identifiers, not
credentials. A valid ID is still required when connecting without an SDK.

## Display And Timing

| Discord field | Value |
| --- | --- |
| Application name | Configured application display name |
| `details` | Subtitle filename, with all parent directories removed |
| `state` | Aegisub's elapsed time in this run, updated when the minute changes |
| `timestamps.start` | Start of the current subtitle session |
| `assets.large_image` | Configured Discord asset key |

Discord's `Playing` activity may still show a generic gamepad icon in compact
status surfaces. The uploaded large asset is shown in the expanded activity
card. Upload the Aegisub artwork in the application's Rich Presence assets and
use the matching key in the setting; the image is not read from the local
filesystem.

Discord advances the subtitle timer itself. Opening or creating another subtitle
starts a new session. Saving, saving under another name, automatic reloading,
renaming the application, and refreshing the elapsed-minute text preserve the
subtitle start time. Unsaved documents display `Untitled subtitles`.

In the wx host, each project window keeps its own subtitle session. Selecting
another project switches the displayed session; closing it selects the most recently active
remaining project. Foreground/background state is not published, and both
durations continue while the application is in the background.

Discord exposes one current activity per Discord user. Separate Aegisub
processes using the same Application ID therefore compete: the most recent
successful IPC update wins, and independent instances can overwrite one
another's filename and session timer. The current implementation does not
coordinate multiple processes.

The client uses a background I/O thread, coalesces activity changes, reconnects
when Discord becomes available, and resends the latest activity after reconnect.
Disabling the feature or exiting clears the activity and closes the connection.
It is not started by headless commands. Controlled GacUI IPC E2E fixtures use
only injected private endpoints.

## Building

`WITH_DISCORD_PRESENCE` defaults to `ON`. Set it to `OFF` to omit the module and
the wx settings page. The GacUI page remains present but unavailable. The
implementation uses the existing Boost.Asio and JSON
dependencies; it does not add a runtime SDK library.

Windows uses named pipes. Unix platforms use local sockets in the runtime and
temporary directories, including common Flatpak and Snap locations.

The `discord_presence.*` C++ tests cover the state model. On Windows they also
exercise an isolated named-pipe server to verify the real RPC handshake,
activity fields, reconnect, ping/pong, clearing, invalid frames, and bounded
shutdown without a Discord account or desktop client.

## GacUI host

The GacUI Discord page edits the same four option keys as the wx host. Apply and
OK validate a non-zero decimal `uint64_t` Application ID only when connecting is
enabled. Leading zeroes are accepted; spaces, signs, suffixes and overflow are
not. Disabled configurations preserve the entered text without normalization.
Cancel does not persist drafts. Restore Defaults resets the four keys together
with the other supported Preferences settings.

The connection-status label observes the live C++ client, not the checkbox or an
assumed successful connection. It refreshes while Preferences is open without
reloading pending form input. With no subtitle session it waits without opening
an IPC connection; disabling or closing the workspace clears and shuts down the
client. Builds without `WITH_DISCORD_PRESENCE` keep the fields disabled and show
`Unavailable` rather than silently storing unsupported settings.

`DiscordPresenceSession` is a workspace-owned adapter over the existing pure
C++ `discord_presence::Model` and `Client`; it does not instantiate the wx timer
or controller facade. Document replacement starts a session. Save As, ordinary
edits, Undo/Redo and accepted external reloads preserve its start time. The
external-reload path explicitly marks its replacement as a preserved session;
`COMMIT_NEW` alone cannot distinguish reload from Undo/Redo. Status subscriptions
and timers are detached before workspace destruction.

The Windows Preferences IPC E2E uses a separate controlled named-pipe peer and
an injected, unique `aegisub-discord-e2e-` endpoint. The fixture never uses the
normal `discord-ipc-0` through `-9` discovery addresses, including in its generic
Preferences regressions. The peer records raw protocol frames and bounded
handshake/activity/clear/reconnect observations in the artifacts directory.
These tests require neither a Discord desktop client nor an account and do not
publish activity to Discord. Production builds retain normal local discovery
when users explicitly enable the feature.

### Repeating the controlled Windows E2E

Use a dedicated Windows GacUI build directory with `WITH_SMOKE=ON`,
`AEGISUB_GACUI_AUTOMATION_TRIAL=ON`, and `WITH_DISCORD_PRESENCE=ON`. Do not change
an existing user build's trial setting merely to run the tests. From the
repository root, after configuring that directory with the usual toolchain:

```powershell
cmake --build build-gacui-discord --config RelWithDebInfo --target gacui-preferences-http-smoke --parallel
ctest --test-dir build-gacui-discord -C RelWithDebInfo -R '^gacui_discord_(preferences|document)_http_smoke$' --output-on-failure
```

Building the fixture also builds `gacui-discord-ipc-peer`. The two tests run
serially and keep separate artifacts beneath
`artifacts/discord-preferences/preferences` and `artifacts/discord-preferences/document`.
Each run creates an isolated profile, inactive desktop and unique pipe. The
transaction workflow checks all eight invalid-ID classes, disabled raw values,
leading zeroes, Cancel/Apply/OK/Restore, draft preservation, live status and
Application ID changes. The document workflow uses real New/Open/Save As,
edit/Undo, accepted external reload and native window close.

The peer records single-line JSONL with both parsed `payload` and byte-preserving
`raw_payload`, the eight-byte header, connection number and timestamps. The
scenario independently checks the handshake IDs, PID, basename-only details,
name/assets, nonce acknowledgements, PING/PONG, new clears and session clocks.
Snapshot publication has a 150 ms finite deadline and records transient Windows
replace errors rather than hiding them. Each peer generation has a distinct
snapshot file, so a restarted peer cannot satisfy an observation with stale data.

Observation limits account for the existing C++ client's fixed five-second retry:
private-peer predicates have an eight-second deadline, not a five-second deadline
that races the reconnect itself. HTTP requests remain capped at five seconds;
worker, supervisor and peer total limits are 190, 200 and 180 seconds respectively,
with an outer CTest timeout of 215 seconds. Timeout is failure. The lifecycle
checks age the initial session and wait beyond the one-second publish debounce
before checking unchanged filenames, preventing stale activity from falsely
proving timestamp preservation.

Ordinary activity frames require a matching acknowledgement on the same
connection. The reused client's terminal clear is fire-and-close: it sends a
real null activity and closes after the queued write, without waiting for its
acknowledgement. The controlled peer records that clear even when the reply
encounters the now-closed pipe; only the corresponding terminal null frame may
use this outcome. Other broken writes and timeouts remain failures.

The close scenario sends native `SC_CLOSE` only to the unique window enumerated
on the fixture's owned inactive desktop, with its PID, thread and title checked
again immediately before posting. It verifies the normal dirty-document prompt,
workspace `WindowClosed`, a new null activity when still enabled, and normal
process exit. A synthetic hotkey event alone is not accepted as proof of native
window closure.
The controlled file picker runs a nested modal loop. A native chord that opens
it is sent as separate key-down and key-up operations, releasing the chord on
the active picker before entering its filename. A combined key-press command
cannot release its modifiers until the nested modal call returns; re-entering
another chord while they remain held is an input error, not a Save As failure.

Peer snapshots and protocol/control logs live in a sibling artifact tree,
`discord-ipc/<run-name>`, outside the run's subtitle directory. The protocol
evidence records the relative path to those files. Even a nonrecursive Windows
directory watch can observe metadata changes from a child directory; keeping
continuous snapshot renames merely in a child folder is insufficient. The
Discord workflows also avoid unrelated audio/provider observation modes, whose
continuous logs would reset the same external-change debounce. UI evidence and
subtitle resources remain in the run directory.
