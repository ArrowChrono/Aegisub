# GacUI timeline files

The workspace timecode and keyframe file commands use `VideoWindow` actions and
`VideoSession` state, not a second wx `Project` owner. No additional toolbar or
status banner is introduced.

## File actions

- Open timecodes uses **Open Timecodes File**, `Path/Last/Timecodes`, empty initial
  filename/extension, and All Supported Formats (`*.txt`) / All Files filters.
- Save timecodes uses **Save Timecodes File** and the same directory/defaults/filter.
  It exports VFR v2 using the current video frame count, or the stored timeline
  length when no video is loaded.
- Open keyframes uses **Open keyframes file**, `Path/Last/Keyframes`, an empty
  initial filename, `txt` as the native default extension, and All Supported
  Formats (`*.txt;*.pass;*.stats;*.log`) / All Files filters.
- Save keyframes uses **Save keyframes file**, the same directory key, an empty
  initial filename, `key.txt` as the native default extension, and Text files
  (`*.txt`). The GacUI Windows adapter forwards this extension to Win32 directly;
  unlike the wx command's `*.key.txt`, it is not a wildcard pattern.
- Cancelling a picker returns before the playback barrier or session operation.
  It leaves timeline associations, MRU, subtitle state and history unchanged.
- Non-cancelled open and close invoke the existing before-source-change playback
  barrier before the session operation, so they cannot retain an older playback
  clock. Save observes the effective timeline without replacing it or introducing
  an additional playback stop.
- Successful open/save adds the path to the matching Timecodes/Keyframes MRU.
  Saving does not change the loaded-file association or timing revision. Close
  does not remove the previous path from MRU.
- Open filesystem failures preserve their original error text. Parse failures
  use `Failed to parse timecodes file: ...` or
  `Failed to parse keyframes file: ...`. These wx-equivalent failure categories
  remove the attempted path from the matching MRU. All action exceptions reach
  the existing error reporter.

## Effective timeline versus source information

The session snapshot's `summary.timecodes` and `summary.keyframes` are the
**effective timeline**. `timecodes_file` and `keyframes_file` identify external
associations; `timing_revision` identifies effective timeline changes without
pretending that the video source was replaced.

External loads work without video. Closing an external association restores the
current provider's original timecodes/keyframes, or clears that component when
there is no current provider. Successfully replacing video clears old external
associations and adopts the new provider timeline. Failed or cancelled replacement
preserves the accepted timeline. Closing video retains the effective timeline and
external associations, but removes the provider fallback.

`VideoSession::Details()` remains **raw source information**: its FPS describes
the provider and is not rewritten by an external timecode file. Consumers must
choose effective snapshot timecodes for project timing and raw details FPS only
where source-video FPS is explicitly requested. The workspace integrates editor,
playback, waveform keyframes and timing-reference consumers from the effective
snapshot; these UI file actions do not mutate subtitle dialogue or create history.

## Native evidence and boundaries

The accepted RelWithDebInfo x64 scenario is `gacui_timeline_files_http_smoke`,
using the existing `test-gacui-export-http` fixture and stock SDK filepicker.
Fresh 2026-10-08 artifacts are in
`build-gacui/artifacts/gacui-automation-timeline-http-97ba002a3a5c4ee2ade5c3a9b7709e49`.

Two representative groups cover no-video Open/Cancel, a typed frame draft across
video acceptance and a timecode override, real VFR media, raw provider FPS versus
effective Export output, keyframe/audio-marker projection, Save, rejected parses,
provider fallback and external timelines retained through Video Close. Normal
bounded owner shutdown uses the existing Save/Discard/Cancel question for the
uncommitted timing draft. Subtitle history and selection remain unchanged.

Output checks target the v2/v1 header and selected timestamps/keyframes, not
hashes or whole-file equality. Actual saved files, a small critical-result report,
real native observations and picker/menu screenshots are retained. Both original
captures were reviewed: the six entries are enabled in the appropriate state,
existing unsupported entries remain disabled, and the popup is not clipped.

The workspace captures the old valid draft range immediately before a successful
timeline change, then renders that millisecond range under the new rate. Invalid
input is not silently parsed using a replacement FPS. The session invalidates
pending request/content versions and refreshes the current frame's subtitle
context, rather than merely changing the displayed timestamps. Callback return
checks preserve terminal shutdown and superseding open/close operations.

Seven related native gates pass: Timeline Files, Export, Video Session, Playback,
Media Commands, Workspace and Editor. The required complete C++ gate has 2,825
cases: 2,789 passed and 36 existing prerequisite-dependent skips. Separate
clang-tidy introduces no new owned modernize/performance findings.

Keyframe generation, other DPI and accessibility remain outside this slice.
Failure/supersession and in-flight delivery gates are covered by existing
session/playback scenarios; the new file scene does not independently prove
retiming during an already-running native decode or arbitrary callback races.

## Recent menus and ASS associations

Timecodes and Keyframes Recent menus use a shared XML item template and separate
observable collections. Opening a submenu reads the current MRU order, respects
`Limits/MRU` (0–16), and displays numbered basenames or a disabled `Empty` item.
Choosing a recent entry loads its captured path directly, without a filepicker.
Entries retain the existing modal and video-opening guards.

The workspace reads `Timecodes File` and `Keyframes File` from the current ASS.
Relative references resolve against the subtitle directory. `App/Auto/Load Linked
Files` uses the wx Never / Always / Ask policy; Ask uses the existing message
service with the `(Un)Load files?` question. Empty references can unload external
timelines. Failed loads report their original error and retain accepted runtime
state; loading associations does not create subtitle history.

Save synchronizes accepted external references. Save As rebases the two ASS
fields against the destination directory, with rollback on save failure and no
global `?script` token mutation. When a video replacement is still opening,
association handling waits for its terminal state, and saving while waiting
preserves the document references. This prevents provider acceptance from
silently overwriting an earlier associated timeline load.

The linked-timeline HTTP scenario uses the stock filepicker, native submenu
hover and item clicks, and the production VFR provider. A bounded,
cancellation-aware fixture gate holds provider acceptance while a linked ASS
is opened and saved to another directory; release then verifies both effective
timelines and a second Save As. Checks inspect the two reference fields and
representative timestamps/keyframes, not file hashes or whole-file comparisons.
Audio/video ASS association loading is not part of this timeline-only port.

Fresh linked-timeline evidence:
`build-gacui/artifacts/gacui-automation-timeline-links-http-65734a85624149baa5f004c78ad1bac2`.
The scene passes three representative assertion groups with normal owner exit.
Root reviewed the original Empty, populated Recent and stock Ask captures:
disabled-state contrast is distinct, labels fit, and both association lines and
Yes/No buttons remain visible. The long artifact paths widen the stock message
window but do not clip its content on this test desktop.

Eight related native scenarios pass (the previous seven plus linked timelines).
The complete C++ gate remains 2,789 passed with 36 existing conditional skips.
The current scene does not independently cover alternate DPI, inaccessible save
destinations, or cancellation/failure of the gated video replacement.
