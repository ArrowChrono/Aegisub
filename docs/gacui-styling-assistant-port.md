# GacUI Styling Assistant

## Contract and ownership

The reference is `src/dialog_styling_assistant.cpp`, `src/command/tool.cpp`,
`src/command/grid.cpp`, `src/subtitle_command_session.h`, and the Styling Assistant
section of `src/libresrc/default_hotkey.json`.

- `tool/style/assistant` raises one modeless, resizable, minimizable window. The
  existing toolbar and Subtitle menu command use the same editor dispatcher.
- The current line is the active dialogue, not the selected set. A style change
  uses a dedicated host-local document adapter and an ordinary metadata history
  entry named `styling assistant`; other selected rows are not changed.
- A list click immediately commits without advancing. A double click commits
  and advances once. Enter accepts and advances; F8 previews by committing without
  moving. The last line is not extended. PageUp/PageDown move existing rows.
- Prefix completion finds the first case-insensitive style prefix and selects
  its suffix. Backspace extends the selection one character to the left before
  normal deletion. Unknown names cannot commit or advance.
- Current-line display is selectable but not editable. The current style is
  selected when the active line changes. Undo/Redo and document replacement are
  observed without retaining borrowed dialogue pointers.
- Audio/video availability, playback, and seek are production workspace
  callbacks to AudioWindow and PlaybackController. Auto-seek is checked before
  an active-line change, against actual native activation. It does not make an
  inactive modeless window seek. Window activation refreshes providers/styles,
  preserves an uncommitted style draft, and seeks when enabled.
- Application hotkeys use the existing key-down-only KeyboardShortcuts manager,
  before control defaults; they are not installed through previewKey. Shared
  user mappings provide both commands and displayed key labels. Loading and
  blocked editor commands also block assistant mutations.
- Existing Styling Assistant X/Y options persist placement, with native screen
  clamping. wx does not persist this dialog's size, and neither does this port.

The layout is XML/easy-layout: Current line above Styles available (left) and
Set style / Keys / Actions (right), then Help at the far left and Cancel at the
far right. Mixed-column subgroups have their own nested layouts and all outer
rows contain an explicit opposite Column. Button minimums are 75 by 28 layout
units. A no-match draft uses a local XML `StylingStyleTemplate`: `InvalidName`
binds the actual background to wx's pink `#FF6C6C` and the caret to black. The
normal background is read from this input's existing template, rather than
hard-coded white; original baseline foreground and caret are saved/restored.
Only the assistant style input uses this template. No global theme is changed,
and no extra feedback label is added. The input document's foreground is black
while invalid and restores its original theme colour after recovery.

Pinned `GuiDocumentLabel` caches caret colour only when installing a template.
State changes therefore reinstall the same local factory through the public
`SetControlTemplate` API, retaining the input controller, text, selection and
focus; XML controls the resulting background/caret colours. Continuous typing
within one state does not reinstall it. The original baseline document is
borrowed read-only, not mutated.

Native Char arrives independently of consumed KeyDown. Suppression is based on
the native VKEY being printable (letters, digits, Space, keypad arithmetic/digits,
OEM punctuation), or Return, not on the length of the stored chord string. This
also covers Shift-A and Shift-OEM chords. The flag resets at every KeyDown; F8,
PageUp and other non-character commands cannot eat the following character.


## Modeless owner-input boundary

The Gac host stages timing while wx commits time-field input as it is typed.
A Styling action therefore first validates the owner's body/IME and timing,
then prepares its valid timing draft without reloading the same active body.
The requested style name and active row/ID/selected rows are captured before
that preparation; the active authority is checked again afterwards. Unknown
style names are refused before preparing timing. A no-op timing write is still
a successful preparation when no uncommittable draft remains.

Accept, Preview, list actions, navigation, activation auto-seek and audio/video
playback use this boundary. Style/list/media controls also show the owner input
validity gate. Navigation loads the new owner's body/time/grid projection only
after the previous draft is safe. A style-only write refreshes native rows
without resetting pending owner input. Same-active content notifications keep
the pending style name and selection, including owner body/timing changes and
same-active Undo; an active-line change resets the style as wx's
ActiveChangeOnly listener does. This supersedes the old source-scenario
expectation that same-active Undo reloads Default: after native Shift-A and x,
Undo now retains Accentx while restoring the exact ASS, history and selection.

The native scenario observes actual owner body/start/end/style controls,
grid snapshot and realized native label text, not only document events. It
adds supplementary Unicode owner edits while open, valid timing preparation,
Next/Previous/Accept projection, invalid ordered-range refusal for all Styling
and media hotkeys, and Undo followed by navigation without stale-row writes.
External active change now clicks the native owner grid row; fixture file
replacement explicitly refreshes that grid's document projection.

HTTP !Type transports UTF-8 and offers no raw UTF-16 character command. The
existing private-desktop helper has no owned-HWND WM_CHAR injection facility.
The scenario consequently does not claim standalone high-surrogate or active
IME-composition coverage. The existing shared invalid-body exception behavior
is not changed in this Gac-only integration repair. Valid supplementary pairs
exercise owner-body preservation, but are not proof of the incomplete-body
runtime gate; that gate still needs an appropriate native input trial.

## Native HTTP scenario

Opt in to the existing GacUI automation trial build and build the
`gacui-styling-assistant-http-smoke` target. Run from the repository root:

```powershell
tests/smoke/run-gacui-styling-assistant-http-smoke.ps1 `
  -Executable build-gacui/RelWithDebInfo/gacui-styling-assistant-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts -Port 8902 -CaptureDialogs
```

The fixture hosts the real WorkspaceWindow and production assistant dispatcher.
The script uses actual HTTP Controls/IO endpoints, actual window IDs, observed
control bounds and native keyboard/mouse input. No assistant handler is called
as test input. Stock SDK file dialogs are observed but never given canned
choices; filename entry and Open are native HTTP input. The real providers and
configured player load independently generated 30-second silent PCM WAV and
24-fps Y4M. There is no fake playback/source factory or success fallback.

The representative ASS fixture has five rows, noncontiguous selection, a
comment, multilingual/supplementary Unicode, raw line-break/override tags,
drawing text, margins, effects and distinct layer/time metadata. The script's
complete literal event oracle is independent of document output. It checks
active-only preview/commit, Undo/Redo, actual invalid background/foreground/caret
colours and baseline restoration, no-match refusal after observed native key
release, Shift-A command/Char separation, immediate characters after
F8/PageUp/Return, exact UTF-16 suffix deletion with two Backspaces, three finite
valid-invalid cycles and list click/double click,
read-only current-line input, bounded navigation, singleton reopening, actual
loaded media, enabled/disabled and active/inactive auto-seek, reload and complete
saved ASS equality. It checks production PCM/YUV4MPEG selection, rather than
accepting a fallback provider.

The supervisor is bounded to 85 seconds, the worker to 75 seconds, individual
HTTP/state waits to five seconds and CTest to 105 seconds. Timeout is failure.
Outputs stay under a unique requested artifacts directory: request responses,
`requests.jsonl`, state snapshots, `result.json`, `supervisor.json`, process logs,
`fixture-result.txt`, invalid/recovered/native dialog bitmap captures, generated media and `final.ass`.
The desktop is isolated/inactive and clipboard operations use owned services.

Caret observations distinguish the local template property from the actual
textbox document element cache. A passive traversal confined to this input's
composition tree reads the unique `GuiDocumentElement::GetCaretColor()`; it never
writes a colour or triggers an assistant action. The field is null if that
actual element is absent/ambiguous, and the scenario fails with a demand for
renderer/visual validation rather than pretending the template property proves
it. The template colour is separate metadata. The element cache is the input to
rendering, not proof that a frame has been painted or that contrast/focus are
visually correct: root must inspect invalid and recovered native captures.

## Theme and keyboard lifetime boundaries

The single-line input retains its normal plain-text configuration. In this mode
`EditStyle` is deliberately a no-op, so foreground is supplied through the local
template baseline, not character-span edits. A private style-map snapshot keeps
all theme override names and inheritance; each template installation creates
new style objects and merges only the XML-owned invalid foreground or the
resolved normal theme foreground into its private default override. Borrowed
and global theme style objects are never mutated. The public document resolver
is used before reading foreground, rather than dereferencing a lazy cache before
its first resolution. Invalid/valid transitions retain caret, selection and focus.

Consumed printable-command character suppression is scoped to that command's
key. A matching key release expires it even when no Char was emitted, as with
the SDK's KeyPress command; the next independent Type cannot be swallowed.
Unrelated modifier releases do not clear another key's suppression. Navigation
prepares the owner first, preserves the intermediate identity authority gate,
and restores only the style input focus held before navigation after the owner
projection re-enables it. An inactive assistant does not activate itself or
steal focus during external owner changes.

## Central validation and explicit limits

RelWithDebInfo `AegisubGac` and the native HTTP fixture were built. The complete
representative scene passed on an inactive private desktop with normal exit,
including the original Shift-A, three invalid/valid colour cycles and post-
navigation typing assertions. Actual PCM audio and YUV4MPEG video providers
loaded the generated media; playback, seek, valid/invalid owner timing drafts,
row projection, Undo/Redo and the complete saved ASS oracle were exercised.
Fresh invalid, recovered and current-line-selection captures were reviewed for
readable foreground/caret colours, intact grouping and compact footer buttons.

The eleven related Styling, Timing Processor, Font Collector, Editor, Grid,
Workspace, Timing, Document Operations, Playback and two Translation scenarios
passed together. The complete C++ gate ran 2825 cases: 2789 passed and 36 existing
skips. Changed
C++ sources were checked with the separate clang-tidy database; no new owned
modernize/performance findings remain. The existing Shift Times callback finding
is outside this change's lines. Evidence is emitted under the build directory:
`styling-central-core-gate.log`, `styling-central-regressions.log`,
`styling-central-sixth-http.log`, `styling-central-*-tidy.log` and
`artifacts/gacui-styling-assistant-http-*/`. The opening access-violation trace
is retained separately under `artifacts/styling-open-cdb-*/`, not counted as a
passing scenario.

The HTTP Type protocol cannot independently deliver a lone UTF-16 surrogate or
active IME composition. Those incomplete-body cases, waveform batch audio drafts,
native clipboard paste, all DPI/monitor layouts, Help navigation and independent selected/bold style-row
rendering remain unverified. Colour/caret observations and static review are not
substitutes for the fresh captures or the complete native scenario. This scene's
explicit assertions are retained without timeout relaxation or removed failures.
