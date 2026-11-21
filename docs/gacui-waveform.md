# GacUI Waveform and Timing Drafts

## Ownership and data queries

`AudioSession::RequestWaveform(first_column, column_count,
milliseconds_per_column)` requests a viewport on the shared global column grid.
It returns a new request ID. `WaveformSnapshot()` and the separate
`on_waveform_changed` callback expose `AudioWaveformDataSnapshot`; ordinary audio
position notifications do not copy the waveform vector.

The session worker owns the provider, `CreateInt16MonoAudioDisplaySource` adapter
and `AudioWaveformSummaryCache`. This preserves the existing wx mono conversion
and waveform analysis rather than introducing another analysis implementation.
The cache's independent prefetch scheduler is disabled. UI code receives only
immutable summaries and metadata: neither paint nor input handlers access the
provider, build a cache block, or decode audio.

Each worker iteration handles playback controls and polling before building at
most one 32-column block. More ready blocks continue on subsequent iterations;
an incomplete decode frontier is polled at the existing 25 ms cadence. Waveform
work continues during playback, using the existing provider synchronization also
used by wx. This is not a guarantee of contention-free or uninterrupted audio.

## Readiness, identity and cancellation

- `columns` contains only the ready contiguous prefix, with
  `columns->size() == ready_columns` when present. Before any column is ready the
  pointer can be null. Unknown samples are visibly unavailable, not valid silence.
- While decoding is incomplete, a whole 32-column block must be readable before
  it enters the cache. The existing block planner supplies the exact fractional
  sample boundary. Completed audio permits the final partial block with normal
  EOF padding; the displayed prefix is clipped to the file endpoint.
- `pending` means in-file columns in this viewport are still missing. A viewport
  outside the file can finish with no columns. A display error ends the request
  with its own `error`, without turning it into a playback failure or caching a
  partially failed block. A new explicit request can retry.
- Publications are coalesced and accepted on the UI thread only for the current
  source generation and request ID. Late results from a cancelled viewport or
  replaced source cannot update the view.
- A new request cancels the previous one. Play, Stop and `CancelWaveform` set the
  public request ID to zero and clear `pending`, retaining already published
  columns and their original coordinate metadata. The audio window requests its
  desired viewport again after starting/stopping transitions settle.
- Open and Close immediately clear waveform data. A failed or cancelled Open
  retains the previous audio source, which can be queried again.

Cancellation is checked before and after shared display-source reads, including
between the cache's batched reads. It cannot interrupt a native decoder call
already in progress; that call may delay Stop or shutdown. Shutdown joins the
worker before the UI adapter and borrowed provider resources are destroyed.

## Viewport and resource limits

Requests require nonnegative, non-overflowing global column coordinates,
**1–8192 columns**, and a finite interval from **one sample to 1000 ms per
column**. Invalid requests fail explicitly. The window reserves one request
column for a leading partial global column and visibly limits the viewport span
to the supported resolution. Zoom, horizontal wheel zoom, wheel pan, pan buttons and
Fit line change the viewport without changing subtitle timing.

Duration/cursor conversion divides samples into seconds and a remainder before
multiplying by 1000. This avoids overflow from a very large declared sample
count in an otherwise accepted truncated Wave64; unrepresentable millisecond
values fail explicitly. Floating global column positions are checked against
the integer request range before conversion. An out-of-range viewport clears
its displayed data and shows a zoom-out error instead of being automatically
retried on every playback notification; an explicit representable zoom/pan can
recover. This column limit can matter for ordinary long recordings at
one-sample zoom, independently of subtitle/playback's int32-millisecond bounds.

The summary cache retains its existing budget and eviction policy. Its block
index and touch metadata still scale with the **whole source's global column
count at the selected zoom**, not just the visible width. A bounded request and
bounded cached summary payload do **not** imply constant whole-process memory.

The waveform uses a GacUI Direct2D element in the parent render target; it has no
independent presentation loop. The combined workspace gives the audio pane
210 layout units. The main window starts at 1100 × 1040 with an 820 × 840
preferred minimum, leaving room for the waveform and subtitle editor.

## Paint settings and effective renderer

Direct2D repaints the open waveform when the waveform scheme or marker colors
change. The scheme supplies background, peak, average and zero-line colors for
available columns. Primary ranges take precedence over Selected, Inactive and
Normal ranges. Unavailable columns retain their hatch pattern inside any range.
The ruler uses the scheme’s focused or unfocused UI colors. A built-in scheme
can be used outside the choice list. A missing definition reports a configuration
error and preserves the stored value and any previously loaded palette.

Both renderers use opaque RGB from these existing options:

| Option | Role |
| --- | --- |
| `Colour/Audio Display/Waveform` | Waveform palette and waveform-mode ruler |
| `Colour/Audio Display/Line boundary Start` | Active start boundary |
| `Colour/Audio Display/Line boundary End` | Active end boundary |
| `Colour/Audio Display/Line Boundary Inactive Line` | Other subtitle boundaries |
| `Colour/Audio Display/Play Cursor` | Interaction, playback and video positions |
| `Colour/Audio Display/Seconds Line` | Dotted seconds markers when `Audio/Display/Draw/Seconds` is enabled |

The window selects its renderer at construction. The workspace passes
`AudioWindow::UsesSkiaAudio()` through the editor to Preferences. The build flag
`AEGISUB_WITH_GACUI_SKIA_AUDIO` controls whether the user can choose a renderer
for the next start. In a Skia build, GacUI defaults that choice to enabled
when the key is absent from the user profile. Restore Defaults selects it for
the next start. These preference changes preserve the current view.
`IsSpectrum()` describes the current Skia view mode.

| Build | Selection | Stored `Audio/Display/Skia/Enabled` | Effective renderer |
| --- | --- | --- | --- |
| Skia OFF | Either | Either | Direct2D mono |
| Skia ON | `Configured` | Off | Direct2D mono |
| Skia ON | `Legacy` | Either | Direct2D mono |
| Skia ON | `Configured` | On | Skia waveform or spectrum |

Preferences enables the marker colors and waveform scheme for both renderers.
Waveform style, spectrum scheme, spectrum computation settings and spectrum
cache become editable when the current audio window uses Skia. Confirmed
Restore Defaults preserves those Skia-only values while Direct2D is active.
The waveform smoke records the selected renderer and current source/request in
`waveform-backend.tsv` and retains RGBA captures of the Direct2D color changes.
Its native ruler and marker checks use fixed RGB values and geometric stroke
coverage. See the [Preferences documentation](gacui-audio-colors-preferences.md)
for the currently exposed controls.

## Timing and audition contract

Dragging near a range edge adjusts that edge; dragging elsewhere previews a new
range. Preview is visual only. Release stages the proposed timing in the editor
without replacing an existing body-text draft or its caret/selection.
**Apply text + timing** commits the text and selected-row timing through the
existing shared document history; saving a draft uses the same Apply path.
Discard restores the applied values; Undo/Redo remain document operations rather
than a second waveform history. A rejected timing proposal restores the
authoritative editor range rather than leaving a misleading visual selection.

**Play selection** auditions the staged waveform range without applying it.
**Play applied line** reads the document's committed timing. These audio-only
commands stop A/V coordination through the existing user-command boundary;
coordinator-owned audio commands still bypass that hook. Drawing a preview or
staging a draft does not itself start or stop playback.

Escape, focus loss, disabling/rebinding the view, and unexpected capture loss
cancel an interaction rather than committing its preview. The pinned GacUI
version lacks a routed capture-loss notification, so a window-local Windows
subclass observes `WM_CAPTURECHANGED` and `WM_CANCELMODE`. It distinguishes
GacUI's normal release of native capture before routed mouse-up from unexpected
loss, and is removed with the adapter. This is not a global input hook.
Cancellation also calls the host's public `DisconnectComposition` bookkeeping
API to retire captured-composition/button state, rather than injecting a fake
mouse-up. Ordinary cancellation preserves existing in-control focus where
appropriate; routed focus transfer, disabling and destruction do not restore
focus or interfere with the host's ongoing transfer.

## Shift-wheel amplitude (AUDIO-04)

Shift plus vertical wheel changes amplitude by three positions per complete
120-unit wheel step, accumulating partial steps. Shift takes priority over Ctrl
and `Audio/Wheel Default to Zoom`. Switching between amplitude input and the
existing wheel modes discards partial input from the previous mode. The existing
plain/Ctrl/default horizontal-zoom and horizontal-wheel behavior is retained;
this does not promise that every horizontal modifier combination pans.

The waveform reports a position delta to its owning `AudioWindow`, which calls
the same `SetAmplitude` used by the slider. That owner clamps to 1–100, updates
`Audio/Zoom/Vertical` and the amplitude slider, refreshes the display, and applies
the existing cubic playback-gain mapping only while `Audio/Link` is enabled.
It does not overwrite the independently stored `Audio/Volume`. No second gain,
preference, subtitle transaction or worker owner is introduced. An ownerless
waveform consumes Shift-vertical input without changing options or the viewport.

The focused workflow extends the existing waveform smoke, with explicit Legacy
and Skia CTest variants rather than silent backend fallback:

- `WaveformShiftWheelWithoutAmplitudeOwnerDoesNotPan`
- `WaveformNativeShiftWheelUsesAmplitudeOwnerAndPreservesDraftAndSource`
- `WaveformWheelModifiersKeepAmplitudeAndHorizontalZoomRemaindersSeparate`

It uses native wheel messages in the owning window and retains pending timing,
caret, source/history and analysis identities. The linked/unlinked volume oracle
is independent of the implementation. `waveform-wheel-events.tsv` retains input,
state and actual draw/presentation observations. Skia additionally covers
waveform/spectrum transitions and current drawn-frame amplitude.

The isolated batch is based on `77c5fceaf`; its protocol, test-first patches,
compiled old-behavior binary, build failures and static-review corrections are
retained under `build-dir/artifacts/audio04/`. GUI execution waited until the
concurrent editor diagnostic completed and native resources were free.

The bounded Windows x64 RelWithDebInfo batch ran once per variant: the retained
old-product binary failed at the ownerless Shift-wheel assertion after four
earlier checks passed. The final `gacui_waveform_smoke` and
`gacui_waveform_skia_smoke` each passed all ten ordered checks (3.04 and 3.16
seconds); `gacui_audio_smoke` passed its eight ordered checks (2.55 seconds).
CTest reported 3/3 passed, zero failures, in 8.78 seconds. No automatic retry was
used. The Legacy/Skia traces contain 77/83 rows and 20/22 settled input states,
respectively, with no expected-amplitude mismatch and a final `complete` row.
See `implemented-ctest.xml` and `native-receipts.json` in the batch directory for
the exact result/trace owners. The old-product red does not imply that later
owner/Link/remainder checks ran in that failing process.

Both affected audio targets built. All three changed C++ translation units
parsed successfully with the isolated clang-tidy database, with no new
modernize/performance diagnostic on changed lines. Initial test-compilation and
generated-header analysis failures, plus the equivalent POINT-initialization
cleanup, remain retained. Full C++ unit tests were not run for this audio-only
batch; historical results below are not renewed. Physical wheel hardware,
audible output, other DPI/device combinations and non-Windows hosts remain
outside it. Legacy natural redraw is checked, not independently certified
amplitude pixels; Skia additionally checks current drawn-frame amplitude.

## Validation boundary

The executed wx/core regression used `RelWithDebInfo` and targets `Aegisub` and
`test-aegisub`: wx built and 2,638 tests ran in 269 suites, with 2,602 passed,
36 existing skips and zero failures. Exit was zero in 59.389 seconds under a
300-second supervisor deadline. Records are
`build-dir/artifacts/gacui-waveform/full-cpp-final.log` and
`full-cpp-final.result.txt`; manifest installation remained disabled.

The final GacUI run rebuilt both entries and all ten GacUI smoke executables,
then passed **16/16 selected CTests** (11 GacUI process cases and five core cases)
in 24.85 seconds. `gacui_waveform_smoke` took 2.17 seconds and passed all seven
named checks, including numeric limits and capture bookkeeping. Build/test logs
are `build-dir/artifacts/gacui-waveform/build-final.log` and `tests-final.log`;
the named-check report is
`build-gacui/artifacts/gacui-waveform-e5c9b8efabf344d5b4d7fab89a165c2a/waveform-result.txt`.
The [progress tracker](gacui-probe-progress.md) records their individual scope.

The actual `AegisubGac` main process also launched, responded and closed with
exit zero on an isolated desktop, with no global input or desktop switch.
`build-dir/artifacts/gacui-waveform/main-process/final-run/lifecycle.txt` records
main-window discovery after 194 ms and an 8.0427 ms responsiveness probe. Its
820 x 840 physical resize is a native-lifecycle exercise, **not proof of the
logical minimum layout** or of final presented pixels.

Verify summary values, partial decoding, stale delivery, control cancellation,
draft preservation and history separately from native mouse/capture routing and
actual drawing. Capture cancellation must not leave framework drag/capture
bookkeeping active for a later click. Use finite process deadlines and
window-local messages or routed events; do not move foreground focus or inject
global input. Draw callbacks and metadata alone do not prove final scan-out or
audible playback quality.

This is a mono waveform/timing-draft increment, not spectrum rendering,
multichannel display parity, full wx audio-tool parity, or perceptual A/V
acceptance. It does not resolve the two reported video seek/picture defects or
justify completing the broader host-migration goal.

Related contracts: [Audio Session](gacui-audio-session.md),
[A/V Playback](gacui-playback.md), and [Progress](gacui-probe-progress.md).
