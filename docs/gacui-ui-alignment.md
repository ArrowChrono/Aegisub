# Main workspace UI alignment (UI-1)

UI-1 is **in progress**, not a full wx screen/interaction parity sign-off. It fixes
observed main-workspace differences one increment at a time and keeps a repeatable
private-desktop review around them. It does not add optional application tools.

## Status and next work (2026-10-04)

The sections below mix method (the isolation contract, the operation inventory,
Reproduce) with the work log in the order the work was done, so the last section is
the current edge. Everything claimed in it is committed; nothing in the
edit box is half-finished in the tree. See **Reproduce** for how to build and run
the suites, and read the closing note there about what a green suite does not prove.

Aligned and paired against wx so far: the edit box's whole middle band (metadata
fields, the four style toggles, font face and size, the four colours, the
create-and-advance button, the three time display modes, Show Original with the row
it reveals, and the editable duration field), the arrow-key stepping that stands in
for wx's spin fields, the edit-box font options, Enter-to-advance in the body,
picking a colour out of the displayed video frame from a double-clicked colour
button, that pick's hover magnifier, and hover help that wraps and re-fits to its
text.

What is still open, in the order to take it:

1. **Main toolbar inventory.** wx's `main` bar (`src/libresrc/default_toolbar.json`)
   names 29 commands and 24 of them have no host implementation to bind to; the
   host's bar under the menu is its own chosen set rather than wx's. The `audio`
   (20 names, 5 unbound) and `video` (5, 2) bars stand in the same relation. Icons
   follow this inventory, not the other way round. The `visual_tools` toolbar is not
   part of this work, since the Skia visual tools are a removal candidate.
2. **Menu bar shape and coverage.** wx orders File, Edit, Subtitle, Timing, Video,
   Audio, Automation, View, Help. The host has File, Edit, Subtitle, Timing, Audio,
   Video, View: Video and Audio are swapped, and Automation (a `special` menu built
   from the loaded scripts) and Help are absent. Of the 89 commands named under
   `main`, once the 12 dynamic `grid/sort/*` entries are set aside, 64 appear nowhere
   in `src/ui/gacui` and so have no implementation to attach to:

   | Menu | Unbound commands |
   | --- | --- |
   | File (10) | subtitle/open/charset, subtitle/open/video, subtitle/open/autosave, tool/export, subtitle/properties, subtitle/attachment, tool/font_collector, tool/font_portability_audit, app/new_window, app/exit |
   | Edit (4) | subtitle/find, subtitle/find/next, subtitle/find/all, edit/find_replace |
   | Subtitle (13) | tool/style/manager, tool/style/assistant, tool/translation_assistant, tool/resampleres, subtitle/spellcheck, tool/assdraw, edit/line/split/before, edit/line/split/after, edit/line/recombine, edit/line/split/by_karaoke, grid/swap, tool/line/select, subtitle/select/all |
   | Timing (5) | time/shift, tool/time/postprocess, tool/time/kanji, time/snap/scene, time/frame/current |
   | Video (15) | video/open/dummy, video/details, timecode/open, timecode/save, timecode/close, video/keyframes/generate, keyframe/open, keyframe/save, keyframe/close, video/opt/scale_with_dpi, video/show_overscan, video/pan_reset, video/jump, video/jump/start, video/jump/end |
   | Audio (3) | audio/open/video, audio/open/blank, audio/open/noise |
   | View (6) | app/language, app/options, grid/tags/show, grid/tags/simplify, grid/tags/hide, app/toggle/toolbar |
   | Help (8) | help/contents, help/changelog, help/website, help/forums, help/bugs, app/updates, app/about, app/log |

   The counts are reproducible by reading `src/libresrc/default_menu.json` and
   grepping each name under `src/ui/gacui`; "referenced" there is only a proxy for
   implemented, since a name can appear without any menu item.
3. **Spin arrows, still undecided.** The measurement that makes it a trade rather
   than a cosmetic choice is in the edit-box gap section below.
4. **Whole-workspace proportion review** at 120 DPI, and coverage beyond the single
   DPI the environment currently measures and beyond the supported window minimum.

Two claims this document made earlier and later retired: that wx tints its colour
buttons (it sets the command's icon bundle once and never touches it), and that host
tooltips never reach a size (they do — the real defects were an unwrapped label
claiming its whole first line and a shared popup that only ever grows). Treat a row
of the inventory table as open work rather than as a framework limitation.

`gacui_native_clipboard_smoke` fails in this environment before its process starts:
its PowerShell supervisor cannot create a private window station (access denied). It
is environmental, predates the recent increments, and is not something a UI change
should be chased against.

## Isolation contract

Run the commands below from the repository root. Both supervisors launch their
owned process on a newly created Windows desktop which is **never switched to
the input desktop**. Profiles, copied documents and outputs belong to the run's
artifact directory. There is no global mouse/keyboard injection or clipboard
access. GacUI's owned-window IO checks the desktop identity before every command;
an unavailable private desktop fails the run rather than falling back to the
user's desktop. The real-media audio sink reads decoded PCM without producing
audible output.

The GacUI supervisor has a finite process-tree timeout. The wx reference capture
has a 65-second startup deadline, a bounded capture phase and a 90-second outer
deadline. A capture/readiness failure is retained as a failure, not retried until
it looks successful. Neither a blank bitmap nor a created HWND establishes
visual acceptance.

## Paired operation inventory

| Operation / region | wx baseline | GacUI behavior and evidence | Remaining difference |
| --- | --- | --- | --- |
| Main workspace | Video at left, audio above dialogue editing, full-width grid below (`frame_main.cpp`, `audio_box.cpp`). Embedded video has sizer proportion 0 and source/zoom-derived min/max size; editing tools take surplus width | Compiled workspace mounts; native independent main/audio/video splitter drags; both-direction extreme clamps; minimum/startup-size containment. Retaining video width while the editor grows follows the same broad intent | GacUI's initial 400-logical-pixel preview width is not wx's source/zoom-derived size. Numeric proportions and minimums still need paired AV review; wx grid's 40-DIP minimum is not copied onto the taller GacUI grid |
| Window resize | Native wx frame/sizers and edit/grid splitter | GacUI 1280×800, 1040×740 and 1600×1000 logical size requests, with actual region/DPI TSV and rendered BMPs; unchanged document/selection/history checks | Only the environment's current DPI is measured; other monitor DPI and tiny windows below the supported minimum remain unaccepted |
| Status placement | Four-field status bar outside the split panes | Activity plus document/selection summary now use a dedicated bottom mount, outside the grid and all three splitters; minimum-size text containment checked | The two-field GacUI content is not all four wx status fields |
| Main toolbar | Primarily icon commands; optional subtitle-command toolbar | Toolbar width is measured from themed content, not copied from standalone absolute coordinates. Idle Cancel load is hidden; it reappears for an actual load. Tools uses the text-bearing menu theme, rather than the icon-only dropdown theme. The supported narrow viewport no longer gives Tools a lone second row | Icon vocabulary, complete command inventory and configurable wx toolbar parity are not claimed |
| Tab / Shift+Tab | Both wx body editors navigate focus; the STC implementation explicitly calls `Navigate` for Tab | Body and time fields disable GacUI's default literal-tab acceptance. Owned native IO checks Start → End, reverse traversal, and leaving Body without changing content. The run records actual target labels | Full application-wide accessibility/focus review, menus, all media controls and IME candidates remain open |
| Row selection | Subtitle grid selection and active-line seek | Native Down selects the second multilingual dialogue; the existing real-media workflow also checks Up/Down selection revisions and actual new decoded/overlaid frames | A corresponding automated wx editing sequence is not supplied by the passive reference-capture helper |
| Body and time editing | wx dialogue body and time controls | Owned native Unicode typing changes the shared document live; time fields stay staged until Enter commits both. All other dialogue rows remain exactly unchanged | Style, actor, margins, layer, duration and the complete wx edit-box presentation are not implemented by this increment |
| Save / Undo / Redo | wx document commands | Native Ctrl+S, Ctrl+Z and Ctrl+Shift+Z; reload compares every saved ASS dialogue entry including metadata, timing and Unicode text, and checks the saved checkpoint's dirty state | This does not close the separately documented core fast-amend checkpoint issue |
| Audition | wx real audio player | The selected edited range goes through the real provider and silent PCM-reading sink; sample range and values are checked, then playback stops | No physical device, lip-sync, latency or audible acceptance |

The wx columns combine source-level contracts with the separately captured wx
reference where available. Do not turn a passive wx screenshot into evidence
that wx selection, typing, save or undo were automated in this run.

Normal loaded video activity now identifies the accepted filename and actual
provider instead of displaying the empty-state "Select a provider and open a
video" instruction beside a decoded frame. Opening/progress, subtitle errors,
decode/open errors, cancellation and warnings keep their higher priority. The
real-media scenario checks this label specifically inside the video pane after
provider opens and before each UI-1 image; an audio label or frame counter alone
cannot satisfy that check.

## Representative scenario and artifacts

The existing `gacui_media_workflow_smoke` keeps its earlier exact video/PCM oracles.
After source replacement/failure/cancellation checks, its UI-1 phase reopens the
accepted real media and opens a separate 24-row ASS. That document contains
English/accents, Chinese/Japanese, Arabic, multiple actors/layers/margins, ASS
override tags and a line-break escape. The first three timed dialogues overlap
the media interval; the remaining rows also exercise a scrolling grid.

The media are the repository-owned `replacement.mkv` fixture: an actual FFV1
video stream and FLAC audio stream, decoded through the normal providers. Their
short deterministic content makes reproduction practical; it is not a claim of
long-form or physical A/V acceptance.

Each passing GacUI run produces:

- `ui1-input.ass`: unchanged baseline for both hosts.
- `ui1-workflow.ass`: the saved native-input edit, reloaded and compared exactly.
- `ui1-reference.bmp`: the original first-row state before editing.
- `ui1-1280x800.bmp`, `ui1-1040x740.bmp`, `ui1-1600x1000.bmp`: post-edit full-window
  compositions, captured from the owned Direct2D target **before Present**. The
  observer draws nothing and does not read the active desktop or rely on a
  discard-swapchain's post-Present contents.
- `ui1-layout.tsv`: actual logical region bounds and observed HWND DPI, not an
  assumed scale factor.
- `ui1-state.txt`: saved text/time/history state and observed Tab traversal.
- `media-workflow-result.txt`, stdout/stderr and `supervisor.json`: exact process
  assertion order, timeout and desktop-isolation result.

The wx helper copies the same input ASS/media, stages its executable and decoder
runtime inside its own artifact directory, and retains input/executable/decoder
hashes. It produces `reference.json`, per-size owned-window metadata and passive
client-area BMPs. Its size requests currently refer to **native outer window
bounds**, unlike GacUI's logical size requests; actual captured dimensions are
recorded and the images must not be treated as identical-DPI pixel diffs. Missing
decoder runtimes fail preflight rather than opening a prompt on another desktop.
Startup failures retain owned-window diagnostics before process disposal.
The optional `-SubtitlesOnly` mode explicitly records a narrower reference and
does not open the media; it never substitutes for a failed full-AV capture.

## Reproduce

Use the CMake/CTest installation associated with the existing build trees. Keep
their existing configuration; these examples use RelWithDebInfo/x64.

```powershell
cmake --build build-gacui --config RelWithDebInfo --parallel --target `
  AegisubGac gacui-workspace-smoke gacui-media-workflow-smoke `
  gacui-editor-smoke gacui-timing-smoke gacui-hotkey-smoke
ctest --test-dir build-gacui -C RelWithDebInfo --output-on-failure `
  -R '^(gacui_workspace_smoke|gacui_media_workflow_smoke|gacui_timing_smoke|gacui_editor_smoke|gacui_hotkey_smoke)$'

pwsh -NoProfile -File tests/smoke/run-gacui-runtime-smoke.ps1 `
  -Executable build-gacui/RelWithDebInfo/gacui-media-workflow-smoke.exe `
  -Suite media-workflow -FixtureDirectory tests/fixtures/media-workflow `
  -ArtifactsRoot build-gacui/artifacts/ui1 -TimeoutSeconds 120
```

Use the **fresh run directory printed by that command**, not an older saved
fixture, as `FixtureDirectory` for the wx reference. Build the wx executable too;
building `test-aegisub` alone does not update `Aegisub.exe`.

```powershell
cmake --build build-dir --config RelWithDebInfo --target Aegisub --parallel
pwsh -NoProfile -File tests/smoke/capture-ui1-wx-reference.ps1 `
  -Executable build-dir/RelWithDebInfo/Aegisub.exe `
  -DecoderRuntimeDirectory build-gacui/RelWithDebInfo/runtimes `
  -FixtureDirectory <fresh-repository-relative-gacui-run-directory> `
  -Artifacts build-gacui/artifacts/ui1-wx
```

Retain failed runs alongside final evidence. Review the actual BMPs, not only
the assertion report. Multi-monitor DPI, physical presentation, native clipboard,
IME candidate positioning and an equivalent wx native editing sequence remain
explicit acceptance work; a green process suite does not close UI-1 by itself.

## wx reference blocker as of 2026-09-29

The 2026-09-29 attempt did **not** obtain an accepted paired wx AV capture. The
first attempt lacked decoder runtimes; the supervisor now stages those without
changing the original build directory. A subsequent current-source wx build
still failed its bounded startup deadline. The retained diagnostic image shows
the multilingual editor/grid, but no accepted video frame, and no ready marker.
It is a failure artifact, not the wx half of a completed comparison.

A single bounded CDB attach to an owned private-desktop process placed the GUI
thread in bootstrap-error notification: `ShowGuiWxBootstrapUiError` →
`WxMessageBoxNotificationSink::Show` → synchronous dispatch → shutdown fallback
→ worker join. A second thread was waiting for the dispatch executor mutex.
This narrows the observed wait to startup error handling; the last GL-upload
log line alone must not be described as proof of a GPU/driver hang. The original
bootstrap exception message and a complete root-cause repair remain unverified.
The debugger detached and the owner disposed the test process. No wx production
or shared dispatch code was changed as part of this UI alignment increment.

A separate bounded `-SubtitlesOnly` reference succeeded at all three requested
sizes with the same 24-row ASS. It provides actual wx toolbar, detailed dialogue
controls, grid and bottom-status images, but no AV panes or automated editing
sequence. These are inventory/contrast evidence, not visual parity. The wx image
also has missing-glyph boxes for some CJK text; font environment parity must be
checked before assigning that difference to either host's rendering.

## Fresh validation (2026-09-29–30, RelWithDebInfo/x64)

- Built `AegisubGac` and all 21 executables used by the selected GacUI CTests in
  `build-gacui`. The final serial selection passed **22/22**; the native clipboard
  suite was deliberately not run. Final logs after the loaded-video activity
  correction: `build-gacui/ui1-video-status-build.log` and
  `build-gacui/ui1-video-status-tests.log`.
- Rebuilt `gtest-run` in `build-dir`, ran its standard data-setup fixture, then
  launched the full runner on a private desktop with a 180-second total bound:
  **2825 tests / 282 suites, 2789 passed, 36 conditional skips, zero failures**.
  This is the same full runner used by `test-aegisub`; the custom target itself
  was not invoked, to keep any native test initialization off the input desktop.
  Fresh XML: `build-dir/tests-runtime/ui1-full-results.xml`; isolation/exit
  metadata: `build-dir/ui1-unit-desktop.json`.
- Changed C++ lines and the new capture header were formatted. All five changed
  `.cpp` files were checked with the separate `build-tidy` compilation database,
  after regenerating its Workspace resource. No new own-source modernize or
  performance diagnostics were found; existing header/style warnings are not
  represented as a clean whole-repository analysis.
- Final GacUI artifact:
  `build-gacui/artifacts/gacui-media-workflow-9cc11357c04442a2932f2e671cec512b`.
  The toolbar is 40 logical pixels high at all three sizes; actual Tab traversal
  is Start, End, start-frame snap, end-frame snap, Body, Grid, New, Open.
- Successful **subtitles-only** wx reference:
  `build-gacui/artifacts/ui1-wx/ui1-wx-reference-e6b637abb69e413189f6db860443083d`.
  Failed current-build AV reference:
  `build-gacui/artifacts/ui1-wx/ui1-wx-reference-bb4ff46f2f404f1eb9bc9a39da89baac`.
  Bounded native diagnostic:
  `build-gacui/artifacts/ui1-wx/debug-c7e36ca681cd4879b374ed031670beff`.

The green GacUI/full-unit results and the failed wx AV gate are separate facts.

## Video-open follow-up (2026-09-30)

The workspace now applies the same linked-audio decision as wx after a video
source is accepted: `Video/Open Audio` (enabled by default), a video provider
reporting audio, and an accepted audio path different from the new video path.
It opens that video's audio asynchronously without another file chooser, using
`Audio/Provider`, and reveals the audio pane. Reopening the same video does not
discard its already accepted audio. A disabled preference, failed video open or
cancelled video open does not replace the accepted audio. Audio failures remain
audio-session errors; accepting a video does not imply that its audio opened.

The normal workspace no longer embeds the diagnostic video-provider combo.
Video opening reads `Video/Provider` and retains the shared provider fallback
policy; provider overrides remain in the standalone diagnostic video preview.
The compact preview's Open / Prev / Next / Close / Cancel controls share one
stable row; Cancel is enabled only during an actual open. Activity and track
choices share the next row, without moving the video viewport during an open.
The actual loaded provider is
still identified in the status text; it is not a selector or an empty-state
instruction. This does not implement a new GacUI preferences dialog.

The real-media workflow now starts with no audio source and a hidden audio pane.
Native Open video loads the FFV1/FLAC fixture's video and audio, checks both
provider reports, shows a decoded waveform, and auditions independently known
PCM. It reopens the same path without an extra audio factory call, replaces the
video with a second fixture and verifies that fixture's different PCM, then
returns to the first source. The existing Video B / Audio A scenario explicitly
turns off `Video/Open Audio`; failure and cancellation checks turn it back on and
check that unsuccessful video opens do not invoke the audio factory. Independent
seek, playback and command-routing suites likewise explicitly opt out where
their scenario requires unrelated sources; they are not evidence for auto-open.

Use the existing `media-workflow` supervisor command above to reproduce this
scenario. In addition to the UI-1 artifacts, a passing run writes
`automatic-linked-audio.bmp` and `automatic-linked-audio.txt`, and records
`RealWorkflowVideoOpenAutomaticallyLoadsMatchingAudioAndHonorsSameFile` in
`media-workflow-result.txt`. The file chooser service supplies the repository
fixture selection, while the Open action and subsequent controls use owned
native input; no system file-dialog automation is claimed.

Follow-up validation uses RelWithDebInfo/x64 and private desktops throughout:

- Built `AegisubGac`, `AegisubGacVideoProbe` and the 21 executables used by the
  selected GacUI CTests. Final serial selection passed **22/22**, excluding
  `gacui_native_clipboard_smoke`; see `build-gacui/linked-audio-build-final-compact.log`
  and `build-gacui/linked-audio-tests-accepted.log`. Its fresh real-media artifact is
  `build-gacui/artifacts/gacui-media-workflow-b3c49ba1a9af469ab8b7aee0e0d621f7`.
- Rebuilt `gtest-run`, ran `aegisub_test_data_setup`, and launched the full runner
  with a 180-second bound on a private desktop: **2825 total, 2789 passed,
  36 conditional skips, zero failures/errors**. Reproducer:
  `build-dir/run-linked-audio-full-gtest.ps1`; fresh results:
  `build-dir/tests-runtime/linked-audio-full-results.xml` and
  `build-dir/linked-audio-full-desktop.json`.
- All seven changed `.cpp` files passed usable `clang-tidy` analysis against
  `build-tidy`; no own-source modernize/performance diagnostics were emitted.
  Existing header/readability warnings remain. Logs are under
  `build-tidy/linked-audio-tidy`.
- The final-source compact-row `automatic-linked-audio.bmp` was visually reviewed from
  `build-gacui/artifacts/gacui-media-workflow-9b34f5642c5d414eab1f2bba6fd5cdcf`:
  the decoded waveform and video appear together, the video provider combo is
  absent, and the five video commands occupy one row without an orphan Cancel
  row or apparent overlap. This does not close the remaining wx AV/DPI gates.

## Menu-bar alignment (File/Edit/Subtitle/Timing)

The workspace menu bar previously exposed only Audio/Video/View. The wx main
menu leads with File, Edit, Subtitle and Timing, so the GacUI menu bar now adds
those four top-level menus ahead of the existing Audio/Video/View entries,
following the same order and accelerator letters as the wx reference.

- File mirrors the editor's New/Open/Save/Save As commands with the standard
  Ctrl-N/Ctrl-O/Ctrl-S/Ctrl-Shift-S shortcut hints; charset/video/autosave
  open, export, properties, attachments and font collector stay visible but
  disabled until their host operations exist.
- Edit mirrors Undo/Redo and the line clipboard commands (cut/copy/paste/paste
  over) with their shortcut hints; find/replace stays disabled.
- Subtitle mirrors Insert before/after, Duplicate, Delete, both sort submenus
  and Move line up/down; style/translation/resample/spellcheck tools stay
  disabled. The existing Tools toolbar dropdown is unchanged and stays in sync
  with the new menus because both read the same per-command editor state.
- Timing mirrors Snap Start/End to Video with the Ctrl-3/Ctrl-4 hints; shift
  times, shift-to-frame and snap-to-scene stay disabled.

Menu items bound to editor commands reuse the editor's own enabled/checked
guards through a shared per-command state query, so toolbar and menu never
disagree after a selection, draft, load or history change. Commands without a
host implementation remain visible but disabled rather than disappearing, matching
wx's full command inventory. The idle status line no longer shows a
feature-explanation sentence; it reports activity only, leaving behavior hints
to the staged-timing state.

Rebuild `AegisubGac` and the GacUI smoke suites; the workspace, media-commands,
paste-over and media-workflow suites exercise the new menu state routing. This
increment does not add icons, the Automation/Help menus, or the remaining
disabled commands' implementations.

## Edit-box metadata fields

The editor pane previously exposed only the dialogue body and its two time
fields, so every other wx edit-box field had no host equivalent. This increment
adds the core metadata fields and the shared document transaction they write
through.

`SubtitleDocument::ApplyMetadata` replaces the selected rows' comment flag,
style, actor, effect, layer and the three margins in one history entry. It
mirrors the wx spin-control bounds (layer clamped to `[0, 0x7fffffff]`, margins
to `[-10000, 10000]`), bounds style/actor/effect to the shared field limit, and
returns false for an empty selection or an edit whose effective values all
match. Consecutive metadata edits coalesce into one amendable transaction, which
is broken by navigation, load, save, undo/redo and any text or timing edit, so
the four edit kinds never merge into each other.

The controls follow the wx ordering: a first row carries the comment checkbox,
the style choice list and the actor/effect text fields beside the character
counter, the timing row keeps Start/End, and the two rows below it carry layer,
the three margins and the line duration ahead of the snap commands. Selecting a
grid row projects that row's values into the controls; committing a field
refreshes the grid projection, the status line and the control state. Style is a
fixed choice list built from the document's own styles and is rebuilt when the
style set changes.

Because the metadata rows consume editor height, the workspace's editor-pane
minimum rises from 200 to 260 logical pixels so an extreme audio-splitter drag
cannot squeeze the body below its own preferred minimum.

This does not add the bold/italic/underline/strikeout toggles, the four colour
buttons, the font-face field, the ASS/Exact/Frame time-mode radios, Show
Original, or the hidden Revert/Clear/Insert-original row. Those remain the next
edit-box increments.

`gacui_editor_smoke` covers the new path end to end: it activates a fixture row
through the real grid hit, checks the projected layer/actor/effect/margins/style/
duration/character-count values, commits every field kind (including the wx
clamps), verifies the grid projection sees them, and confirms one Undo restores
the whole transaction and the controls. The
`EditorMetadataControlsProjectEditAndUndoActiveRow` assertion is part of the
`editor` suite's expected list.

## Paired visual comparison and the remaining edit-box gaps

The edit box is now compared against the wx reference rather than against the
written report alone: the GacUI workspace frame (captured from the owned Direct2D
target before Present) and the retained subtitles-only wx reference are both
normalized from 120 DPI device pixels to logical pixels before cropping. That
comparison removed three host inventions: the Layer/Start/End/L/R/V captions, the
split numeric rows, and the frame-snap row inside the pane. The fields now sit on
one caption-free middle-left row like wx, each keeps its width as a preferred
minimum so the workspace table move cannot collapse it, and each row ends in a
filler column so the last field stops absorbing the leftover space.

**Open gap: no spin control exists in GacUI's theme.** The pinned framework
headers contain no spin, numeric-up-down or equivalent control, so wx's arrow
widgets cannot be themed into existence. The port took only the keyboard half of
wx's `wxSP_ARROW_KEYS` plus `EVT_SPINCTRL` contract: Up and Down step and commit
immediately, layer clamps to `[0, 0x7fffffff]` and margins to `[-10000, 10000]`,
a field whose text is not a number steps from the row's committed value, and the
margin increment follows `Subtitle/Edit Box/Margin Spin Step` through the
store-optional wrapper so a host with no options store still works.
`EditorNumericFieldsStepWithArrowKeys` covers that path.

Visible arrows remain undecided, and the measurement is the reason. Drawing them
inside the current field widths keeps the row at 575 logical px but leaves layer a
32 px text area and each margin 36 px, which cannot display the clamped extremes
`2147483647` and `-10000`. Drawing them beside the fields makes the row 639 px
against the 620 px `EditorMinWidth`, so either the supported window minimum rises
or the three time fields shrink to pay for it. wx itself does not face this choice
because it wraps its button bar onto a second line when the pane is narrow, which
is the two-row shape this port already has.

The duration field that comparison found as a read-only label is now the editable
time control wx has: it sits between end and the margins with the same width and
box, takes the same entry and Enter-to-commit gesture, and moves each selected row's
end to that row's own start plus the entered length. A duration is relative, so it is
the one time field that cannot reuse the absolute range commit: it writes per-row
edits, and it first commits a start or end still staged in its own field, because
deriving ends from the document rather than the controls would otherwise silently
discard the value on screen. `EditorDurationFieldMovesEachSelectedRowEnd` covers the
single-row, multi-row, staged-start and malformed-entry paths.

The three time display modes close the display difference that comparison left open.
They end the same bar wx puts them on, and the mode is one view of one stored clock:
ASS storage names `h:mm:ss.cs`, exact names `h:mm:ss.mmm`, and frame names the
boundary of the opened media's timecodes that the stored millisecond falls on, with
the duration counting frames inclusive of the start. The fields, the derived duration
and the grid's Start/End columns all follow it, the last through the shared
`FormatSubtitleGridCell` the wx grid already uses. An ASS document opens in storage
mode, so the fields now read `0:00:00.40` where they previously read `0:00:00.400`;
each entry accepts only the spelling its current mode shows, which is why the timing
suite's invalid-input list gained an exact-millisecond value.

Two details the wx reference does not have to solve. GacUI's radio group controller is
a separate object whose lifetime the framework does not define, so the buttons do not
toggle themselves and only the mode setter moves the selection; that also makes a
click on the selected radio a no-op, as it is in wx. And because the host commits a
field on Enter rather than as it is typed, switching modes re-renders from the stored
milliseconds rather than from the fields: the previous mode's own text cannot name a
value it rounds, so reading it back would have moved the clock the switch is only
supposed to relabel. Frame timing exists only while something supplies timecodes, so
the radio is disabled without media and, when the media goes, the mode gives way to
the one it replaced rather than to a fixed default. `TimingControlsTimeByFrameAndFallBackWithoutMedia`
and the storage/exact case in `TimingControlsSeparateLiveBodyFromValidatedTimingTransactions`
cover those paths.

The bar's last switch and the row it reveals are now in place. Show Original sits at
the end of the bar as in wx, and below the body it reveals a read-only second editor
and the four commands that act on the original: Revert, Clear, Clear Text and Insert
Original. The original is the text the line had when it was selected, cached for one
line at a time exactly as wx does it, so reselecting a line re-takes what it holds
then rather than remembering an older edit. Insert Original splices at the caret and
leaves the selection over what it inserted; it goes through the document layer because
the shared splicer addresses UTF-8 bytes while the host's bookmark addresses UTF-16
units.

Three things the row needs beyond drawing itself, each found by measuring rather than by
looking. A hidden control still contributes its preferred minimum to the table's
minimum, so hiding the two new rows by visibility alone left the body editor pinned at
its own floor for the rest of the session; a hidden row is now pinned to an absolute
height of zero instead. A hidden control also stays in the tab chain, so it is disabled
as well, or Tab from the body stops on a widget the user cannot see. And the row does not
fit in the editor pane's standing 240 px minimum, so the workspace grows the media band
by the row's height while it is shown and gives both the band and the audio height back
when it is hidden — the same shape as the media visibility code's remembered geometry,
and what wx's `Fit` plus parent relayout does. The UI-1 workspace capture asserts all
three: the body keeps its share, the band returns to its exact previous height, and the
grid is not left permanently shorter.

A centisecond display cannot name a stored millisecond, and the host had been
treating the field text as the value. That held while only exact milliseconds were
shown and broke as soon as ASS mode arrived: a waveform drag lands on an arbitrary
millisecond, the field then displayed the rounded value, and the next read of the
fields appeared to be an unchanged or reversed range, so the gesture was rejected and
the marker capture dropped. The time fields now carry the milliseconds they stand for
beside their text, as wx's `TimeEdit` keeps its `agi::Time`, and a keystroke returns
authority to the text. `SetAudioTimingDraft` and the commit path both read that value,
which is why the audio suites are the ones that found it.

The bar is otherwise complete: the create-and-advance button sits between the colours
and the radios as in wx, every button command returns the caret to the body, and the
Show Original switch is persisted through `Subtitle/Show Original` by a store-optional
setter that leaves a host without an options store on its defaults.

The bar now shows wx's own bitmaps instead of letter badges. `src/bitmaps/manifest.respack`
already compiles every PNG into a byte array, but only the wx executable listed that
translation unit, so it moved to a shared `aegisub_bitmaps` library that both hosts link.
An icon reaches a themed `GuiButton` the way GacUI's own templates do it: a
`GuiImageFrameElement` owned by a child `GuiBoundsComposition` that is inset within the
control's bounds composition. The plain button template has no image property — only the
toolstrip one does — and the element is what the Windows Direct2D resource manager
registers, so it renders in a local window; the same class name under
`elements_remoteprotocol` serves remote hosts and is not the path taken here.

Two details are easy to get wrong. `SetStretch(true)` is required, because with stretch
off the element's minimum size becomes the frame's pixel size and GacUI reads that as
*logical* units: the 32-pixel frame chosen for a 120-dpi screen would have widened a
28-pixel button to 32 logical, or 40 device, pixels. And the grayed look comes from
`GuiImageFrameElement::SetEnabled(false)`, which makes the render target build a
desaturated copy, so the element follows `GuiControl::VisuallyEnabledChanged` rather than
`EnabledChanged` — the latter misses an ancestor disabling the control.

The icon for a button is the icon of the command it invokes, which the paired capture
caught: `grid/line/next/create` carries `button_audio_commit`, the green tick, while
`button_next` belongs to `time/next` and is a fast-forward glyph. The same comparison
retires the earlier claim that wx tints its colour buttons: `MakeColorButton` sets the
command's icon bundle once and never touches it again, so the four `AB` glyphs keep their
fixed red marks and the letter badges, not their colour, were the deviation.

Giving the same bridge to the command bar under the menu is not the remaining icon work it
appears to be: that bar holds a host-chosen set of commands, while wx's `main` toolbar
(`src/libresrc/default_toolbar.json`) is a different inventory whose commands the host does
not all implement. The icons there follow the toolbar inventory, not the other way round.

The edit box now answers Enter the way wx does. `PreserveTextInput` had been keeping every
unmodified Return away from the hotkey table so a text control could take its own key,
which is right for the single-line fields — each commits its staged value on Enter — but it
also left the body's Enter as a plain newline. wx binds that key to create-and-advance and
its users type `\N` for a line break, so the exception is drawn by control rather than by
key: only the dialogue body lets Return reach the table. GacUI also dispatches the
character phase after a consumed key-down, so a command answering a text-producing key has
to swallow that phase too; the flag that did this for Always chords now covers the body's
Enter, and an unbound Enter still falls through to the newline it used to produce.

The edit-box font options now reach the two controls wx applies them to: the body and the
read-only original text. GacUI measures fonts in 96-dpi pixels while the option is a point
size, so that conversion is fixed rather than dpi-dependent. An empty face has to fall back
to the controller's default font rather than to `GetDisplayFont()`, because setting a font
stops the control inheriting and the displayed font is then no longer the platform one.

The colour buttons now pick from the video the way wx's do. A lone press defers its dialog
for one system double-click window, a paired second press reroutes to sampling the frame on
screen, and the release that follows a rerouted press is swallowed so it cannot re-arm the
dialog. GacUI delivers that pair the same way wxMSW does — `WM_LBUTTONDBLCLK` raises a mouse
down and a double click, so the shared `ColorClickSequencer` retires stale swallow debt on the
unpaired press and reroutes only the paired one — and the four `edit/color/*/pick/video`
commands are registered so a hotkey or menu can reach the pick too. The edit box owns which
row the colour belongs to and the video pane owns reading it: arming takes the display's focus
so Escape can answer, shows a cross while the pick waits, and samples on the press rather than
the release, as wx does. The pane's letterbox is in device pixels and its pointer input in
96-dpi units, so the viewport is compared to the click in the click's own space before the
shared `MapDisplayPointToStorage` turns it into raw-frame pixels.

One difference remains, and it is the video pane's rather than the gesture's: wx shows an
eyedropper cursor, and GacUI's system cursor set has none, so the armed mode shows a cross.

The magnifier wx floats beside the pointer while the pick waits is now the host's too: a
borderless, never-activated window drawing the seventeen squared storage pixels around the one
under the pointer, ringing the centre, with a badge naming that pixel's colour and the colour a
click would write — the shared pick pipeline run on the cached frame, so the gap between the two
is the averaging the user is about to accept. It reads one frame per pick and re-reads it when a
frame is presented while playback is stopped, so keyboard frame stepping steps the grid under a
parked pointer; a playing video leaves the grid on its cached frame and the badge says frozen. Two
details differ from wx because the framework works differently. The window is parked beyond every
monitor between hovers rather than hidden, because the framework's window hide is a posted close
that a window never recovers its native window from. And the sampling happens on the UI thread as
the pointer moves rather than on a background worker, which is affordable only because the frame
is already decoded and cached.

The second help line the colour buttons gained also surfaced two real tooltip defects, now
fixed. A GacUI tooltip popup sizes itself to the minimum its content asks for, and an unwrapped
label reports its whole first line as that minimum, so a long help string stayed on one line —
1273 logical pixels for the Show Original help, which no placement keeps beside a control near
the screen edge. Every tooltip label the host installs now wraps at 300 pixels, the width wx's
native control wraps at, and the popup grows vertically instead. And since one popup serves every
tooltip of a window while a window only ever grows, a short help string inherited the box its
longer predecessor had needed; the GacUI adaptation now re-fits the tooltip popup to its content
on each timer tick. The workspace smoke opens three of these popups, checks each for the wrapped
width and its own text height, and captures them beside the edit box's other screenshots.

What the edit box still owes wx is the toolbar inventory that would carry the pick's icon into
the command bar.
