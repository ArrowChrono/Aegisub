# GacUI dialogue editing and media workspace

## Scope

This stage follows the wx dialogue-timing workflow. Karaoke segmentation and
syllable timing are explicitly deferred. The shared providers, decoding,
waveform/FFT caches, audio players and playback clock policy are reused rather
than forked. Complex-media acceptance and the scoped Opus closure after the `exp` merge
are recorded in [the complex-media gate](gacui-media-seek.md).

The workspace XML still owns the pane skeleton. Its mounted controllers own
commands, text transactions and media lifetimes, not a parallel XML view model.

## Live subtitle body

The explicit-palette [ASS syntax projection adapter](gacui-ass-style-projection.md)
is available for controlled plain-text consumers. It is not wired into ordinary
body editing or the syntax Preferences.

- Body changes write to the shared document and video subtitle snapshot without
  Apply/Discard. The native controls retain their text/caret during the callback;
  no per-keystroke reload or UTF-8/UTF-16 round trip resets native input.
- Consecutive body edits coalesce in shared history. Caret/selection movement,
  row changes, another command, saving and the wx-style 30-second idle boundary
  end the typing transaction. Undo/Redo remain document operations, not a second
  text-control history.
- UTF-16 surrogate input is accepted as a complete scalar, not as two invalid
  intermediate document edits. An incomplete input cannot silently save the
  previous model or authorize a destructive row operation.
- Audio timing remains a distinct pending transaction. Valid pending markers do
  not block row navigation; malformed time fields still guard destructive
  operations. Enter in a time field commits timing. Saving validates pending
  timing before writing. Body Undo and a manual audio commit are separate steps.
- Generic Apply/Discard buttons are not part of the visible editor. Their
  internal command aliases remain for compatibility with earlier probe callers;
  they no longer govern body text.

### Shared-history integration boundary

The existing shared history's fast dialogue amendment can retain an old entry
revision. A newly added host regression exercises typing twice, saving, typing
again and Undo: the saved checkpoint must become clean again. This exposes an
inherited core issue rather than an Opus or GacUI rendering issue.

Until a core correction is supplied by the main experimental branch, the host
uses the existing full-snapshot amendment path for coalesced live edits. Content
notifications still identify the changed rows. This is a correctness-preserving
adapter choice, with a document-copy cost; it is not a separate history engine
or a claim that the shared fast path has been fixed.

## Dialogue Audio Box

The configured display remains the shared Skia/OpenGL content renderer,
composited in the parent GacUI Direct2D transaction. Native controls surround the
display; mouse and keyboard commands do not access providers from the UI thread.

| Interaction | Contract |
| --- | --- |
| Left click/drag | Set the start or grab a nearby physical marker; honor drag timing and the configured dead zone |
| Right click/drag | Set the end boundary |
| Alt drag | Translate the selected line ranges without replacing their individual durations |
| Ctrl marker drag | Move coincident displayed boundaries as one pending transaction |
| Shift | Invert the configured snapping preference for the gesture |
| Timeline drag | Pan without editing timing |
| Edge drag / hover | A captured pointer outside the view scrolls on the owned UI timer; release/cancel/source retirement stops it. Hover focus is opt-in |
| Middle pointer gesture | Seek through the workspace video coordinator |
| Wheel / Ctrl-wheel | Scroll versus zoom according to the wx default-to-zoom preference; horizontal wheel uses its natural direction |
| Zoom trackers | Horizontal zoom uses the wx piecewise level scale; vertical zoom is independent of playback gain unless linked |
| Gain/link | The wx cubic curve is used: position 50 is unity and 100 is gain 8 |
| Timing commands | Previous/next, lead in/out, 10 ms start/length adjustment, commit/stay/next/default, auto commit and auto next |
| Audition | Selection, frozen current line, before/after/begin/end sections, play to EOF and toggle/stop |
| Display context | Active/selected/inactive ranges, keyframes, pointer/playback position and a separate accepted video-position marker |
| Spectrum CH menu | Input format, mono mixing, computation mode and frequency mapping, using the existing analysis settings |

The normal shared Audio key map is used, including R, S/Space, Q/W/E/D, T, B,
A/F, H, G/Enter, C/V and Z/X or Left/Right. The timing-hotkey toggle affects the
existing Always context; these are application shortcuts, not OS-global hooks.
Native text, combo and slider input keep their own control semantics.

Snapping and inactive-line context are built from the document and accepted
video timecodes. Displayed pending ranges remain distinct per row, so changing a
physical boundary does not overwrite the other endpoint of every selected line.
The audio commit writes all affected rows through one validated history step.
With automatic commit enabled, marker movement updates the document during the
drag, but one gesture remains one Undo step. Ending or canceling a gesture does
not roll back already auto-committed timing, and a late callback cannot retime a
newly selected row.

### Native tooltip lifetime

The new toolbar exposed a use-after-free in the pinned GacUI tooltip delays.
A bounded CDB run identified the delayed `GetTooltipOwner` callback accessing a
destroyed host. The existing fingerprint-checked build-local GacUI adaptation now
cancels all owned delays before native/control destruction, protects separately
disposed owners and detaches borrowed tooltip content before popup replacement.
It also recreates a cached popup whose native window was destroyed, even when a
new owner occupies the same C++ address. The vendor checkout is not edited.

The regression forces real pending delays rather than depending on sleeps and
checks actual native popup visibility/ownership, independently removed controls,
cross-window replacement and deterministic owner-address reuse.

### Audio/video synchronization

Coordinated playback retains the existing real-first-video-draw gate followed
by the worker's audio-start acknowledgement. The current playback identity and
sample timestamp remain the clock authority across seeks; source replacement
or cancellation revokes old identities. Ordinary window/splitter resizing must
not restart that clock.

Selection audition and end-of-selection audition can update their endpoint via
the current worker-owned player's `SetEndPosition`, without restarting playback.
The update carries the exact playback identity; it cannot change a later video
playback or replacement audition. Frozen current-line/current-range commands
do not follow later marker edits. An extension beyond the ready cache frontier
is rejected rather than played as silence.

## Automated acceptance

The process tests have a finite supervisor timeout. The following suites assert
the dialogue contracts directly rather than just checking that controls exist:

| Requirement | Direct suite |
| --- | --- |
| Live input, Unicode, typing coalescence, saved checkpoint and independent timing commit | `gacui_editor_smoke`, `gacui_document_ops_smoke`, `gacui_timing_smoke` |
| Mouse markers, coincident and selected lines, snapping, wheel and edge-scroll cancellation | `gacui_waveform_smoke`, `gacui_skia_audio_window_smoke` |
| Toolbars, native sliders, CH popup, spectrum and mono/stereo channel changes | `gacui_skia_audio_window_smoke`, `gacui_audio_content_smoke` |
| Shared default keyboard commands, frozen/dynamic audition and stale playback authority | `gacui_media_commands_smoke`, `gacui_audio_smoke` |
| Real overlay edits, async media workflow and accepted video/audio clock | `gacui_workspace_smoke`, `gacui_media_workflow_smoke`, `gacui_playback_smoke` |
| Pending tooltip delays, borrowed content and live/retired native popup reuse | `gacui_progress_smoke` |

Run from the repository root using the existing configured build trees:

```powershell
ctest --test-dir build-gacui -C RelWithDebInfo --output-on-failure `
  -L gacui -E '^gacui_native_clipboard_smoke$'
cmake --build build-dir --config RelWithDebInfo --target test-aegisub --parallel
```

The native clipboard suite is excluded to avoid accessing the user clipboard.
The retained complex-media gate is now included after the shared Opus correction
was integrated; it does not stand in for manual UI or physical-device acceptance.

## Detached video

`video/detach` moves the existing video-control subtree between the dock and an
owned secondary window. It does not open a second provider/session or duplicate
the decoder. The GL upload is retained; the Direct2D target and draw
acknowledgement are rebound to the new parent, which must perform a real draw
before coordinated playback can start.

Changing the render host stops active coordinated playback, but not independent
audio audition. Resizing either window does not stop playback. The secondary
window has its own scoped keyboard routing, mirrors the owner's enabled state
for modal safety, and closes by docking back. Main-window teardown retires its
keyboard manager, native callbacks and surfaces before destroying the controls.

The pinned Windows GacUI implementation queues `WM_CLOSE` even for `Hide()`.
The secondary host therefore uses a scoped native hide operation for display
mode changes and docking. A queued user close must not be confused with a hide,
or hide/restore would accidentally dock the video. The original resize-repaint
bridge stays on both live render hosts while video is detached.

The `gacui_playback_smoke` case
`PlaybackDetachedVideoRetainsSessionRoutesNativeInputAndDocksOnClose` exercises
actual owned-window input, pixel changes, retained session/playback identities,
resize, display-mode hide/reveal, user close/docking and main-window teardown.
Use **View > Detach video** to toggle the secondary host interactively.

## Acceptance boundary

Native tests use GacUI-owned IO on isolated desktops. They do not switch the
user's desktop, inject global mouse/keyboard input or read the real clipboard.
Pixel checks cover actual composited output where stated, not physical display
scan-out or all GPU/RDP environments. Interactive IME candidate-window placement
and all-device rendering still require manual acceptance.

### Validation record (2026-09-22)

- Built `AegisubGac` and all 20 executables used by the selected GacUI process
  suites in `build-gacui`, RelWithDebInfo/x64. The final 21 selected CTest tests
  passed, including the detached-window lifecycle case (71.37 seconds total).
- Built and ran `test-aegisub` in the existing `build-dir`, RelWithDebInfo/x64:
  2,690 tests from 273 suites, 2,654 passed and 36 existing conditional skips,
  with no failures. Skipped platform/optional-decoder cases are not counted as
  acceptance evidence.
- Changed C++ files were checked against the separate `build-tidy` compilation
  database. No new modernize-/performance- diagnostics remain in the changes;
  existing and dependency diagnostics are not treated as clean analysis.

The final process log is `build-gacui/dialogue-detached-final-tests.log`; the
full C++ log is `build-dir/dialogue-final-unit.log`. This is automated contract
acceptance, not a replacement for the manual IME/device checks above or the
scoped complex-media acceptance recorded separately.
