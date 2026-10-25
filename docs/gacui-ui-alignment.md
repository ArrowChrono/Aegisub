# Main workspace UI alignment (UI-1)

UI-1 is **in progress**, not a full wx screen/interaction parity sign-off. It fixes
observed main-workspace differences one increment at a time and keeps a repeatable
private-desktop review around them. It does not add optional application tools.

## Current source reconciliation and next work (2026-10-20)

Use the [migration master ledger](gacui-migration-ledger.md#scope-and-status)
as the canonical current inventory and
[priority/dependency index](gacui-migration-ledger.md#next-work-and-dependencies),
including older unported capabilities and recent exp increments. This topic
retains workspace-specific evidence, not a competing backlog. Dated sections retain their original
source, failures, images and acceptance scope. Their last paragraph is not a
reliable missing-feature list: later focused topics supersede old counts and
scope exclusions without retroactively passing earlier failed gates.

The original 2026-10-20 inventory was source-bound to `a69b80fc5`, after semantic merge
`a953b8c9e` integrated the previous Gac parent `d216071aa` with exp through
`ee5e16ce8`. Its selected regression evidence is recorded separately. This documentation audit
adds no runtime evidence and does not expand those selected results into full
parity. The final exp corrections cover a standalone presenter-smoke include dependency,
collector-test observation and original inventory fixture delivery, not product
changes.

- **Already implemented:** the main editor, menus, status fields and media pane
  declarations have XML owners; the native grid retains its C++ provider and
  virtualization owners with generated row/header templates. Commands Bar and
  Hotkeys editing, adaptive columns, supported Preferences consumers and the
  ordinary style/tool/Lua/Export workflows have focused topic documents. In
  particular, [Commands Bar](gacui-commands-bar.md), [toolbar routes](gacui-main-toolbar.md),
  [adaptive grid columns](gacui-grid-column-layout.md) and [Preferences](gacui-preferences-port.md)
  supersede the historical blanket absence claims below. Standalone diagnostic
  fallbacks and data-driven command-row construction do not require a wholesale
  XML/MVVM rewrite.
- **Folded-grid implementation with scoped acceptance:** commit `a69b80fc5`
  (from Gac parent `3201b784d`) gives native provider/display navigation the
  shared folding projection, converts input to source selection and registers
  all eight fold commands. `QueryRows` windows are display-based while each
  projected `row_index` retains source identity. XML gutter/header-menu controls
  consume the existing folding-column option. The
  [folded-grid topic](gacui-folded-grid.md) records the complete 14-case,
  two-process Windows RelWithDebInfo / 125% native pass, exact 12-test
  regression aggregate, all 11 changed-C++ static contexts and retained earlier
  failures. This is not all-DPI/platform, exhaustive adapter/guard or full
  wx/Gac acceptance.
- **Numeric-step follow-on accepted (2026-10-26):** Layer and all three margins
  reuse the application `NumericSpinner` with one optional host request, shared
  mouse/keyboard dispatch and unchanged default-consumer behavior. The user's
  follow-on decision makes complete integer input live-commit while preserving
  raw text/caret; Actor/Effect remain Enter-committed. Semantic Flow wrapping
  preserves readable extremes and time widths without raising the supported
  window minimum. Focused A3 and same-session/restart I1 passed on Windows x64
  at DPI 120. Historical widths below are not current measurements; see the
  [numeric contract, failures and acceptance limits](gacui-numeric-metadata-spinners.md).
- **Combination/environment acceptance remains:** full paired wx/Gac editing
  and AV review, proportions, other supported DPI/transitions, real IME, native
  clipboard transport and physical presentation are not implied by the focused
  passes. Ordinary ASS/SSA/SRT Open and Manager TXT import are distinct from
  remaining input-format and charset/from-video/recovery-picker work.

Older gaps are not limited to the latest exp additions: Join's four modes,
Swap, row Select All, frame/cursor splitting, Recombine, selection history and
wx return-anchor behavior remain separate from completed folding. Gac retains
six sort keys, not the four added text/length keys. The
[editing/grid/selection ledger](gacui-migration-ledger.md#editing-grid-and-selection)
keeps these distinct from [recent exp increments](gacui-migration-ledger.md#recent-exp-increments).
Registered Select Lines lacks a default XML-menu entry, while Timing
Post-Processor works from the toolbar but lacks a default Timing-menu leaf.
The amplitude slider works without the missing Shift+wheel gesture. None of
these source-audit findings is new runtime acceptance.

The folded-grid migration reuses `AssFile::Folding`, `SubtitleGridFolding`
display/source conversion and `presentation::BuildFoldedSubtitleGridWindow`.
Its existing `Subtitle/Grid/Show Folding Column` option defaults to enabled,
but allocates no gutter without groups or when hidden; hiding controls does
not change document fold state. The compact slot stays inside Line, preserving
the eight content columns and same-instance manual-width ownership. Source
selection/active/anchor, history and saved scroll remain distinct from display
extent. Same-active metadata folds preserve a valid timing draft through the
editor owner; active-interior collapse and external hidden-row reveal retain
their separate transition contracts. The
[historical proposal](gacui-probe-progress.md#next-folded-grid-batch) is retained,
while the [current workflow and evidence ledger](gacui-folded-grid.md#bounded-real-entry-workflow)
describe the accepted 14-case, two-process scenario and its retained failure
chain. The fourth complete attempt passed; all three earlier failures remain
counted under the explicitly authorized maximum of five attempts, with no
unchanged fifth rerun. Other DPI/platforms, separate hidden-active adapter
routes and the exhaustive command-guard matrix retain their own limits. The
later structural inventory includes exp's Unicode-whitespace split and Join
with ASS `\N` variants; those remain separate candidates, not newly authorized
work or commands acquired through the fold migration.

The retained Save As HTTP timeout still has unknown root cause and introducing
commit. Its three-launch/900-second diagnostic budget is exhausted. The separate
managed `File.Replace` Win32 1175 remains reproduced with unknown root cause.
The [entry-persistence record](gacui-entry-persistence.md) distinguishes those
failures from successful ordinary persistence workflows; neither is repaired by
this document update or included in the folded-grid scope. No automatic
highlighting, new visual tools or column-width persistence is proposed.

## Historical status and next work (2026-10-04)

The sections below mix method (the isolation contract, the operation inventory,
Reproduce) with the work log in the order the work was done. This subsection
describes the 2026-10-04 edge, not current implementation status. Later sections
distinguish source migration, independent and integrated validation, and their
remaining visual/interaction acceptance limits. See **Reproduce** for how
to build and run the suites, and read the closing note there about what a green
suite does not prove.

Aligned and paired against wx so far: the edit box's whole middle band (metadata
fields, the four style toggles, font face and size, the four colours, the
create-and-advance button, the three time display modes, Show Original with the row
it reveals, and the editable duration field), the arrow-key stepping that stands in
for wx's spin fields, the edit-box font options, Enter-to-advance in the body,
picking a colour out of the displayed video frame from a double-clicked colour
button, that pick's hover magnifier, and hover help that wraps and re-fits to its
text.

Remaining work at that checkpoint: command coverage, XML ownership and acceptance
limits. Use the current reconciliation above before selecting any of these items:

1. **Main toolbar command coverage.** The XML view now declares wx's 29-command
   `main` bar in its original order with its eight separators and resource-pack
   icons. New/Open/Save and the two frame-snap operations bind to the existing
   editor commands; the other 24 operations remain disabled until their host
   implementations exist. The `audio` bar now follows the wx command/icon
   inventory and right-side Link/CH layout; the `video` bar remains further
   alignment work. The `visual_tools` toolbar is not part of this work, since
   the Skia visual tools are a removal candidate. The closing section records
   what has and has not been validated for this source increment.
2. **Menu command coverage and XML ownership.** The XML now orders the nine
   top-level menus as File, Edit, Subtitle, Timing, Video, Audio, Automation,
   View, Help. Automation stays disabled without a script host; Help's eight
   operations are visible but disabled. File/Edit/Subtitle/Timing leaves, Tools
   and Help are now XML-owned. Audio/Video/View leaves are also XML-owned;
   workspace editor and audio panes are also XML-owned. The video pane,
   standalone views and grid/status construction remain incremental migration
   work without changing their command behavior.
   The table below is the **pre-XML-toolbar implementation inventory**, not a
   current source-grep count. A toolbar name or disabled item is not a host
   implementation:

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

   The original counts came from `src/libresrc/default_menu.json` and command-name
   searches under `src/ui/gacui`. After the XML conversion, that search is no
   longer an implementation oracle: disabled toolbar entries deliberately carry
   their command names. Use the actual command binding/state and the fresh
   `main-toolbar-inventory.tsv` artifact instead.
3. **Spin arrows were undecided at this checkpoint.** The 2026-10-26
   [numeric-spinner follow-on](gacui-numeric-metadata-spinners.md) resolves this
   sub-item with explicit host semantics and local semantic wrapping. The old
   measurement below remains historical evidence, not a present limitation.
4. **Whole-workspace proportion review** at 120 DPI, and coverage beyond the single
   DPI the environment currently measures and beyond the supported window minimum.

Two claims this document made earlier and later retired: that wx tints its colour
buttons (it sets the command's icon bundle once and never touches it), and that host
tooltips never reach a size (they do — the real defects were an unwrapped label
claiming its whole first line and a shared popup that only ever grows). Treat a row
of the historical inventory table as a checkpoint finding, not a current gap or
a framework limitation; the current reconciliation above identifies what remains.

`gacui_native_clipboard_smoke` fails in this environment before its process starts:
its PowerShell supervisor cannot create a private window station (access denied). It
is environmental, predates the recent increments, and is not something a UI change
should be chased against.

## Isolation contract

Run the commands below from the repository root. Both supervisors launch their
owned process on a newly created Windows desktop which is **never switched to
the input desktop**. Profiles, copied documents and outputs belong to the run's
artifact directory. There is no global mouse/keyboard injection. Clipboard content transport in
the audited text-input suites is mandatory process-local; private desktops alone
do not isolate WinSta0 clipboard contents. Earlier direct-dispatch gaps are
recorded below and are not claimed as clipboard-isolated acceptance. GacUI's
owned-window IO checks the desktop identity before every command;
an unavailable private desktop fails the run rather than falling back to the
user's desktop. The real-media audio sink reads decoded PCM without producing
audible output.

The GacUI supervisor has a finite process-tree timeout. The wx reference capture
has a 65-second startup deadline, a bounded capture phase and a 90-second outer
deadline. A capture/readiness failure is retained as a failure, not retried until
it looks successful. Neither a blank bitmap nor a created HWND establishes
visual acceptance.

## Historical paired operation inventory

This table retains the early UI-1 checkpoint's operation comparison, including
then-missing fields and menu owners later superseded by focused topics. It is
not a current capability/priority matrix; use the
[migration master ledger](gacui-migration-ledger.md#scope-and-status).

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

**Historical checkpoint, superseded for these fields on 2026-10-26:** the pinned framework
headers contain no spin, numeric-up-down or equivalent control, so wx's arrow
widgets cannot be themed into existence. The port took only the keyboard half of
wx's `wxSP_ARROW_KEYS` plus `EVT_SPINCTRL` contract: Up and Down step and commit
immediately, layer clamps to `[0, 0x7fffffff]` and margins to `[-10000, 10000]`,
a field whose text is not a number steps from the row's committed value, and the
margin increment follows `Subtitle/Edit Box/Margin Spin Step` through the
store-optional wrapper so a host with no options store still works.
`EditorNumericFieldsStepWithArrowKeys` covers that path.

At that checkpoint, visible arrows remained undecided. Drawing them
inside those field widths kept the row at 575 logical px but left layer a
32 px text area and each margin 36 px, which cannot display the clamped extremes
`2147483647` and `-10000`. Drawing them beside the fields makes the row 639 px
against the 620 px `EditorMinWidth`, so either the supported window minimum rises
or the three time fields shrink to pay for it. wx itself does not face this choice
because it wraps its button bar onto a second line when the pane is narrow, which
was the two-row shape this port then had.

The current application-owned spinner is now integrated rather than requiring a
framework theme control. The four allocations are Layer 116 and each Margin 86;
the three margins and formatting tools retain their own Flow groups and wrap
without shrinking time fields or fonts. The actual 1040-by-740 logical minimum
at DPI 120 remains supported. Complete content minimum, intrinsic Commands Bar
minimum and requested splitter height have distinct owners. Current mouse/key,
live-input, default-consumer and geometry evidence is in
[numeric metadata spinners](gacui-numeric-metadata-spinners.md); the old
575/639/620 measurements above must not be reused as current allocation data.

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


## XML-owned main toolbar and menu shape (2026-10-04)

This increment moves the main-toolbar view out of `EditorWindow` and into the
self-contained `resources/workspace.xml`. XML owns the 29 buttons, their order,
eight separators, 24-DIP bounds, 16-DIP image areas, wrapping tooltip content and
the compact trailing Tools menu. It also owns Tools' existing host-extension
leaves and sort groups, the nine top-level menus, and Help's eight disabled leaves.
The extra Save As/Undo/Redo/Insert/Delete controls are actual Tools menu items,
not enabled-but-hidden focus stops left behind in the editor pane.

C++ supplies static references to the generated view, resource-pack image data,
command actions and enabled/checked state. `ImageFrame`'s stretch and visually
enabled binding are declared in XML rather than being built as a second visual
tree by C++. The Lite host keeps its existing compile-time bridge; this is not a
new reflective binding framework, nor a claim that every existing host control
already follows MVVM. In particular, most main-menu leaves and the edit/audio/
video panes still need the same view-ownership treatment in future increments.

The menu adapter no longer constructs top-level menus or a special menu-button
subclass. State is projected when editor/media/playback/options change, before
Alt access-key collection, rather than only when a popup is about to open. The
execution dispatcher retains its own guard, so a stale enabled leaf still cannot
operate a closed media source. The E2E scenario keeps that stale-view test by
explicitly perturbing the leaf after verifying its immediate disabled state.

The original main-toolbar choice was introduced by `e15066a5f6`; `feb9b3ae5a`
fixed its text-width wrapping but not the inventory. The Audio-before-Video menu
order originates in `bd8fb264ce` and was retained when `aa0cc5f183` added the
leading editor menus. The fix separates view definition from command coverage:
drawing the wx icon does not pretend that the missing operation exists.

### Verification scope for this increment

The shared vcpkg installation is being rebuilt by another task. Do not modify
its settings or run old host executables as evidence for these changes. The
independent XML preview uses freshly generated classes, the prebuilt pure-vendor
GacUI runtime and the real bitmap resource pack on an owned private desktop;
it does not link the Aegisub document/media adapters. Consequently its screenshots
can establish view composition, icon rendering and containment only, not host
command execution, live media behavior or full workspace parity.

The integrated scenarios have been extended, but their execution remains pending
until the dependencies are available:

- `gacui_workspace_smoke`: native input across all disabled toolbar operations,
  native New/Open/Save and both frame snaps, existing document/media/undo oracles,
  and 1040/1280/1600-DIP toolbar containment. It writes a command/help/state TSV.
- `gacui_media_commands_smoke`: nine-menu order/access keys, native Help popup and
  disabled leaves, unavailable Automation input, immediate closed-source state,
  stale-leaf execution guards and existing Alt/focus/playback paths.
- `gacui_media_workflow_smoke`: existing real-media multilingual 24-row UI-1
  workflow and final full-workspace captures; this is the integrated visual gate.
- The directly related editor/timing/hotkey/paste-over suites and full C++ runner
  are also pending; resource compilation is not a substitute for these runs.

Rebuild the affected targets in their existing RelWithDebInfo build trees, then
run the suites from **Reproduce** plus `gacui_media_commands_smoke` and
`gacui_paste_over_smoke`. Retain fresh failed runs as well as final screenshots.
Do not close UI-1, the 24 unimplemented toolbar operations, other DPI acceptance,
physical presentation, native clipboard or IME on the strength of an XML preview.


Independent view validation for the source XML completed successfully:

- Fresh GacGen output and a newly compiled preview executable (RelWithDebInfo,
  x64, pure-vendor GacUI runtime plus the actual bitmap pack), not an older host.
- Actual DPI: **120**. Preview logical window sizes: **1040x900, 1280x900,
  1600x900**; device captures: 1300x1125, 1600x1125, 2000x1125. These are not
  the integrated host's 1040x740/1280x800/1600x1000 acceptance sizes.
- Final artifacts: `build-gacui/artifacts/xml-main-toolbar-preview/run-20261004-final`.
  The three width BMPs, recursive control TSVs, explicit 29-icon geometry TSVs,
  result, XML input snapshot/hash and compilation logs are retained there.
  XML SHA256: `B6DDDD14CF7F9E2EF1F7827A7A30D9B2A7240B98AEBCA337ED091B9F316F912C`.
- The main agent reviewed the 1040 and 1600 original captures against the retained
  wx toolbar reference. All 29 icons, their separators, nine-menu order and the
  trailing Tools menu are visible. Geometry checks independently confirm each
  image decoded, positive button widths, no overlap and viewport containment.
- The private desktop was never switched to the input desktop; capture observed
  the owned Direct2D target before Present. No global mouse/keyboard or clipboard
  input was used. Generation and compilation each have a 120-second limit and
  the render process has a 45-second total limit.
- Reproduce from the repository root with
  `& build-gacui/artifacts/xml-main-toolbar-preview/build.ps1 -RunName run-new-unique-name`;
  the build-local README documents its dependencies and deliberately narrow scope.

`git diff --check` passed. The initial tidy attempt failed while the shared
installation lacked Boost headers; that diagnostic is retained. After the headers
became available, all five changed production `.cpp` files completed usable
`clang-tidy` analysis against `build-tidy` with the fresh generated XML headers.
No own-source modernize/performance diagnostics were emitted; pre-existing header
and readability warnings remain. Logs are under `build-tidy/main-toolbar-tidy`.

The formal RelWithDebInfo build of `AegisubGac` and the directly related smoke
targets was attempted again, but CMake regeneration failed because the actively
rebuilt shared installation still lacked the pugixml package configuration.
The failure is retained in `build-gacui/main-toolbar-build.log`. Full host build,
E2E and the complete C++ test runner remain **unverified**, not passed.

On 2026-10-04 the user explicitly authorized a source-checkpoint commit before
those integration gates, temporarily excepting the usual pre-commit build/test
requirement. This checkpoint must not be treated as an integration sign-off.
Before committing, the native Save assertion was corrected to the model's saved
revision transition, and the existing real-media and Skia-audio Undo/Redo input
paths were adapted to click the actual Tools popup on its owned desktop rather
than obsolete main-window coordinates. Their behavioral assertions are unchanged.

### Next increment

First finish the deferred integration gate: rebuild the affected host targets,
run workspace/media-commands/media-workflow/editor/timing/hotkey/paste-over and
Skia-audio-window scenarios on private desktops, inspect new full-workspace media
captures, and run the full C++ suite. Keep failed runs and fix this checkpoint's
regressions before extending the UI.

Then migrate the remaining main-menu leaf trees into XML. Bind the same command
registry and state projections instead of changing behavior while moving views.
After that, apply the same separation to the edit/audio/video panes one coherent
pane at a time. The 24 disabled toolbar operations are a separate capability
backlog; displaying their icons does not require implementing them all at once.


## Restored-dependency integration validation (2026-10-04)

The source checkpoint's deferred integration gate has now been exercised with
fresh RelWithDebInfo/x64 executables. `AegisubGac` and the eight directly related
smoke targets built successfully in `build-gacui`; the full `gtest-run` was rebuilt
in the existing `build-dir` without changing either build tree's configuration.

The first run exposed three checkpoint integration defects, now corrected:

- The XML flow inherited GacUI's `FromBottom` baseline. A 24-DIP icon button and
  the theme's 26-DIP Tools button therefore had different top edges despite
  occupying one row. All main-toolbar flow items now explicitly use `FromTop`
  with zero distance; icon sizes and containment assertions are unchanged.
- Paste Over's old menu test assumed ten Tools items and a fixed ninth ordinal.
  The expanded XML menu invalidated that layout assumption. The scenario now
  opens Tools and selects Paste Over with owned native input, verifies unique
  command identity, enabled state and actual popup ownership, and retains its
  original field/history/media/guard assertions.
- The supervisor's expected assertion list placed the three added toolbar
  operations ahead of their actual scenario stages. It now matches the exact
  stage order; the worker's full assertion list and strict supervisor check stay
  intact. Failed private-desktop runs are retained under the normal artifacts.

The complete C++ run also exposed a pre-existing expectation missed by
`11646b3edb`: wx's shared-runtime link declaration gained `aegisub_bitmaps`, but
`host_boundary_policy.shared_app_runtime_is_compiled_once_and_linked_by_both_hosts`
still expected the old declaration. Its exact dependency expectation now includes
that library; the boundary assertion is not removed or made permissive.

Validation of this restored source state:

- All eight relevant suites passed: workspace, media-commands, media-workflow,
  editor, timing, hotkey, paste-over and Skia-audio-window. Seven suites passed
  together in `build-gacui/main-toolbar-e2e-alignment.log`; workspace's successful
  strict-supervisor rerun is `build-gacui/main-toolbar-workspace-accepted.log`.
- Full C++ runner: **2825 cases, 2789 passed, 36 conditional skips, zero failures
  and errors**, with a 180-second total bound on a private desktop. Accepted XML
  and supervisor metadata are copied to
  `build-dir/artifacts/xml-toolbar-validation/accepted-full-results.xml` and
  `accepted-supervisor.json`. The first failed runner's observed summary is also
  retained there; its original XML filename was unfortunately reused, so that
  summary must not be described as an original full failed XML artifact.
- Real-media capture:
  `build-gacui/artifacts/gacui-media-workflow-df68cf2928bb427cac1de94c590233fb`.
  The main agent reviewed the actual 1040x740 and 1600x1000 BMPs: the toolbar and
  menu shell remain in one row, and decoded video with multilingual overlays,
  audio waveform, metadata/body editors, selection and status are visible.
- The compiled XML snapshot for this acceptance stage is preserved at
  `build-gacui/artifacts/xml-toolbar-integration-accepted/Resource.xml`, SHA256
  `150B686BF0E98DD3B16AA3FFEA97079FF6A4C1064489F10472E21752EA1317DF`.
  Later menu migration invalidates that snapshot as evidence for its own view.

One visual observation remains open rather than being concealed by passing tests:
the large-window grid capture realizes only about five rows despite the 24-row
fixture and generous pane height. Source inspection shows virtualized row
arrangement and immediate resize/capture, but does not yet distinguish a capture
settling defect from a live viewport defect. That needs measured view bounds and
realized-row data before a grid fix; these results do not sign off the entire
workspace proportions, all rows, other DPI, clipboard or IME behavior.


## XML-owned File/Edit/Subtitle/Timing leaves (2026-10-04)

The next view-ownership increment is complete: XML now declares the four menus'
31 bound command leaves, 22 unimplemented/disabled leaves, both Subtitle sort
submenus and their 12 leaves, separators, labels, access keys and shortcut hints.
The order and implemented command inventory are preserved; this does not add
styles, find/replace, scene snapping or the other unavailable tools.

`WorkspaceMenuView` contains only borrowed generated control references.
`WorkspaceLayout::GetMenuView` maps stable generated `ref.Name` fields to command
identities. The adapter's `BindItem` registers behavior and state on those controls;
it no longer locates editor leaves by ordinal or display text. The pre-existing
Audio/Video/View construction uses the same registry binding but remains a future
XML migration. Guard/state subscriptions and menu shutdown ordering are retained.

The extended private-desktop media-commands scenario uses a three-row multilingual
fixture with comments, actors, layers, margins, effects and distinct timings. It
opens and saves through actual File popups; verifies Undo/Redo; enters both sort
submenus; uses native grid selection for the selected block; inserts, duplicates
and deletes; reverses those changes; snaps both time boundaries to the displayed
25 fps frame; saves as another file and compares all reloaded dialogue metadata.
It also executes XML access keys `Alt-E`, then `U`/`R`, checking restoration of all
original rows and the exact saved checkpoint, not only popup opening.

Two new-scenario defects were corrected without relaxing business guards: dynamic
Undo/Redo/Move-up disablement was initially mixed into the 22 unimplemented-leaf
count, and direct document selection bypassed the grid-to-editor state refresh.
The scenario now classifies by registered control identity, retains native clicks
on all disabled entries, and establishes selection using native Home/Shift-Down
input. Earlier failures remain in separate artifact directories.

Final-source evidence:

- Build: `build-gacui/editor-menu-xml-build.log` plus the incremental media-command
  builds, RelWithDebInfo/x64. All affected application/smoke targets built.
- Eight relevant suites passed together in
  `build-gacui/editor-menu-final-e2e.log` (33.39 seconds). The additional final Alt
  access-key phase passed in `build-gacui/editor-menu-alt-e2e.log`.
- Full C++ runner rebuilt and rerun: **2825 cases, 2789 passed, 36 conditional
  skips, zero failures/errors**, within the private-desktop 180-second bound.
  Fresh files: `build-dir/tests-runtime/editor-menu-full-results.xml`,
  `build-dir/editor-menu-full-desktop.json`, `build-dir/editor-menu-full-gtest.log`.
- Final menu artifacts:
  `build-gacui/artifacts/gacui-media-commands-b5921ed7dbff44bfa4796044fb04774f`.
  File/Edit/Subtitle/sort/Timing and Alt-Edit BMPs are owned-popup Direct2D captures
  before Present. The TSV records the actual command binding, enabled state,
  labels, access keys, shortcuts and bounds. State and saved ASS files are kept.
- The main agent inspected File, Subtitle, sort and Timing originals: item text,
  disabled states, submenu arrows and shortcut columns are visible and contained.
  `editor-menus-review.png` is a montage of original captures, not a mockup.
- Fresh real-media workspace artifacts:
  `build-gacui/artifacts/gacui-media-workflow-5b5526d1f7df433f88c0010edd7ac479`.
  The new 1040x740 composition was reviewed; the previously noted large-grid
  realization/capture question remains open.
- Compiled XML SHA256:
  `D7C29FACD55BE5A2CB919A549CFCF50439AC0B7CD8EC3BD6C44A66F1496EA129`.
- Changed C++ sources and the corrected scenarios received usable clang-tidy
  analysis against the separate `build-tidy` database with fresh generated XML
  headers. The boundary-policy analysis disables its unavailable PCH (`/Y-`);
  its earlier compiler diagnostic is retained. There are no new modernize/
  performance diagnostics on changed code; existing warnings are not suppressed
  by changing the project's analysis policy.

### Paired wx AV reference remains a separate gate

A newly rebuilt wx executable was attempted once with the fresh real-media input,
staged decoder runtime and the original full-AV capture procedure. It still failed
its 65-second readiness deadline. Artifacts:
`build-gacui/artifacts/xml-menu-wx-reference/ui1-wx-reference-a89104db7e834de0bc88e3f455bacc49`.
The main agent inspected its retained startup bitmap: subtitle controls and grid
were rendered, but the video area was empty and the full-AV readiness file was
absent. This is a failed full-AV run, not an accepted paired capture and not a
reason to substitute a subtitles-only run. No input desktop switch or global
input was used in any of these validation processes.

Next: measure the large-grid view/realized-row behavior so captures do not conceal
an unaccepted viewport issue; migrate Audio/Video/View leaves using the same static
view bridge, then the editor/media panes in coherent increments. Full wx AV pairing,
other DPI, physical presentation, native clipboard, IME, spin arrows and missing
command implementations remain explicitly open.


## Grid capture settling: measured root cause (2026-10-04)

The large-window row gap was a capture-sequencing defect, not a live grid that
hard-coded five rows. The UI-1 resize/capture loop and pre-Present observer were
introduced by `feb9b3ae5a`. They forced the composition tree but never dispatched
GacUI's queued `GuiScrollView::CalculateView` callbacks. The underlying grid
`UpdateView` implementation originates in `4d97e00c31` and remains unchanged.

The normal diagnostic run and a separate read-only CDB launch on a private desktop
produced the same measurements. At 1600x1000, the container/view height already
was **366 logical pixels**, but the capture still had **4 realized rows** and
scroll page **106**. After the queued calculation/arrangement callbacks ran, it
had **14 realized rows** and scroll page **366**. CDB verified the x64 Rect layout
and traced `SubtitleGrid::UpdateView` through `GuiScrollView::CallUpdateView` from
its deferred CalculateView callback; no target data or registers were changed.
Debugger timing effects are explicitly not treated as normal performance evidence.

Reproducible diagnosis artifacts:

- Normal run:
  `build-gacui/artifacts/grid-probe-normal/gacui-media-workflow-637299227c0d4186b09abe688329a43d`.
- CDB trace and matching measurements:
  `build-gacui/artifacts/grid-cdb-probe/run-35a2a22dff204b9ca0df8c0f7fc4ab3d`.
  The build-local `run-probe.ps1` uses the existing private-desktop owner with a
  120-second debugger/tree limit, no global input and no desktop switch. Matching
  EXE/PDB files and hashes are retained in the probe's `baseline-bin` directory.

The capture helper now uses the existing owned-window FIFO dispatch barrier,
extracted from native key IO without changing its 32-dispatch/5-second bound,
exception propagation or desktop check. Capture commits layout and queued/nested
arrangement callbacks before installing the observer and reading the rendered
composition. This is a deterministic UI-dispatch protocol, not a retry-until-pass
loop, and it does not inflate caches or change the production grid renderer.

UI-1 writes `ui1-grid.tsv` before/after capture, records final region geometry,
and verifies that realized rows are contiguous and exactly cover the measured
viewport at the observed row height (clamped to the document's row count). It
also checks scroll page against the current view size and retains the existing
exact document/selection/history oracles.

The first fixed capture run passed media-workflow, workspace, media-commands and
virtual-grid suites (`build-gacui/grid-capture-fix-e2e.log`). Its actual 1600x1000
BMP was reviewed and shows rows 1 through 14 filling the pane, with no former
large blank band:
`build-gacui/artifacts/gacui-media-workflow-e566bb90bcdf4d61bd2a5c41fb251c43`.
The observed grid/capture question is now explained and this resize scenario is
accepted at 120 DPI. Other DPI and broader workspace proportion parity remain
separate acceptance work; later menu-source changes require fresh regression runs.

## XML media menus and visible checked state (2026-10-04)

Audio, Video and View now declare their 57 leaves (44/8/5 respectively) and
Audio's Audition, Timing and Options groups in `workspace.xml`. The generated
workspace view supplies static command references; the C++ registry keeps the
existing execute, guard, repeat and checked behavior without constructing menu
controls. Detach remains last in View. A host without a detach callback leaves
that XML command disabled. Media/editor panes remain the next XML migration;
this increment does not introduce a generic MVVM framework or implement the
remaining disabled commands.

The native menu scenario exposed an immediate checked-state notification gap:
`SetVideoDetached` now refreshes command state after the successful transfer and
layout, so detach/dock is reflected before reopening the menu. The original
detach implementation was introduced by `6395d7cdf5`. Playback's main-client
layout oracle now excludes controls owned by menu popup hosts; those were
incorrectly measured against the main client at popup-local (0,0). Actual
main-window bounds and overlap checks are retained.

Visual review separately found that DarkSkin does not render Selected as a
checkmark: logical checked assertions passed while Options/View screenshots had
no visible indicator. Thirteen declared checked leaves now own XML SolidLabel
marks in the existing left icon slot: seven toggles use a tick and six mutually
exclusive modes use a dot. Visibility binds to the actual button Selected,
font to DisplayFont and colour to VisuallyEnabled. No vendor theme, C++ graphics
construction or duplicate selected-state store was added. Static generated
mark references let E2E inspect actual composition visibility, glyph, font,
colour and slot bounds before/after native actions.

Validation for the final source, RelWithDebInfo/x64:

- Independent GacGen succeeded:
  `build-gacui/artifacts/menu-mark-xml/gacui-generated/AegisubWorkspace`.
- Twelve affected smoke targets rebuilt successfully:
  `build-gacui/menu-mark-fixed-build.log`. The initial marker-test build failure
  (a same-named RGBA helper hiding the GacUI Color type) is retained in
  `build-gacui/menu-mark-final-build.log`; the type is now explicitly qualified.
- Media-commands first passed independently, then all twelve E2E suites passed
  in 59.35 seconds: `build-gacui/menu-mark-first-e2e.log` and
  `build-gacui/menu-mark-final-e2e.log`. Suites: workspace, media-commands,
  media-workflow, editor, timing, hotkey, paste-over, Skia audio-window, grid,
  audio, playback and waveform. Processes used private desktops, bounded
  supervisors and owned-window input, with no input-desktop switch or global
  mouse/keyboard input.
- Full C++ tests passed: 2825 cases, 2789 passed, 36 conditional skips, zero
  failures/errors. Fresh XML and isolated-desktop metadata:
  `build-dir/tests-runtime/menu-mark-final-results.xml` and
  `build-dir/menu-mark-final-desktop.json`; console log:
  `build-dir/menu-mark-final-gtest.log` (180-second total bound).
- Updated layout and media-menu test clang-tidy runs exited successfully:
  `build-tidy/main-toolbar-tidy/menu-mark-workspace_layout.log` and
  `menu-mark-gacui_media_commands_smoke.log`. No new modernize/performance
  warning occurs in the changed implementation; existing header warnings remain.
  Earlier affected-file tidy logs are retained alongside them.

The final media artifact is
`build-gacui/artifacts/gacui-media-commands-005c785967fe44a9a2f2cb8e27d9382b`.
It records all 57 leaves and mark geometry in `media-menu-layout.tsv` and native
state transitions in `media-menu-state.tsv`. It includes actual Audio, Options,
Video and View popup BMPs plus detached/docked workspace captures. Native input
toggles and restores five options, exercises all four mutually exclusive View
modes, detaches/docks the existing video control and retains exact
selection/document/history, transport, source generation and frame-3 oracles.
The main agent inspected final Options and View original captures: ticks and
the full-mode dot are visible, aligned in the left slot and do not cover labels;
the Audio popup also visibly distinguishes Spectrum from Waveform and shows the
spectrum toggle tick. Logical state checks are not used as pixel evidence.

Fresh real-media resize artifact:
`build-gacui/artifacts/gacui-media-workflow-e1454959d900453e9e23c4af5642c51a`.
The main agent inspected `ui1-1600x1000.bmp`: rows 1-14 fill the grid pane.
`ui1-grid.tsv` again records 366-pixel view/scroll page and 14 contiguous realized
rows after capture synchronization. Smaller 1280x800 and 1040x740 sizes retain
their measured viewport coverage assertions.

This accepts this XML/menu/resize increment at the current 120-DPI configuration,
not full wx parity. Full wx AV pairing remains failed at its readiness deadline
as recorded above; other DPI, physical presentation, IME/native clipboard,
spin arrows, workspace proportions and missing command implementations remain
open. Next: migrate coherent editor/media pane declarations while retaining
these host behavior and visual artifacts.

## XML workspace editor panel (2026-10-04)

The workspace editor now binds directly to declared XML controls rather than
constructing a standalone visual tree and reparenting it. `EditorPanelView`
contains only borrowed generated references, not a second document or selected
state. Its declaration includes:

- Comment, Style ComboBox/TextList, Actor, Effect and character count, with the
  existing style:actor:effect 2:2:3 column proportions.
- The adaptive numeric/button flow: Layer, Start, End, Duration, three margins,
  ten style/font/colour/advance buttons, three time modes and Show Original.
- Editable body, selectable/copyable original text and its four command buttons.
- Existing editor help texts and hidden Apply/Discard command controls.

C++ retains document transactions, validation, event subscriptions, selected and
enabled state, the runtime edit-font options, bitmap decoding/resource injection,
and the original-row height request. XML declares image elements and their
Enabled binding. Images are declared on each button's BoundsComposition, not
its theme content container: DarkSkin's latter adds a 4/2-DIP inset that would
otherwise shrink the old 24-DIP image inside a 28-DIP button. The ten generated
parents are recorded in
`build-gacui/artifacts/editor-panel-xml/image-parents.txt`.

Tooltip controls and text are declared as themed XML Labels; the existing
InstallTooltip adapter only configures wrapping on their theme-owned text
nodes. It does not create a tooltip control or graphics tree. Colour help uses
CDATA with a real line break (normalized by GacUI to CRLF). The main agent's
first actual screenshots rejected the attempted raw SolidLabel tooltips: they
wrapped one character per line, used black text on the dark background and
exposed a numeric XML newline entity as literal text. That unaccepted run is
retained in
`build-gacui/artifacts/gacui-workspace-0de7d3be97cd4fd58dc2b7fd593cdaa9`;
its green E2E result is explicitly not visual acceptance.

Review also found a pre-existing capture-owner gap in the tooltip scenario from
`c647de0cfb`: a queued hover from an earlier toolbar input could replace the
third manually displayed help. The scene now moves the owned pointer to a
neutral client location to cancel unrelated hover, then verifies actual tooltip
owner and content before and after capture. Existing width, exact fitted-height
and shrinking assertions remain. Known help must fit within ten normal text
lines, and the colour tooltip must contain the real line break and exact text.
The XML control identity/edit-mode checks extend the existing workspace scene;
Show Original in the real-media scene now uses native owned-window clicks, not
programmatic Selected setters. No new unit tests or test targets were added.

Final validation, existing RelWithDebInfo/x64 configurations:

- Independent codegen succeeded in
  `build-gacui/artifacts/editor-panel-xml/gacui-generated/AegisubWorkspace`.
- AegisubGac and twelve affected smoke targets rebuilt successfully:
  `build-gacui/editor-panel-tooltip-build.log`. The final workspace-capture
  assertion update rebuilt in `build-gacui/editor-panel-tooltip-owner-build.log`.
  Initial Visual Studio-update and test enum-qualification build failures remain
  in the preceding editor-panel build logs; no build preset was changed.
- All twelve related E2E suites passed in 50.16 seconds:
  `build-gacui/editor-panel-accepted-e2e.log`. After the capture-owner assertion
  update, the affected workspace suite passed again in 4.42 seconds:
  `build-gacui/editor-panel-tooltip-owner-e2e.log`.
- Full C++ tests ran against the unchanged unit-test executable with fresh XML:
  2825 cases, 2789 passed, 36 conditional skips, zero failures/errors.
  `build-dir/tests-runtime/editor-panel-accepted-results.xml`,
  `build-dir/editor-panel-accepted-desktop.json` and
  `build-dir/editor-panel-accepted-gtest.log` retain the 180-second-bounded run.
- Changed CPP files passed clang-tidy. Final editor and workspace-test logs:
  `build-tidy/main-toolbar-tidy/editor-panel-tooltip-editor_window.log` and
  `editor-panel-owner-gacui_workspace_smoke.log`; layout and media workflow logs
  are under the editor-panel-restored prefix. No new modernize/performance
  warnings occur in changed implementation lines; existing header/vendor
  diagnostics remain.

The main agent inspected final actual Show Original, colour and bold popup BMPs
in `build-gacui/artifacts/gacui-workspace-5b5de7d3876a4933be2570ef7d4b28d4`.
They show normal white text on the theme background, correct line breaks and
5/4/2 lines respectively, without stale content from another owner.

The real-media XML-editor artifact is
`build-gacui/artifacts/gacui-media-workflow-4c71665d1fa6421ba43637fefa6a6918`.
Earlier panel screenshots remain in the 753dd6cf85a947ada3323b97692f2feb run.
The main agent inspected the 1040x740, 1600x1000 and Show Original BMPs: fields
and buttons reflow, icons retain their old size, and the original and its command
row do not overlap the body. The three resize scenarios preserve exact document,
selection, timing and history, grid viewport coverage, and Tab traversal.
All runtime tests used private desktops and owned input, with no active desktop
switch or global mouse/keyboard input.

Scope limits: this migrates the workspace editing view, not the separate
standalone editor, grid/status views or audio/video panes. Broader wx proportions,
full wx AV reference pairing, other DPI, IME/native clipboard, spin arrows and
missing commands remain the preceding acceptance backlog. Next coherent view
migration is the audio pane; standalone-editor reuse can follow without making
the host library depend on the workspace resource target.

## XML audio panel and nonpersistent information (2026-10-04)

The workspace audio view is now declared in XML: all 29 AudioAction buttons,
provider and track selectors/TextLists, three vertical trackers, horizontal
scrollbar, status/activity labels, adaptive header and toolbar, tooltips and the
waveform display mount. `AudioPanelView` only borrows generated controls. The
existing controller retains catalog/track data, guards, playback, options,
zoom/volume state and callback wiring. Waveform and Skia drawing remain runtime
renderer boundaries mounted inside the XML display control; this does not
maintain or extend Skia visual tools. Standalone audio construction remains the
existing fallback without a generated-workspace dependency.

The user's screenshot identified permanent information that should not occupy
workspace media area. The compact audio pane no longer shows the idle
Left/start/drag/Right/Alt/Ctrl-wheel instructions; the same help is available in
its declared display tooltip. The video pane no longer shows Loaded filename /
provider, or an idle open instruction. Actual provider selection remains an
interactive dropdown, not an informational label. Opening/progress, caching,
errors, warnings and cancellation feedback retain their existing priority and
remain visible. Video's settled display reclaims the former 30-DIP activity band.
The loaded video label originated in `feb9b3ae5a`; the compact audio idle gesture
line originated in `dd245b37ac`.

XML binds activity-cell preferred height to 18 or zero and uses NoLimit when
hidden. Header FlowItems also bind their minimum-size policy: visible items use
the theme/control minimum; hidden items use NoLimit and zero item minimum.
Simply hiding the track selector was insufficient: at 1040x740 its hidden
350-DIP item still created a second header row. The actual layout probe found
header height 54, activity height zero and display starting 32 DIPs below Open.
The repaired header is 26 DIPs and the display starts four DIPs after it, with
activity still exactly zero. Toolbar ordering remains the preceding 25-action
order; migration does not reorder playback and timing actions.

The raw-video readback helpers from `dafd239660` (workspace) and `661449ee36`
(Paste Over) invoked a render timer but never committed pending layout before
sampling. Reclaiming the transient information band exposed comparisons between
different viewport sizes. They now use the existing two-phase owned-layout/task
barrier before rendering/readback. The exact pixel, accepted-frame count,
document, selection and history assertions are retained; no comparison was
relaxed, failure scene removed or retry-until-pass loop introduced.

Validation, existing RelWithDebInfo/x64 configurations:

- Independent GacGen succeeded in
  `build-gacui/artifacts/audio-panel-xml/gacui-generated/AegisubWorkspace`.
- AegisubGac and all twelve affected smoke targets rebuilt successfully:
  `build-gacui/audio-panel-final-build.log`.
- All twelve E2E suites passed in 54.69 seconds:
  `build-gacui/audio-panel-final-e2e.log`. Earlier failures are retained in
  `audio-panel-e2e.log`, `audio-panel-capture-e2e.log` and
  `audio-panel-layout-probe-e2e.log`; their distinct repairs and measurements
  are recorded above, not treated as passing acceptance.
- Full C++ tests: 2825 cases, 2789 passed, 36 conditional skips, zero failures
  or errors, using the unchanged unit-test executable with fresh results:
  `build-dir/tests-runtime/audio-panel-accepted-results.xml`,
  `build-dir/audio-panel-accepted-desktop.json` and
  `build-dir/audio-panel-accepted-gtest.log` (180-second bound).
- All seven changed CPP files passed clang-tidy. Production files use the
  `build-tidy/main-toolbar-tidy/audio-panel-` log prefix; final workspace,
  workflow and Paste Over test logs use `audio-panel-final-`. No new
  modernize/performance warnings occur in changed implementation lines;
  pre-existing header/vendor diagnostics remain.

Final real-media artifact:
`build-gacui/artifacts/gacui-media-workflow-92338400108946c4b9c856c9d9915581`.
The main agent inspected its actual 1040x740 and 1600x1000 BMPs: both permanent
information lines are absent, normal audio header has no hidden-track blank row,
toolbar wraps in its preserved order, wave/video area uses reclaimed space, and
the large grid still fills rows 1-14. `audio-panel-layout.tsv` records actual
header/display/activity geometry and minimum sizes; `ui1-grid.tsv` and the saved
state retain the existing viewport/document/timing/history oracles. The real
provider failure scene still requires its exact error in a visible native label.
Provider identity and successful factory attempts are checked in the session,
not by requiring redundant diagnostic text on screen.

Runtime tests used private desktops and owned-window input; no active desktop
switch or global mouse/keyboard input was used. XML control identities are
verified in the existing workspace scene, and existing Legacy/standalone,
Skia rendering, timing, slider, playback, cancellation and error scenarios pass.
No new unit tests or targets were added. Native multi-track choice and other DPI
have not received a new visual sign-off in this increment. Remaining view work:
video-pane XML migration, standalone reuse and grid/status declarations, alongside
the existing full wx AV-pairing/IME/native-clipboard/spin-arrow/command backlog.

## Correct audio-box parity against wx, not the old host inventory (2026-10-04)

This supersedes the preceding decision to retain an interactive Provider header
and the old text-button inventory. The user correctly identified that those
controls are absent from wx AudioBox. Runtime success of an inherited GacUI view
was not evidence that its extra controls belonged in the aligned UI.

The workspace now has no Provider selector and no permanent Audio Open/Close/
Cancel header. The extra Video Open/Previous/Next/Close/Cancel header is also
hidden, returning those operations to the existing native menu commands.
Provider selection follows the shared Audio/Provider preference, like compact
video, instead of exposing a diagnostic dropdown. Standalone diagnostic views
retain their preceding controls. Exceptional track-choice and activity feedback
remain available; they are not normal persistent chrome.

The XML audio toolbar now follows `src/libresrc/default_toolbar.json` exactly:
20 command buttons and five separators, at array slots 6,12,15,18,24. Bitmap
resources come from the matching CMD_ICON definitions in audio/time/app commands,
including toggle_audio_medusa. Images are 16 DIP in 24-DIP root button slots.
Karaoke is declared disabled because its host implementation is not available.
Zoom/Pan helper buttons do not appear in the toolbar; their existing menu,
tracker and shortcut operations remain. The six option/link controls use actual
Selected state and visible XML selection background, not Auto+/Wave captions.

The Link bitmap and CH button are not toolbar items. As in
`src/audio_box.cpp:99-125`, they span the two rightmost VerticalZoom/Volume
trackers below them, with CH below Link. HorizontalZoom remains to their left.
Static view references and actual geometry checks verify that arrangement at
all three existing workspace sizes.

Actual screenshots exposed a new bitmap clipping defect despite successful
resource assignment: toolbar y=283..307, buttons y=307..331, and images
 y=311..327. Five separators retained default FromBottom baseline 24 while
buttons used FromTop 0. GacUI therefore moved the entire button row outside its
24-DIP toolbar clip. All five separators now also declare FromTop 0. No size
inflation or renderer modification was used to hide this cause.

Validation also corrected three stale test assumptions without relaxing their
business oracles:

- Removed native header/provider input is now exercised through actual owned
  Audio/Video menus and shared configuration. Provider attempts, selected
  provider, decoded PCM and video pixels remain exact.
- The real-waveform background point fell on a magenta keyframe marker; 754
  peak pixels were present. The oracle now chooses a column solely from marker
  geometry in the same controlled sample strip before reading colour. It does
  not search colours until an assertion passes; absent marker-free space fails.
  Peak band, peak presence and background-colour tolerance remain unchanged.
- A 1005-DIP Skia pane displayed a duration-clamped 0-1000ms viewport. Native
  delivered x=419 consequently means round(419*1000/1005)=417ms, not 419ms.
  Timing oracles use independent viewport/native-DIP mathematics with the
  existing nearest-ms/clamp contract; exact range/history checks and all drag,
  click, Alt, Shift, auto-commit and Escape scenarios remain.

A CDB launch on a private desktop confirmed a test-only null dereference in
PlaybackSmoke::CombinedInvalidationAndErrors: its layout collection still
contained the removed Provider selector. The collection now checks that both
selectors are absent and measures actual surviving controls. Read-only exception
stack/dump and matching original EXE/PDB/hashes are retained in
`build-gacui/artifacts/wx-audio-cdb-07ef9bc9ea354a978102c5afa3594b02`.
The debugger owned only that test process, used a 120-second bound and did not
change target data/registers. Debug timing is not acceptance/performance evidence.

Final validation, RelWithDebInfo/x64:

- Independent codegen succeeded under
  `build-gacui/artifacts/audio-panel-xml/gacui-generated/AegisubWorkspace`.
- AegisubGac and thirteen affected smoke targets rebuilt:
  `build-gacui/wx-audio-final-build.log`, plus the final diagnostic-copy cleanup
  in `wx-audio-final-skia-build.log`.
- Thirteen E2E suites all passed in 57.21 seconds:
  `build-gacui/wx-audio-final-e2e.log`. This includes the preceding twelve suites
  and the real-media seek suite, whose provider/menu input also changed.
- Full C++ tests: 2825 cases, 2789 passed, 36 conditional skips, zero failures/
  errors. Fresh XML, metadata and log:
  `build-dir/tests-runtime/wx-audio-accepted-results.xml`,
  `build-dir/wx-audio-accepted-desktop.json`,
  `build-dir/wx-audio-accepted-gtest.log` (unchanged unit-test executable,
  180-second run bound).
- All changed CPP files passed clang-tidy. Final four repaired test files use
  `build-tidy/main-toolbar-tidy/wx-audio-accepted-` logs, with Skia's const-reference
  cleanup in `wx-audio-final-gacui_skia_audio_window_smoke.log`; other files use
  the `wx-audio-` logs. No new modernize/performance warnings remain.
- Failed build, clipping/marker/time-assumption and exception runs are retained
  in the earlier wx-audio logs/artifacts, not reported as passing acceptance.

Final real-media artifact:
`build-gacui/artifacts/gacui-media-workflow-90040953c396460f800a4410a37a7d2f`.
The main agent reviewed its actual 1040x740 and 1600x1000 images: no Provider or
extra header, all audio bitmap items and separators are now visible, toggle
state is visible, and Link/CH occupy the right slider block rather than the
bottom toolbar. The large grid still fills rows 1-14. The early/icon and final
layout TSVs, waveform oracle data, saved ASS and UI state make the scene
repeatable and independently inspectable. Tests used private desktops and owned
input, with no active-desktop switch or global mouse/keyboard input.

This accepts the corrected audio inventory/icon/placement increment at current
120 DPI, not full wx pixel parity. Video toolbar presentation, native multi-track
picker presentation, other DPI, full wx AV pairing and the preceding IME/native
clipboard/spin-arrow/unimplemented-command limits remain open.

## Main-toolbar tooltip repair (2026-10-04)

The user reported bad help on buttons below the menu bar. All 29 main-toolbar
help controls still used the raw CustomControl/SolidLabel declaration introduced
by `070e221ca`: black text on the dark tooltip background, with a wrap node whose
width was not the tooltip's content width. The earlier editor/audio themed-label
repairs had not covered this separate toolbar declaration.

The help controls and text now use XML themed Labels. The existing C++ wrapping
adapter configures only their theme-owned text nodes, as for editor/audio help;
it does not create new controls or graphics trees. Toolbar commands, enabled
states, resources and document operations remain unchanged.

The existing workspace tooltip E2E now adds actual owned mouse-hover input for
short/long/short main-button help (New, Snap Start, Open), with a bounded
2-second hover wait and the existing bounded owned-task dispatch. After the
native popup opens, the same six layout/timer phases as the editor-tooltip scene
fit it before one final geometry/capture assertion. It verifies real popup
owner/content, themed Label, 300-DIP width, exact text-fitted height, normal
wrapping, shrink-back and unchanged document revision/selection. No new unit
tests, target or PASS marker were added. Initial missing-dispatch and premature
fit measurements are retained in `main-tooltip-e2e.log` and
`main-tooltip-hover-e2e.log`, not reported as passing acceptance.

Validation on existing RelWithDebInfo/x64:

- AegisubGac and the directly affected workspace target rebuilt successfully:
  `build-gacui/main-tooltip-build.log` and `main-tooltip-final-build.log`.
- Workspace E2E passed in 6.71 seconds:
  `build-gacui/main-tooltip-final-e2e.log`.
- Full C++ tests ran with fresh results: 2825 cases, 2789 passed,
  36 conditional skips, zero failures/errors. Artifacts:
  `build-dir/tests-runtime/main-tooltip-final-results.xml`,
  `build-dir/main-tooltip-final-desktop.json`,
  `build-dir/main-tooltip-final-gtest.log` (unchanged unit-test executable,
  180-second bound).
- Both changed CPP files passed clang-tidy; logs:
  `build-tidy/main-toolbar-tidy/main-tooltip-editor_window.log` and
  `main-tooltip-final-gacui_workspace_smoke.log`. No new modernize/performance
  warning appears in changed implementation lines.

Actual reviewed images and TSV:
`build-gacui/artifacts/gacui-workspace-f5d55b31e4a147bebf94f0fdeaa41432`.
The main agent inspected all three BMPs: normal white themed text, no one-letter
columns or clipping. Measured logical client sizes are 301x21, 301x40, 301x21:
one line, two lines, then one line again. The run used a private desktop and
owned-window input, with no desktop switch or global mouse/keyboard input.
This fixes main-toolbar help; it does not claim a new full wx AV-pair/DPI sign-off.

Next increment: obtain a usable wx video-box reference and inventory its real
controls first, then migrate the video pane declaration and toolbar to XML.
Do not retain the old host's diagnostic chrome merely because it has a handler.
Use the same real-media frame/seek/detach scenarios for visual comparison.
Subsequent priorities are native multi-track/file-dialog and keyboard/focus
parity, then broader DPI/width/empty-loading-error layout acceptance. The wx
full-AV readiness failure was still open at this checkpoint; the next section
records its diagnosis and repair without relaxing its timeout or substituting
a subtitles-only baseline.

## wx video-reference capture repair (2026-10-04)

The full-AV readiness failure is now diagnosed rather than bypassed. CDB's
owned private-desktop main-thread stack stopped in `UpdateVideoProperties` ->
`RequestSingleChoice` -> `agi::ShowSingleChoiceDialog`: the fixture has matching
320x180 PlayRes but no LayoutRes. The normal `LayoutRes not set` dialog therefore
blocks startup independently of the resolution-mismatch preference. The capture
script introduced in `feb9b3ae5` did not handle this prompt.

The harness now selects the actual `Not now` radio control and OK on its owned
private desktop. Shutdown discards the in-memory modified script via the owned
`Unsaved changes` confirmation and verifies the ASS file hash is unchanged.
The Windows task-dialog buttons are localized (this run: Chinese Yes/No/Cancel,
all native IDs zero), so fixed IDNO=7 is not a valid control selector. The helper
matches the owned dialog and visible enabled button set, with bounded native
messages, not global mouse/keyboard input or a desktop switch. Startup remains
bounded at 65 seconds and the entire supervisor at 90 seconds.

Passive BitBlt captures show wx widgets and audio, but the OpenGL video child is
gray on this desktop. They are not video-rendering evidence. GUI-test host mode
now has a private command (0x7FFE, no visible UI and absent from normal app mode)
to capture the actual normal viewport after overlays and before SwapBuffers.
It reads GL_BACK, restores read/pack state, and reports the displayed frame,
provider-current status, swap success, physical dimensions, DPI and canvas
geometry. It neither replays a source packet/FBO nor substitutes a decoded frame.
The PNG and widget BMP remain separate, explicitly identifiable artifacts.

Fresh accepted run:
`build-gacui/artifacts/wx-viewport-accepted/ui1-wx-reference-46fa91ac41604a0793d2c3453aa78a4f`.
Supervisor exited zero in 6.62 seconds; three requested native outer sizes
1280x800, 1040x740 and 1600x1000 were reached. All three viewport results are
current frame 0, swapped successfully, physical 320x180 at backing scale 1 and
120-DPI scale 1.25. Main-agent image review confirms the actual gold fixture
frame and rendered `English: opening line — café` subtitle, along with the wx
five-command video toolbar, frame input, current time, subtitle-relative times
and zoom combo. Audio/editor/grid are visible in all three widget captures.
These are a usable initial video-box reference, not full playback/seek/DPI or
GacUI parity acceptance. Do not merge the gray widget surface and PNG invisibly
or describe the BMP alone as full-AV capture.

Validation: wx Aegisub and test-aegisub built successfully with the existing
RelWithDebInfo/x64 configuration (`build-dir/wx-viewport-build.log`,
`build-dir/wx-viewport-tests-build.log`). The bounded private-desktop full C++
run passed: 2825 cases, 2789 passed, 36 conditional skips, no failures/errors
(`build-dir/wx-viewport-final-desktop.json`,
`build-dir/tests-runtime/wx-viewport-final-results.xml`). E2E capture log:
`build-gacui/wx-viewport-accepted-capture.log`. Both changed CPP files passed
clang-tidy using the existing build-tidy database and wx target entries:
`build-tidy/wx-viewport-capture-main.log` and
`build-tidy/wx-viewport-capture-video_display.log`. No new modernize/performance
warning was introduced; pre-existing and readability warnings remain. Readiness/CDB and failed startup,
shutdown and gray-canvas experiments remain in build artifacts; they are not
claimed as passing runs.

Next: migrate the video pane declarations to XML against this wx inventory,
retaining normal render/seek/play state in C++ and exposing no diagnostic chrome.
Native multi-track/file-dialog and keyboard/focus parity then broader DPI,
width and empty/loading/error acceptance follow in the agreed order.

## Video-pane XML and transport increment (2026-10-04)

The compact video pane still inherited the standalone diagnostic controls and
absolute placement from `e15066a5f6`: text transport buttons and a frame/status
label, without wx's frame/time/relative/zoom fields. The workspace pane is now
an XML-owned movable `videoContent`, mounted through `VideoPanelView`; C++ binds
session/render/seek/transport state instead of constructing its visual tree.
Standalone diagnostic preview controls remain separate and retain fit rendering.

The visible bottom inventory follows wx's `video` toolbar: Play, Play current
line, Stop, automatic seeking to selected subtitle lines, and secondary subtitle
strip toggle, with the existing bitmap resources and themed XML help. The seek
tracker sits above this row. Frame input accepts native Enter/Up/Down, stopping
playback before seeking, and resets unfinished input on focus loss. Readonly
fields report actual displayed-frame time and start/end/duration-relative time.
The 24 zoom presets (12.5%-300%) live in XML; their selection changes the actual
renderer viewport using visible oriented source geometry. DPI scaling follows
the live `Video/Scale with DPI` option rather than always multiplying by DPI.
Automatic seeking uses the shared `Video/Subtitle Sync` option, including live
selection state; when off, row selection updates relative time but does not seek.

Normal settled media shows no provider/source/status/transport diagnostic
chrome. Legitimate open progress, cancellation, warnings and errors use a
collapsing XML header row, mutually exclusive with the existing track chooser.
The media-workflow E2E still verifies corrupt-media errors are visible and failed
replacement retains the accepted source. Its exact settled-header geometry
assertion now uses the XML 3-DIP margin plus 2-DIP table gap, not the removed
C++ 8-DIP positioning rule.

At the current narrow split-pane width the bottom controls wrap, preserving wx
order; when widened they fit one row. This is a deliberate readable split-pane
adaptation, not wx pixel parity. The relative field was widened to 198 DIP after
actual half-zoom capture exposed its final character being clipped. Fixed zoom
is centered and clipped inside the current split pane rather than resizing the
whole workspace like wx's attached canvas.

Fresh existing RelWithDebInfo/x64 validation:

- AegisubGac, gacui-workspace-smoke, gacui-media-workflow-smoke,
  gacui-playback-smoke, gacui-media-commands-smoke and gacui-video-smoke rebuilt:
  `build-gacui/video-pane-tooltip-build.log`.
- All five existing E2E suites passed on the final build, supervised on private
  desktops with 90-second total bounds. Logs:
  `build-gacui/video-pane-accepted-{workspace,media-workflow,playback,media-commands,video}-e2e.log`.
- Workspace coverage adds real owned Play/disabled-toggle/hover input, frame
  Enter/Up, option toggles and active-row selection, true half-size rendered
  video/subtitles, exact restored pixels, unchanged document outside explicit
  selection operations, and narrow/wide layout captures. No new unit tests or
  extra PASS markers were added. Explicit selection legitimately changes the
  presentation revision; invariants are checked on either side of that phase,
  not by treating selection itself as a content edit.
- Full C++ suite ran afresh with the unchanged non-Gac unit executable:
  2825 cases, 2789 passed, 36 conditional skips, zero failures/errors;
  `build-dir/video-pane-final-desktop.json` and
  `build-dir/tests-runtime/video-pane-final-results.xml`, 180-second bound.
- All six changed CPP files passed clang-tidy with existing build-tidy target
  entries and fresh generated headers. Logs are under
  `build-tidy/video-pane-tidy`; final video_window log is
  `video_window-feedback-final.log`, final workspace-smoke log is
  `workspace-smoke-tooltip-final.log`. No new modernize/performance warning.

Visual artifacts:
`build-gacui/artifacts/gacui-workspace-842d1654e9ad4ce395cb069d9c7d2706`
contains initial/50%-zoom/wide pane BMPs, layout TSV and actual native-hover
`video-panel-tooltip.bmp` (white themed text, normal two-line wrapping).
`build-gacui/artifacts/gacui-media-workflow-79f6e712cee34af89ac8391dbc532a9b`
contains real AV UI-1 captures at 1280x800, 1040x740 and 1600x1000 logical client
sizes, plus editable multilingual subtitle/audio/color-pick artifacts. The main
agent reviewed the pane images and actual full-AV frames; no gray/source-frame
substitution is involved. Existing detach/dock, replacement/cancel/error,
playback and color-pick scenarios passed.

Failed compile/restore/geometry runs remain in build logs and artifacts, not
claimed as acceptance. An initial desktop-safety gate refused input while the
input desktop was inaccessible; a fresh run verified isolation and proceeded.
One native-sizing run exited after WM_CAPTURECHANGED and one size rather than
all three; its diagnostic file is retained. A bounded rerun and the final full
suite chain passed without weakening assertions, changing deadlines or deleting
scenarios.

At this checkpoint, mouse-clickable frame spinner arrows and arbitrary typed
zoom were still open; the following input increment completes them. Keyframe
selection color and the secondary subtitle strip remain unavailable, with the
latter button disabled. Visual tools remain outside maintained scope. Native
track/file dialogs and broader focus/clipboard/IME/DPI/state acceptance remain
subsequent increments; this is not complete wx pixel or interaction parity.

## Video input interaction increment (2026-10-04 to 2026-10-05)

User priority changed to interaction differences first. This increment
adds XML mouse frame-up/down buttons which keep text focus until their shared
keyboard/mouse stop-and-seek handler consumes the typed target. It also embeds
an editable text field in the existing zoom combo without removing its preset
arrow/list. Percent text is committed by Enter only, accepts an optional percent
suffix, clamps the lower bound to 12.5%, and permits values above the 300% preset
range. Invalid/zero/unsupported inputs preserve the applied scale and input text.
Viewport dimensions are independently rounded and checked against actual OpenGL
limits before integer conversion; no silent zoom cap or renderer fallback is used.

At the October 4 source checkpoint, independent XML compilation/generation and
diff/changed-line format checks passed, but workspace_layout and workspace E2E
CPP analysis could not obtain valid coverage because shared vcpkg Boost intrusive
headers were absent.
`build-gacui/video-input-build.log` records CMake regeneration failure on missing
boost_container configuration. The user confirmed another task is rebuilding the
shared dependency directory. No dependency, preset or existing build configuration
was changed and no prior executable/screenshots were used as acceptance.

The existing workspace E2E now exercises actual mouse text/arrow/preset input,
focus-loss draft discard, Enter/arrow frame bounds, optional-percent custom zoom,
invalid/zero/huge rejection, lower clamp, above-preset zoom, and exact restored
pixels/document state. Dependencies recovered on October 5 and the new scenes
ran successfully; the October 4 video-pane acceptance alone was not used as proof
of these input behaviors.

The first actual native popup scenario found that typed-editor focus consumed
Enter after the preset list opened. The adapter now hands focus to the existing
ComboBox when its popup opens; normal text clicks still edit without opening it.
A subsequent diagnostic established that Enter selected 50% correctly but popup
Hide posts WM_CLOSE asynchronously in the pinned Windows backend. The E2E now
waits at most two seconds, dispatching only the framework's actual WM_CLOSE for
that owned popup, not synthesizing close or pumping global input. Focus/index/
text/open-state evidence is in a separate TSV, preserving the supervisor's exact
PASS-marker contract. All initial failure artifacts remain available.

Fresh validation after dependency recovery, existing RelWithDebInfo/x64:

- AegisubGac and five affected smoke targets built successfully:
  `build-gacui/video-input-restored-build.log`, `video-input-focus-build.log` and
  `video-input-final-build.log`.
- Workspace and media-workflow/playback/media-commands/video E2E all passed, each
  with a 90-second private-desktop supervisor:
  `build-gacui/video-input-final-{workspace,media-workflow,playback,media-commands,video}-e2e.log`.
- gtest-run rebuilt against restored dependencies and the bounded full C++ suite
  passed: 2825 cases, 2789 passed, 36 conditional skips, zero failures/errors.
  Artifacts: `build-dir/video-input-tests-build.log`,
  `build-dir/video-input-final-desktop.json`,
  `build-dir/tests-runtime/video-input-final-results.xml` (180-second bound).
- All four changed CPP files received valid clang-tidy coverage using the existing
  database and fresh generated includes; logs in `build-tidy/video-input-restored`.
  Latest video-window log: `video_window-popup-focus.log`; latest E2E log:
  `workspace-smoke-accepted.log`. No new modernize/performance warning.

Main-agent reviewed artifacts:
`build-gacui/artifacts/gacui-workspace-17689720059740fc8200bba95e3433e4` contains
`video-input-custom-zoom.bmp`, `video-input-restored.bmp` and
`video-input-popup-focus.tsv`. Native mouse/keyboard tests verified typed20 +
mouse-up ->21, lost-focus25 -> displayed21 without seek, high/negative frame
bounds, 130%=416x234, 95 without suffix=304x171, 1% clamped to12.5%=40x23,
350%=1120x630, invalid/zero/1e300 preserving prior pixels, native preset Home/
Down/Enter ->50%, then exact original pixels at100% without document changes.
The spinner arrows and editable zoom text are visible and readable in captures.
Real-media/detach/color-pick artifacts:
`build-gacui/artifacts/gacui-media-workflow-843a2a02149740dfac2aa076086fe66f`.
No desktop switch or global mouse/keyboard input was used.

Remaining interaction priorities are native track/file dialogs and focus/
clipboard/IME parity beyond these fields. Secondary-subtitle behavior and
keyframe time-field selection color are not implemented; full DPI/source-size
limit transitions are not signed off by this fixture-based increment.

## Owned modal media choices and native open-dialog E2E (2026-10-05)

Inline track selectors introduced by `476a425ea4` (video) and `a2284cf34c`
(audio) presented neither the request title/message nor wx's owned-modal choice
interaction. AudioWindow and VideoWindow now use a shared SingleChoiceDialog.
Its window/message/radio-list/scroll-list/OK/Cancel tree is declared in
`resources/single_choice.xml`, with a dedicated Lite resource registration
object forwarded through the host target. C++ only populates choices, selection,
measured row sizing and behavior. It is a GacUI-styled native owned window,
not a Windows built-in task dialog or a reused wx control.

The shared wx-free PlanLayout policy selects Radio view for up to eight options
and a resizable Text list for larger requests, with 8-12 target visible rows.
Default selection is clamped; OK requires a valid index; Enter/OK accept, Escape
and native window close cancel, and the long list supports double-click accept.
The old inline dropdown and Use track remain hidden legacy accessors and are not
shown during selection. Empty choices reply with cancellation immediately.

The provider worker still waits on its existing cancellable reply, not a UI
thread blocking loop. Modal completion restores owner state and previous control
focus before replying asynchronously. CancelOpen/replacement/docking changes/
shutdown destroy the owned dialog, invalidate queued work and cancel the old
reply once. The owner must outlive its dialog, as in the existing picker hosts.
Checked-radio synchronization is deferred until provider notifications return;
synchronous writes were caught by the real pointer test as observable-data
reentry. Layout minimum propagation and actual title/row/inset measurements
replace the initial too-short height estimate. This increment accepts readable
ordinary choices, not full wx pixel parity or every exceptionally long label/DPI.

Fresh existing RelWithDebInfo/x64 validation:

- AegisubGac and runtime/workspace/media-workflow/playback/media-commands/
  video-session/audio smoke targets rebuilt successfully:
  `build-gacui/native-choice-focus-final-build.log`; final native capture target:
  `build-gacui/native-file-print-build.log`.
- All seven existing E2E suites passed with private desktops and 90-second total
  bounds. Logs `build-gacui/native-choice-final-{workspace,media-workflow,playback,
  media-commands,video-session,audio}-e2e.log` and
  `build-gacui/native-file-print-e2e.log` (runtime).
- Full C++ suite passed afresh: 2825 cases, 2789 passed, 36 conditional skips,
  zero failures/errors. Artifacts `build-dir/native-choice-accepted-desktop.json`
  and `build-dir/tests-runtime/native-choice-accepted-results.xml`, 180-second
  bound; gtest-run build log `build-dir/native-choice-tests-build.log`.
- All five changed CPP files received valid clang-tidy coverage, including the
  entire new CPP; logs under `build-tidy/native-choice-tidy`. Final logs include
  `single_choice_dialog-owner-focus.log`, `workspace-smoke-accepted.log` and
  `runtime-smoke-print-final.log`. No new modernize/performance warning.

Workspace E2E adds controlled three- and fifteen-option multilingual requests
before real YUV-provider decoding. It verifies actual owned native HWND/modal
owner disablement, default clipping, native radio click and keyboard acceptance,
list double-click, Escape, CancelOpen, exact original source-viewport pixels,
source-generation/frame/counter retention and previous editor focus. Cancel
feedback legitimately changes canvas allocation; its source viewport is compared
rather than pretending the full canvas dimensions cannot change. Successful
reopen must restore the original full canvas too. This verifies the dialog and
video asynchronous request/reply boundary, not actual multi-stream-container
track metadata/decoding for every backend. Existing audio backend cancellation
and late-reply scenarios passed; an accepted real multitrack audio UI run remains
further coverage rather than a claimed result.

Main-agent reviewed radio/list/cancel/layout artifacts:
`build-gacui/artifacts/gacui-workspace-b532ee6dd90b4bcba1145e721bce694e`.
The native file-dialog acceptance/cancellation scene calls the real active
CreateFileDialogService, proves the actual default directory and initial name,
selects the relative `selected.ass`, checks its exact returned path, then cancels
in a different subdirectory. Owner disablement/focus restoration, CWD preservation
and acceptance-only Path/Last option updates are asserted.

Windows brokered that dialog onto another thread in the same verified private
desktop; caller-thread-only enumeration was invalid. Its visible broker window
did not answer classic CDM_GETFOLDERPATH, so exact directory evidence comes from
its read-only native address controls, not injected navigation. The isolated
USERPROFILE needs its own Desktop folder; the initial OS popup reported that
missing fixture, not a product media failure. Tests create only that verified
artifact-local directory, never modify the real profile/registry or dismiss an
unknown prompt to pass. Actual broker/helper/owner desktop equality is checked
before native control messages.

Final file-dialog artifacts:
`build-gacui/artifacts/gacui-runtime-fb0cd9b62b7c4955ad32fd1f67e62770` contains
accept/cancel BMPs and directory/filename/owner/focus/CWD/option evidence TSVs.
Main-agent review confirms complete native controls and actual selected/cancel
filenames. Captures use owned/private client-only PrintWindow with full content;
raw GDI experiments that mixed in unrelated compositor underlay are not accepted.
Failure artifacts and bounded CDB attempt are retained. The CDB symbol request
only yielded a partial main-thread DialogBox stack before timing out; it is not
claimed as an all-thread diagnosis, and all owned debugger processes were removed.

No user desktop switch, global mouse/keyboard input or clipboard input was used.
Remaining interaction priorities: actual multi-track container selection across
backends, save/multi-open/directory dialogs, then broader keyboard/focus/clipboard/
IME coverage. Secondary-subtitle and keyframe highlighting limits remain open.


## Real multi-track acceptance and cancellation

The workflow scene now uses a real synthetic Matroska container with global
stream order video/audio/video/audio, not controlled choice requests. The two
video streams and two audio streams follow the existing primary/replacement
lossless contracts. `tests/fixtures/media-workflow/generate.py --multitrack-only`
remuxes the existing fixtures and independently checks all 100 frames, every
BGRA byte, all timestamps and all 192000 signed PCM samples against the formulas.
Fresh generator evidence: `build-gacui/multitrack-fixture-validation.log` and
`build-dir/artifacts/gacui-media-workflow/fixtures/validation.json`.

Real E2E exercises FFmpegSource and LsmasNative for both media types: native
Down/Enter selects the second track, then reopening the same container accepts
the first/default track to exercise cache reuse. It checks actual provider
identity without fallback, decoded frame-zero background pixels and three
64-sample PCM blocks spanning a two-second audition. Escape and broken-container
replacement retain both source generations and the accepted media output.
Owned-modal disablement/restoration, previous editor focus and unchanged document
state are checked. Choice ordinals 0/1 map to video streams 0/2 and audio 1/3.

The first real run exposed an audio cancellation bug: `97748d82e2` introduced
wide exception catches in the provider fallback loop. A provider's
UserCancelException was recorded as an unknown failure, so cancelling a track
choice tried the next backend and requested another choice rather than ending
the open. The later catalog refactor `8ee05dc14d` retained this behavior. The
audio factory now preserves its current selection report and rethrows user
cancellation before ordinary failure catches. The existing session boundary
then reports Cancelled without replacing the accepted source or showing an error.
This fixes both FFmpegSource and LsmasNative cancellation; no new UI controls
or C++ layout were added.

Fresh RelWithDebInfo/x64 verification:

- AegisubGac, gacui-media-workflow-smoke, gacui-audio-smoke and gtest-run rebuilt
  with the restored shared dependencies, without changing their configurations.
  Logs: `build-gacui/multitrack-cancel-{build,host-build}.log`,
  `build-gacui/multitrack-final-build.log` and
  `build-dir/multitrack-cancel-tests-build.log`.
- Media-workflow and audio E2E passed on private desktops with 90-second process
  bounds. Final workflow evidence and visual review are recorded below.
- Full C++ suite passed afresh on a private desktop: 2825 cases, 2789 passed,
  36 conditional skips, zero failures/errors, with a 180-second bound. Artifacts:
  `build-dir/multitrack-cancel-desktop.json` and
  `build-dir/tests-runtime/multitrack-cancel-results.xml`.
- Changed CPP received valid clang-tidy coverage. The factory's missing generated
  PCH was bypassed only for analysis with `/Y-`, retaining its compile database
  flags and forced header; no build configuration was changed. Final logs under
  `build-tidy/multitrack-cancel-tidy`; no new modernize/performance warning in
  modified code. Existing unrelated warnings were not suppressed or repaired.

Remaining interaction priorities: native Save As acceptance, extension and
overwrite/cancellation behavior, then multiple-open/directory capability coverage
and broader keyboard/focus/clipboard/IME validation. The current GacUI shell
has a direct Save As caller; multiple-open and directory selection currently
belong to adapter capabilities, not exposed shell commands.

Final media-workflow artifacts:
`build-gacui/artifacts/gacui-media-workflow-2dee476bbacd4bf7bb6942d8b08e6ca0`.
The main agent reviewed all eight `real-track-<provider>-<media>-<row>.bmp`
choice captures and all four `real-track-decoded-<provider>-<row>.bmp` workspace
captures. Both backend outputs show primary blue versus replacement yellow
frame-zero content with the expected white subtitle overlay. All radio labels,
checked rows and OK/Cancel controls are readable. The LsmasNative video scene
retains the audio pane's preceding intentional broken-replacement feedback;
that is not a failed video acceptance or a claimed clean initial-workspace view.
Choice/stream mapping and generation retention are in `real-track-selection.tsv`
and actual backend labels in `real-track-labels.tsv`. Final supervisor records
passed, isolated desktop, no global input, and approximately five seconds within
the 90-second total bound; log `build-gacui/multitrack-final-e2e.log`.
Related audio log: `build-gacui/multitrack-cancel-audio-e2e.log`, artifacts
`build-gacui/artifacts/gacui-audio-ac4a26484704437fa58494de1c76759b`.

The earlier dependency failure and two failed diagnostic runs remain under their
original artifacts/logs; they are not counted as passed validation. No user
desktop switch, global keyboard/mouse input or clipboard input was used.


## Fixed-position edit-box time input and shared Exact review

The start/end/duration boxes overwrite timestamp digits rather than append
ordinary text during native input. This follows the reported input problem;
it does not redesign the row or change staged Enter submission. Existing XML
textboxes remain the views. C++ adds control-local character behavior and
keydown-only plain Backspace/Delete handling, not another visual tree.

ASS and Exact timestamp input skips `:`/`.` before overwriting a digit. Separator
keys (`:`, `;`, `.`, `,`) traverse punctuation without inserting. Typing at the
end cannot grow the timestamp; other printable characters cannot corrupt a
valid mask. Plain Backspace moves the caret only and Delete leaves digits intact.
Selection starts overwriting from its earlier endpoint, so Ctrl+A followed by a
full timestamp remains usable. Arrows, Home/End, Tab, Enter and global Always
hotkey priority remain intact. Frame mode stays ordinary frame-number input.
The shared `Subtitle/Time Edit/Insert Mode` option follows wx: true selects
overwrite, false keeps freeform input. Malformed existing freeform drafts remain
recoverable rather than silently reverting.

Native unchanged ASS digits preserve hidden milliseconds: entering the existing
`0:00:00.13` digits keeps an underlying 125ms start with no new history entry.
Edited components normalize with bounded 64-bit arithmetic and cannot wrap a
32-bit timestamp. Clipboard paste/cut parity, IME and modified deletion chords
are not claimed. The ordinary-input gap originated with start/end textboxes in
`8ff627bcf`; `3ddf68c6d` made Duration editable through the same ordinary path.

### Shared precision changes remain withdrawn

The user withdrew both the shared Exact-duration repair and raw grid projection
change. Neither is part of the native-input increment. The independent review
and reproducible wx counterexample are retained in the exp checkout's ignored
`obj/exact-duration-shared-layer-review-2026-10-05.md`; that separate evaluation
must not be reopened implicitly as part of GacUI UI work.

The native scene tests nonzero millisecond input for Exact start (125ms),
unchanged ASS displayed digits retaining that raw value, and all three fractional
duration digits (251ms) before Enter. It then undoes the start and submits a
250ms duration from zero: this verifies the input/command path without depending
on the withdrawn arbitrary raw-start + raw-duration repair. Fractional Exact
arithmetic with non-centisecond operands, wx model/control synchronization and
Exact grid precision are expressly outside this input scope, not
redefined as correct legacy arithmetic or hidden by permissive assertions.

The original 125+250=375 arithmetic scene is no longer an acceptance claim for
this increment. Its issue and candidate evidence remain in the separate review.
All existing ASS timing/history/save and Frame tests retain their contracts;
no shared helper, grid projection, unit test or wx source is modified here.

### Independent-input verification

All affected targets rebuilt in the existing RelWithDebInfo/x64 configuration:
AegisubGac, media-workflow/editor/timing/hotkey smoke. Build log:
`build-gacui/time-input-independent-build.log`.

Fresh native media-workflow E2E passed after input-desktop readability returned.
The earlier access-denied attempt stopped before sending input and remains at
`build-gacui/artifacts/gacui-media-workflow-b917b9233d7a42b5893c17ceb8bc1cd4`;
no isolation guard or timeout was weakened to pass. Final accepted artifacts:
`build-gacui/artifacts/gacui-media-workflow-ce603f764c2b43fbbf2ec19bbf807c7a`,
log `build-gacui/time-input-independent-resumed-e2e.log`.

The main agent inspected four actual composition captures: `time-edit-ass.bmp`,
`time-edit-exact-start.bmp`, `time-edit-exact-duration-input.bmp` and
`time-edit-exact.bmp`. Text fits, ASS uses two fractional positions, Exact keeps
three positions and the unsubmitted duration shows251ms without changing the
400ms document end. The separate250ms submission starts at0ms and updates the
end to250ms. `time-edit-input.tsv` records actual text/caret/document outcomes,
including unchanged ASS digits preserving125ms and Frame1 resolving to the
subtitle START midpoint20ms. These artifacts prove input behavior, not the
withdrawn arbitrary Exact arithmetic or Exact grid precision.

Editor, Timing and Hotkey E2E passed afresh too:
`build-gacui/gac-resumed-independent-{editor,timing,hotkey}-e2e.log`.
All GUI suites used private desktops with90-second total bounds. Full C++ runner
passed afresh:2825 cases,2789 passed,36 conditional skips, zero failures/errors;
`build-dir/time-input-independent-desktop.json` and
`build-dir/tests-runtime/time-input-independent-results.xml` retain the
180-second bound and isolation result. No new unit tests were added.

Changed CPP received valid clang-tidy coverage, with no new modernize/performance
warning in modified code. Smoke log:
`build-tidy/time-input-independent/media-workflow.log` and
`build-tidy/time-input-independent/editor-window-final.log`. Supervisor syntax
and diff checks passed.
No global keyboard/mouse or clipboard input, desktop switch, shared Exact helper,
grid projection, wx source or unit-test modification is part of this increment.


## Active native Save dialog verification

The runtime scene now calls the real CreateFileDialogService Save adapter, not
an injected file reply. It opens the actual owned Windows Save dialog with a
new suggested ASS filename and an isolated default directory, enters an
extensionless basename through its verified filename control, then requires
an exact canonical returned `saved-subtitles.ass` path. No target file remains
created by the chooser service; document writing remains the consumer's job.
A second scene cancels in a different subdirectory and must return empty without
changing Path/Last/Subtitles. Both scenes verify owner disablement/restoration,
native owner focus, CWD preservation and accepted-only directory option updates.

The first Save run exposed an Open-only harness assumption, not a demonstrated
product directory bug. Open uses the cmb13 filename subtree, but the actual
Save dialog has Edit1001 below ComboBox0/FloatNotifySink0/DirectUIHWND/
DUIViewWndClassName. The old discovery rejected Save before probing any folder.
Its retained diagnostic PrintWindow image already showed the correct directory:
`build-gacui/artifacts/gacui-runtime-cbcf1cd123b14441b079002bdc90e74c`.
The test-only correction recognizes that observed Save ancestry while retaining
Open discovery, current-process/native-root/direct-owner checks, actual private
desktop verification, suggested-filename readback and exact directory proof.
Failure messages now separate discovery from directory-proof failure. No
navigation injection, increased timeout, weaker assertion or product change
was needed. These ordinary test corrections are part of this atomic scene.

Fresh RelWithDebInfo/x64 runtime target build:
`build-gacui/native-save-observed-build.log`. Runtime E2E passed on a private
desktop in about2.9seconds within its90-second total bound:
`build-gacui/native-save-observed-e2e.log`. Final artifacts:
`build-gacui/artifacts/gacui-runtime-095c5173078744de91c840c2e30fe20b`.
The main agent reviewed `native-save-dialog-accept.bmp` and
`native-save-dialog-cancel.bmp`: actual filename/type/directory controls are
complete and readable, with the extensionless accepted basename and the separate
cancel suggestion visible. Canonical folder and control-desktop evidence is in
the `native-save-dialog-*-automation.tsv` reports; extension/no-output-file and
option/CWD/owner/focus outcomes are in `native-save-dialog-checks.tsv`.
Existing native Open acceptance/cancellation and runtime lifetime scenes passed
too. Full C++ results from the adjacent input verification remain unchanged;
this scene changes only tests, not the runtime adapter or shared production code.

Changed runtime CPP passed fresh clang-tidy with exit0:
`build-tidy/time-input-independent/native-save-observed.log`, with no new local
modernize/performance warning. Supervisor syntax and diff checks passed. No
new unit tests, global keyboard/mouse/clipboard input or desktop switch were used.
This accepts new-path Save and cancellation/default-extension behavior, not
native overwrite confirmation, multiple-open, directory-picker or every dialog
layout. Overwrite confirmation is the next reachable Save As verification scope.

## Native Save As overwrite workflow and predefined-component policy

Prefer the framework's predefined components or their native DialogService
capabilities when they satisfy the wx contract. GuiMessageDialog,
GuiOpenFileDialog and GuiSaveFileDialog delegate to native services rather than
providing separate themed XML dialogs. The current file adapter already uses
that same service. Its overwrite flag reaches the Windows overwrite prompt,
matching wxFD_OVERWRITE_PROMPT; no custom confirmation UI is needed here.
Font and color components remain candidates for evaluation against actual
consumers, including preview, ASS color input and alpha requirements. This
increment does not conclude that either can replace every existing picker.
Other components follow the same contract-first evaluation rule.

The runtime E2E now exercises the real EditorWindow::Save(true), real file
service and real ASS writer. Its source has two rows, one edited with Unicode
and an ASS line break; its existing destination starts with sentinel bytes.
Rejecting overwrite must resume the still-modal Save chooser. Cancelling then
preserves source and target bytes, document path, dirty state, revision,
selection and undo/redo history. Confirming overwrite publishes the new path
and clean history checkpoint. Reloading the written ASS proves the changed
first row and unchanged second row; undo/redo crosses the saved checkpoint
without changing the original source file. Both commands restore the owner,
focus and CWD. The editor request has no option_name, so it must not mutate
Path/Last/Subtitles; the adjacent service scene independently covers
accepted-only option updates.

The actual native confirmation exposes ID0 button HWNDs, not standard IDYES
and IDNO controls. Read-only observation established UIA CommandButton_6 and
CommandButton_7. The final automation requires unique enabled-visible semantic
buttons and the actual destination basename in the prompt body, together with
process, direct ownership, private desktop and observed native ancestry checks.
Modal actions are posted to verified controls. UIA requests have 500ms bounds,
a 128-node tree bound and the existing ten-second total helper deadline.
PrintWindow captures reject all-black content; no input-desktop or stale-image
fallback is used. Earlier incomplete observation runs are diagnostic only,
not accepted behavior results.

Fresh RelWithDebInfo/x64 gacui-runtime-smoke build and private-desktop runtime
E2E passed. The supervisor retains its 90-second total timeout and reports no
global input. Accepted artifacts:
`build-gacui/artifacts/gacui-runtime-aa5a851c8e9740d89529c3094796936a`.
The main agent reviewed all seven overwrite captures: the two actual chooser
images, both confirmation prompts, the resumed chooser and both editor states.
The native prompt identifies overwrite-existing.ass and offers Yes/No, with No
initially focused. The resumed chooser retains that filename and ASS type.
The editor images show the dirty original source after Cancel and the clean
new destination after confirmation, with the Unicode edit and text selection
preserved. Native ownership/folder/UIA observations and model/file outcomes are
in native-editor-save-overwrite-*-automation.tsv and
native-editor-save-overwrite-checks.tsv. Build/E2E logs:
`build-gacui/native-save-overwrite-ready-build.log` and
`build-gacui/native-save-overwrite-ready-e2e.log`.

This is test-only coverage of existing product behavior, not a product bug
repair or a new dialog implementation. No new unit tests, wx/shared arithmetic
changes or general layout acceptance are included. Full C++ results recorded
in the independent time-input verification are not presented as a new run.
Next scopes remain time-field clipboard/modified keys, then multiple-open and
directory picking, followed by further layout alignment.

A subsequent run after the PID signedness correction exposed a capture-readiness
race: UIA content was ready while PrintWindow still returned black pixels for
the second native prompt. Failed artifacts are retained at
`build-gacui/artifacts/gacui-runtime-5875156121ef4eaab76f03ca92bc33bd`.
The harness now waits only for actual non-black prompt pixels within the same
ten-second helper deadline; all other capture errors still fail immediately.
No whole-scene retry, timeout extension, assertion relaxation or fallback image
is used. This is a readiness correction to the newly introduced test, not a
product change or an accepted black capture.

The final ready-capture revision was rebuilt and passed the fresh runtime suite
in about4.4seconds. Its confirm trace records an actual pending-all-black capture
followed by a rendered capture and the semantic Yes action, so the readiness
path itself was exercised. All seven final captures above were reviewed again.
Fresh clang-tidy exited0 with no modernize/performance warning in the changed
runtime CPP: `build-tidy/time-input-independent/native-save-overwrite-ready.log`.
Existing dependency and readability warnings remain non-blocking; supervisor
syntax and diff checks passed.

## Time-field clipboard and modified-key alignment

The wx TimeEdit clipboard contract differs from ordinary text editing. The
start/end controls introduced in 8ff627bcf and editable duration introduced in
3ddf68c6d used generic single-line boxes. The digit-overwrite increment
220dfa48b intercepted character input, not Ctrl clipboard keys, and left those
keys subject to the Always hotkey map. This kept selection-only copy, destructive
cut and string insertion instead of the wx whole-time operations.

Focused timing fields now handle Ctrl+C/X as whole-field copy without deletion,
including Frame mode. Non-Frame Ctrl+V and Shift+Insert accept only the current
canonical ASS/Exact form, replace the whole field and select it. Empty, non-time,
non-canonical and unavailable clipboard text does not alter the field. This
contract remains active when freeform insertion is enabled. Frame paste still
uses ordinary framework insertion. Timing clipboard operations precede Always
bindings; body text, AltGr/OS chords and other Always bindings retain their own
routes. Shift+Backspace/Delete retain the overwrite mask just like the
unmodified deletion keys. The Enter transaction is unchanged: start/end edits
are timing drafts, while duration is a relative command input committed on
Enter, not a start/end draft. XML layout is unchanged; these are input/runtime
rules rather than new visual controls. Shared Exact arithmetic is untouched.

### Transport isolation and acceptance limits

Media-workflow and hotkey smoke install the framework's existing
FakeClipboardService as a mandatory substitution before any window is created,
then require exact service identity. It lasts through window/model destruction.
Real owned windows, key routing, controls and document/history code still run;
clipboard content transport is process-local, not Windows clipboard interop.
No snapshot/restore of the user's clipboard is used.

The initial hotkey regression run exposed an isolation gap in the older test:
it called the shortcut manager directly before its preview sentinel. Once time
copy became an application operation, that direct call could write a displayed
time into the user's WinSta0 clipboard despite the private desktop. This was
reported to the user and the test was corrected to mandatory process-local
transport before further runs. The initial failed run at
`build-gacui/artifacts/gacui-hotkey-6fb1baab2a8144d78275ec73943bb1e4` is not
claimed to be clipboard-isolated. Final acceptance below uses the substitution.

Windows key names cannot currently be parsed by the vendor's KeyPress API
because its Windows name table lacks LWIN/RWIN. The OS-modified deletion scene
therefore uses the existing public IoCommandState.pressingKeys for a scoped
held LWIN and the unchanged owned IO command/listener path. The actual focused
receiver must observe osSuper on both key phases. This does not modify vendor
code, OS keyboard state or global input and does not claim physical Windows-key
or global-hotkey interoperability. Ctrl and AltGr use the normal command parser.

The new E2E preserves all prior digit-input assertions and adds partial-selection
whole copy/non-destructive cut for all three ASS/Exact fields; canonical paste,
selection, Enter, undo/redo; invalid/empty paste; explicit Always-delete
conflicts; modified deletion; freeform insertion; Frame insertion and cut; and a
body selected-text copy/paste control. Exact commits use centisecond-aligned
100/300/700ms operands, not the deferred arbitrary-raw arithmetic repair. A first
new-scene failure incorrectly expected duration to be a start/end draft; the
source-confirmed duration command contract now has an exact false-draft assertion,
without changing the product or other behavior assertions. A later unsupported
Win+ parser input was replaced with the scoped framework modifier adapter above,
not removed or treated as a passed OS interoperability scene.

### Fresh verification

Existing RelWithDebInfo/x64 builds passed for AegisubGac, media-workflow, editor,
timing and hotkey targets. Logs:
`build-gacui/time-clipboard-product-build.log` and
`build-gacui/time-clipboard-owned-final-build.log`.
All four GUI suites passed on private desktops with90-second total bounds:
`build-gacui/time-clipboard-owned-{media-workflow,hotkey,editor,timing}-e2e.log`.
Final media artifacts:
`build-gacui/artifacts/gacui-media-workflow-20d1b9837e2b445b93b95ff67bdf58a5`;
hotkey artifacts:
`build-gacui/artifacts/gacui-hotkey-78bc68e6adbc4a86b7ea7e3c4014f10b`.
The main agent reviewed all four actual composition captures:
time-clipboard-ass-draft.bmp, time-clipboard-exact-draft.bmp,
time-clipboard-body-control.bmp and time-clipboard-restored.bmp.
Whole-time selections fit their fields, ASS and Exact precision is retained,
the grid stays unchanged before Enter, the body control replaces only its first
selected character, and Undo restores the original clean document.
time-clipboard-input.tsv records actual text, selection, timing, history and
framework OS-modifier receiver observations. Media elapsed about4.8seconds.

The test-aegisub target rebuilt and the full C++ suite passed afresh on a private
desktop under180seconds:2825 cases,2789 passed,36 conditional skips,0 failures
or errors. Artifacts: `build-dir/time-clipboard-final-desktop.json` and
`build-dir/tests-runtime/time-clipboard-final-results.xml`; reproduction runner:
`build-dir/run-time-clipboard-final-gtest.ps1`. No unit tests were added.
Changed CPP analysis used the separate build-tidy database and current generated
XML include paths. Valid clang-tidy logs in build-tidy/time-input-independent:
time-clipboard-editor.log, time-clipboard-hotkey-final.log and
 time-clipboard-media-owned-final.log; exit0, no new local modernize/performance
warnings. Modified lines were formatted; supervisor syntax and diff checks pass.

Next planned scope is native multiple-file open and directory picking. Font/color
component assessment and replacement decisions require user consultation before
proceeding; this increment does not evaluate or replace those components.

## Active native multiple-file Open verification

The runtime scene now calls the existing real RequestOpenFiles adapter with
multiple selection enabled, must_exist=true and an ASS wildcard. It enters three
quoted filenames through the observed native Open filename control, including
spaces, Chinese and Greek characters, then requires exactly the complete
canonical path set. The comparison does not impose a native ordering contract:
wx likewise forwards GetPaths without a repository-defined sort order. A second
request cancels in a different directory. Both scenes check the actual default
directory, suggested filename, displayed filter, owner disablement/restoration,
focus and CWD. Path/Last/Subtitles updates only on acceptance and every input
fixture retains its original bytes. No file-service response is injected.

This reuses the existing predefined/native DialogService capability; no custom
chooser, product adapter change or XML control is introduced. It adds coverage
for a previously unverified active service method, not an application bug fix.
It does not accept missing-file rejection, arbitrary result-buffer sizes,
multiple-document consumer behavior or exact shell-toolbar visual parity.

Fresh RelWithDebInfo/x64 gacui-runtime-smoke build and private-desktop runtime
E2E passed; logs: `build-gacui/native-multi-open-final-build.log` and
`build-gacui/native-multi-open-final-e2e.log`. Final artifacts:
`build-gacui/artifacts/gacui-runtime-91cfd33950a54fee92aea8f404b9b025`.
The supervisor reports about4.8seconds, a90-second total bound, private desktop
and no global input. The main agent reviewed both actual chooser captures:
`native-multi-open-accept-chooser.bmp` shows all three quoted Unicode names and
the ASS filter; `native-multi-open-cancel-chooser.bmp` shows the separate cancel
fixture and its selected suggested filename. Directory/control evidence is in
native-multi-open-*-automation.tsv, and count/path/state/file evidence is in
native-multi-open-checks.tsv. Existing Open/Save/overwrite and runtime lifetime
scenes passed too.

Changed CPP passed valid clang-tidy with exit0 and no new local modernize or
performance warning: `build-tidy/time-input-independent/native-multi-open-final.log`.
Modified lines were formatted; supervisor syntax and diff checks passed.
No unit tests were added. The full C++ results from the preceding time-input
increment are unchanged, not presented as a new run for this test-only addition.
Directory selection remains the next separate scope; font/color evaluation is
deferred pending consultation with the user.

## Active native directory-picker verification

The current GacUI import exposes file dialogs but no discovered folder-picker
component or native folder service method. RequestSelectDirectory already uses
Windows SHBrowseForFolderW with an owner, filesystem-only selection and an edit
box; no new custom visual controls are needed to verify that boundary. The host
initializes COM as MTA, so the current adapter deliberately uses the classic
picker rather than requiring an STA host for the newer dialog style. The wx
service passes title, default directory and parent to wxDirSelector. Both
request interfaces omit a directory preference option name.

A private-desktop observation first established the actual classic picker
structure: requested title in Static14146, leaf in Edit14148, SysTreeView32 at
14145, and direct Button1/2. Its two WM_CLOSE probes were explicitly pending,
not acceptance/cancellation evidence:
`build-gacui/artifacts/gacui-runtime-752663f1362d42ac9e366d36cca70e80`.
The final scene removes the pending observation logic and uses verified native
OK/Cancel controls. It does not depend on localized button captions.

Three real RequestSelectDirectory commands now prove default-path acceptance,
selection of an actual unique child tree item followed by acceptance, and Cancel
from a different default directory. The helper checks observed control shape,
process/direct-owner/private desktop and exact requested static title. Selected
leaf, edit leaf and native parent chain must agree up to the unique artifact
root. Child selection uses documented tree messages on the real item; it does
not inject BFFM selection or text into the edit box. Accepted paths must match
complete canonical fixture paths; Cancel must return empty. Owner enablement
and focus, CWD, optionless request state, fixture directory entries and sentinel
bytes are preserved. Tree ancestry/child traversal and native messages remain
bounded by the same ten-second helper deadline.

Fresh RelWithDebInfo/x64 runtime target build and complete runtime E2E passed:
`build-gacui/native-directory-final-build.log` and
`build-gacui/native-directory-final-e2e.log`. Final artifacts:
`build-gacui/artifacts/gacui-runtime-fd04293b362a4a4db2323fc728f21bb1`.
Supervisor: about11.4seconds,90-second total timeout, private desktop, no global
input. The main agent reviewed four actual captures (default initial, child
initial/selected and Cancel initial). Unicode leaves and hierarchy are readable,
the child choice changes the displayed leaf, and native OK/Cancel controls are
present. Corresponding TSVs retain actual native ancestry and returned relative
canonical paths. Existing Open/Save/overwrite/multiple-open/lifetime scenes
passed unchanged. This verifies the classic picker selection contract, not full
visual parity with wx's newer directory UI, new-folder creation, directory-edit
validation or attachment/font-collection consumer workflows.

Changed CPP passed valid clang-tidy with exit0 and no new local modernize or
performance warnings: `build-tidy/time-input-independent/native-directory-final.log`.
Modified lines were formatted and supervisor syntax/diff checks passed. No
product, XML, shared arithmetic or unit-test change is included. Earlier full
C++ results remain the preceding production-change verification, not a new
run for this test-only addition. Further wx layout alignment is the next scope;
font/color component evaluation remains deferred until user consultation.

## XML-owned workspace status fields (2026-10-05)

The main workspace no longer keeps a permanent Rows/Active/Selected/Saved
inspection summary. Its XML owns the four labels, spacing and allocation:
remaining width4:3:3 and a140-DIP final allocation, with a22-DIP status row.
The controller supplies message/command/selection values rather than constructing
and reparenting a two-column status table. The theme retains its standard label
appearance; ellipsis uses the existing text-element adapter because GuiLabel
reflection has no direct Ellipse property. Standalone editor probes keep their
legacy two-field diagnostic layout; this is a main-workspace increment.

The first field is deliberately empty. wx's RefreshSelectionAnchor represents
a separately pinned line identity, controlled by grid/selection/anchor, whereas
Gac's AnchorRow is the Shift-range selection origin. They are not equivalent.
No pinned-anchor state or command is introduced here, and a loaded/shift-selected
row must not be presented as that feature. The fourth field displays only a
multi-selection count, and stays empty for zero or one selected line.

Transient activity uses the existing production UI timer host. A new activity
starts/restarts a ten-second one-shot timer; refresh does not extend it. Expiry
clears only transient activity, and existing timer-generation/activation lifetime
protection rejects obsolete or destroyed-controller callbacks. Loading,
incomplete Unicode, pending video picks and staged timing remain higher-priority
persistent hints. Waiting pick instructions derive from the live pick target,
not from a transient message that might expire or be cleared by editing.
Workspace smoke hosts now explicitly install the same native timer host as the
application instead of depending on an absent optional host.

The third field retains the short caption of a command that actually passed its
enabled/blocked/repeat guards, recorded before execution. It covers the registered
Editor/media/menu dispatchers and existing color gestures, not ordinary typing,
automatic stop/seek or every direct audio/video toolbar callback. Editor-menu
forwarding does not double-record. Existing XML/button captions supply names;
icon-only operations use the small required short-name mapping. Dynamic wx
Undo/Redo descriptions, pinned-anchor commands, default native status tooltip
behavior and complete media-toolbar command reporting remain outside acceptance.
No font/color component evaluation or replacement was performed.

### Independently committed prerequisite smoke corrections

Two old test assumptions exposed by the broader regression run are fixed
separately, before this status increment:

- `1c0daee4b` fixes media text-routing checks after644a81a02. A time Ctrl-C is
  consumed by its specialized handler, while ordinary text input stays native.
  All original cases remain. A partial-selection native copy must replace a
  sentinel with the complete time without changing rows or RowClipboard.
  Mandatory process-local framework transport is installed before any window.
  The preceding failed direct-dispatch run at
  `build-gacui/artifacts/gacui-media-commands-81db7da379014f77bfe5b297a61dbaea`
  could access the user's system clipboard and was reported; it is not an
  isolated acceptance claim. No clipboard snapshot/restore was attempted.
- `eee041d3b` fixes document menu checks after070e221ca. The old main-client
  comparison classified unopened popup-local coordinates as clipping, and its
  ten-item schema predated the sixteen-item XML Tools hierarchy. The test retains
  the820x840 outer request and every control/action. It opens the real Tools
  popup, checks containment/overlap in each actual native host, validates the
  complete current menu hierarchy and closes without changing model/history/
  caret/focus. Native-host visibility is included in minimum-layout.tsv.

Both corrections were built and run against the pre-status product source,
then the exact status source checkpoint was restored and rebuilt. Prerequisite
artifacts: `build-gacui/artifacts/gacui-media-commands-5c67cbb303e949e4946d0ed3cbdf9903`
and `build-gacui/artifacts/gacui-document-ops-66cd2608006442d4862e5b8149e7c835`.
No failure was hidden by removing actions, relaxing geometry, increasing the
window request or weakening input isolation.

### Fresh integrated verification and visual review

The wx executable was rebuilt from the current withdrawn-Exact source before
paired reference capture (`build-dir/layout-current-wx-build.log`). The first
capture used an older executable and is preliminary, not the current reference.
Current passive wx artifacts:
`build-gacui/artifacts/layout-current-wx/ui1-wx-reference-9ae84232f54440a89c6dc4a4f16d9a1a`.
The main agent reviewed the current client image and real pre-swap viewport PNG;
PrintWindow itself does not show the GL viewport. wx outer-size requests and Gac
logical-size requests retain their different recorded semantics; this is not a
same-DPI pixel-diff acceptance of the entire workspace.

Fresh RelWithDebInfo/x64 build passed for AegisubGac and all thirteen affected
GUI targets: media-workflow, workspace, editor, hotkey, clipboard, paste-over,
audio, timing, media-seek, waveform, media-commands, document-ops and playback.
Log: `build-gacui/status-integrated-final-build.log`.
All thirteen suites passed afresh on private desktops under unchanged90-second
individual bounds; `build-gacui/status-integrated-suite-results.json` and
`build-gacui/status-integrated-*-e2e.log` record the actual results.

Final media artifacts:
`build-gacui/artifacts/gacui-media-workflow-d69bcbd11a994fcaa261f31040efa68c`.
The main agent inspected five actual status captures (two/three selected lines,
command plus transient, expired idle and expired-over-draft) and all three size
captures1040/1280/1600. The permanent diagnostic summary is gone; selection
counts, retained command and transient appear in their own fields. Long hints
ellipsis within their allocation rather than expanding the window or overlapping
adjacent fields. status-fields.tsv records actual text/geometry/DPI/model state.
status-timers.tsv records native elapsed10106ms and10108ms, not manually expired
callbacks. The first expiry leaves the command/history/selection unchanged; the
second preserves a pending timing hint, and real grid navigation then unmasks an
empty expired activity without committing the draft. The existing real
video-color gestures retain their pixel/region assertions and command captions.
Media run elapsed about25.3seconds. Strict output ordering remains enforced;
an initial marker placement error is not counted as a passed supervisor run.

Integrated corrected regression artifacts:
`build-gacui/artifacts/gacui-media-commands-c9c842c869f348caa60469e23dd6dbb2` and
`build-gacui/artifacts/gacui-document-ops-f97426b6bb804ccdb3132d3e0318917d`.
Earlier failure/diagnostic runs remain available and are not current acceptance.
No global mouse/keyboard or clipboard-content operation is used by these final
input suites; native dialogs and row/text clipboard transports remain distinct.

The full C++ target was built and the entire suite ran afresh on a private
desktop under180seconds:2825 cases,2789 passed,36 conditional skips,zero failures
or errors. Artifacts: `build-dir/status-alignment-final-desktop.json` and
`build-dir/tests-runtime/status-alignment-final-results.xml`. No unit tests added.
All fourteen changed CPP files received valid clang-tidy analysis in the separate
build-tidy database; final affected-test logs and results live in
`build-tidy/status-alignment`, with no new local modernize/performance warning.
Modified lines were formatted, XML parsed/compiled, and supervisor syntax/diff
checks passed. Source/zoom-derived video sizing is the next independent layout
scope; font/color evaluation still requires user consultation first.

## Custom video zoom selection correction (2026-10-05)

Native editable input exposed a real stale-selection chain introduced with the
video panel in b33181baf7: arbitrary percentages were truncated into preset
indices and values above 300 percent retained the previous index. A shared
validated setter now synchronizes accepted zoom and both visible text fields,
selecting a preset only for exact membership in the declared list.

The pinned GacUI 1.4.1.2 runtime also rejects SetSelectedIndex(-1). A native73%
input correctly changed the viewport and text but retained the200% combo index.
The existing fingerprint-checked build-local runtime adaptation now accepts the
no-selection sentinel, clears the contained list selection as well, and preserves
custom text when Enter dismisses a popup without a selected item. Invalid indices
below-1 or at/above the item count keep their existing no-op behavior. The vendor
submodule remains untouched; this is GacUI-only, not shared wx or Exact arithmetic.

The independent native scene starts with200% from the real combo popup, types73%
and350%, reopens each actual popup to check no stale highlight, dismisses with
Escape and accepts with Enter without changing the custom value, then restores
200% and100% through native list navigation. It retains source generation,
displayed frame, subtitle/selection/draft/history and stopped transport assertions.
Fresh captures and per-input TSV evidence are required for acceptance; no new
unit test or programmatic text-input substitute is used.

The independent pre-menu source passed the complete media-commands scene afresh:
`build-gacui/custom-zoom-prerequisite-final-build.log` and
`build-gacui/custom-zoom-prerequisite-final-e2e.log`. Artifact:
`build-gacui/artifacts/gacui-media-commands-47a0798db71a4d379279146c1bdfa997`.
The main agent reviewed actual73/350/restored100 window compositions and the73%
native preset popup: accepted custom text is visible, the rendered fixture scales,
and no old preset is highlighted. The TSV records native caret/focus/text and
index-1 after both accepted custom inputs. The inherited narrow dropdown still
uses horizontal scrolling for some long preset captions; full zoom-control layout
and whole-workspace pixel parity are not claimed by this input correction.

The scene runs on a private desktop with mandatory process-local framework text
clipboard, no global input, under its unchanged90-second bound (about5.5seconds).
An initial Escape spelling unsupported by framework IO was corrected to Esc;
that failed diagnostic is not acceptance. The earlier failed73% run diagnosed
runtime index15, not a native focus problem. Both changed CPP files passed valid
clang-tidy in `build-tidy/custom-zoom-prerequisite`, with no new local modernize
or performance warnings. The full C++ target was rebuilt and run afresh:
2825 cases,2789 passed,36 conditional skips,zero failures/errors,180-second bound;
`build-dir/custom-zoom-prerequisite-desktop.json` and
`build-dir/tests-runtime/custom-zoom-prerequisite-results.xml` retain the result.

The rebuilt runtime and thirteen additional GUI suites also passed afresh on the
independent pre-menu source. Combined with media-commands this covers fourteen
GUI suites, recorded in build-gacui/custom-zoom-prerequisite-suite-results.json
and custom-zoom-prerequisite-*-e2e.log; regression build log is
build-gacui/custom-zoom-prerequisite-regression-build.log. No old executable or
menu-stage artifact substitutes for this prerequisite verification.

## wx Video menu and host-specific eligibility (2026-10-05)

This increment restores the XML Video hierarchy from default_menu.json main/video:
27 immediate entries including four separators, with recent-video/timecode/keyframe,
zoom and aspect-ratio submenus. Detach belongs to Video, not View. Transport and
Cancel Open are registered commands without visible Video menu leaves; their
existing toolbar/keyboard execution and runtime guards remain. Unsupported wx
operations remain explicitly disabled, and each unimplemented recent submenu has
a disabled Empty placeholder. These placeholders do not claim implemented MRU,
timecode/keyframe editing, dummy video, details, AR, overscan, pan or jump dialogs.

Docked and detached eligibility follows the wx command validators: Detach needs
a loaded source, including a retained loaded source during replacement; preset
50/100/200 zoom requires a ready attached video and stops playback first. The DPI
toggle has no wx loaded/attached validator and remains available in both modes.
The XML owns captions, order, grouping and selected glyphs; C++ supplies state
and routes commands to the existing video surface/option subscription.

A single validated zoom setter synchronizes the surface, editable combo and radio
marks. Arbitrary custom percentages have no selected preset. The prior input
path introduced in b33181baf7 truncated arbitrary percentages to a preset index
and retained the old index above 300 percent. Detach's missing loaded predicate
and View placement originated in 6395d7cdf and survived the XML conversion in
070e221cad. The registration now separates visible menu leaves from commands
rather than retaining hidden dummy controls to satisfy the dispatcher.

This menu increment does not change the existing video size policy. Detached
video still uses its fixed initial host size and fixed zoom viewport, not wx's
freeSize fit-on-manual-resize behavior. Source/zoom-derived docked allocation,
detached fit and resize-derived zoom, title/location persistence and source-close
host lifetime remain a subsequent independent sizing increment. No shared Exact
arithmetic or font/color component evaluation is included.

### Fresh menu verification and separate host review

RelWithDebInfo/x64 AegisubGac and thirteen GUI smoke targets were rebuilt from
the restored menu source. XML compilation and actual changed-source compilation
are recorded in `build-gacui/video-menu-final-build.log`; final media-commands
rebuild is `build-gacui/video-menu-final-media-commands-build.log`. All thirteen
GUI suites passed afresh on private desktops under unchanged90-second bounds:
`build-gacui/video-menu-final-suite-results.json` and
`build-gacui/video-menu-final-*-e2e.log`. These include real decoder/media-workflow
and media-seek regressions, not only the controlled-source menu scene.

Final menu scene artifact:
`build-gacui/artifacts/gacui-media-commands-3429a9fa636345e1863246f774a2a320`.
The main agent reviewed the actual Video root, nested presets, View, detached
window and redocked workspace compositions. All27 root entries are present in
wx order without transport/cancel extras; disabled operations are visibly gray,
zoom radio selection has its own icon slot, and View no longer duplicates Detach.
This proves hierarchy and state under the current theme, not whole-menu pixel
identity with the wx theme. Unsupported recent/AR child leaves remain disabled.

At native120DPI, the controlled64x32 source yields32x16/64x32/128x64 viewports for
50/100/200 percent. DPI-enabled100 percent yields80x40 in BOTH docked and detached
hosts. Native zoom menu, both-host DPI, stale force-enabled detached/unloaded
clicks, source generation/frame/document/history preservation and titlebar-close
redocking are checked. `video-menu-zoom-state.tsv` records observed dimensions
and source identity; `media-menu-layout.tsv` records actual native menu hosts and
selected-mark geometry. Fixed zoom in a large detached client is still the old
policy; the tiny centered fixture is not wx freeSize sizing acceptance.

Native owner Alt+V/Z/5, popup-only key rejection, Escape and display-focus recovery
also pass. The fixture now drains the actual nested child's posted close before
the root, and awaits the initial upload before its pixel assertion. Without that
owned finite message drain, a closing child from the earlier operation consumed
the later Escape. The original shortcut-leak, frame1/frame2 pixel and focus
assertions remain; `video-menu-keyboard-hosts.tsv` confirms both hosts closed
and unchanged display focus. Video cancellation probes explicitly dispatch the
registered non-menu command and preserve provider/source/PCM assertions; they
are no longer represented as clicks on a removed native menu leaf.

A restore initially preserved old source timestamps, so the incremental build
reused pre-menu executables and generated headers. Those apparent passes are
explicitly invalid menu acceptance (`video-menu-restored-stale-*` logs and
media-commands artifact1a61083b16e549baaa2c6fa6e2760c7b). Source timestamps were
refreshed, XML and affected sources genuinely recompiled, and final acceptance
requires the new menu/viewport TSV and fresh compositions. The failed popup
fixture diagnostics remain available and do not substitute for the final run.

The full C++ target was rebuilt and run afresh under180seconds:2825 cases,
2789 passed,36 conditional skips,zero failures/errors; artifacts are
`build-dir/video-menu-final-desktop.json` and
`build-dir/tests-runtime/video-menu-final-results.xml`. Seven changed CPP files
received valid clang-tidy with current generated-resource includes in the
separate build-tidy database (`build-tidy/video-menu/*-final.log`), with no new
local modernize/performance warnings. Modified lines were formatted; XML and
diff checks passed. No unit tests, global input or native clipboard-content
operation was added. Docked/source-derived sizing and detached manual-resize
fit remain the next distinct increment.

## Host-specific video sizing and complete docked access (2026-10-05)

The user chose to retain the requested docked zoom: grow the main window within
the monitor work area first, then allow image-only scrolling if the complete
frame cannot fit. Automatic zoom reduction is not used. The XML declares the
predefined ScrollContainer around the image only; transport, seek, frame/time
and zoom controls remain outside it. Source geometry supplies a natural scroll
canvas, including the existing display rotation/crop/SAR mapping and DPI policy.
A one-DIP canvas guard also preserves the complete physical edge when negative
scroll offsets and fractional DPI cause independently truncated bounds. Small
frames retain a viewport-sized opaque black canvas; its geometry updates do not
request another host resize. The main layout requests source/zoom-derived column
and band allocations while
retaining the editor/grid minimum space, and bounds native window growth to the
current monitor work area. Manual smaller-window resizing uses the same fixed
requested zoom and scroll ranges rather than cropping inaccessible frame edges.

Detached uses aspect-fit in its available image area and updates the zoom readout
from the actual fitted height. Its free-size view has no active image scrollbars.
The pre-detach docked zoom is retained and restored on re-dock, following wx's
two independent VideoDisplay instances: DialogDetachedVideo saves old_display,
creates another VideoBox and restores the old display on close. Explicit zoom
input resizes the detached host within the work area; manual resize changes only
its effective zoom, not its source/decoder or subtitle document. Native DPI and
option changes use the same sizing path. Source geometry is captured outside GL
render callbacks, and a pending size request is captured synchronously before
a fitted readout can replace the requested value.

The incomplete frame chain originated in b33181baf7: source-sized fixed zoom was
centered/clipped in the pre-existing fixed split pane, without a source geometry
layout request or scrolling canvas. The shared detached host introduced by
6395d7cdf also inherited that same fixed viewport rather than wx freeSize.
The renderer now distinguishes explicit fit from fixed zoom; mode is not encoded
by an invalid public zoom value. The vendor submodule and shared Exact arithmetic
remain unchanged. The zoom field width and six-significant-digit display support
the newly computed detached readout without a full round-trip decimal string.

This increment does not add detached title/location persistence or source-close
window lifetime parity. Those remain subsequent host-lifecycle work. Font/color
component evaluation remains deferred until user consultation.

### Development regression diagnosis

Broad GUI regression found an uncommitted DPI-listener teardown defect: timing,
clipboard and document operations could finish every behavior assertion and then
crash, and media-seek reported heap corruption. CDB reproduced timing twice on a
private desktop with matching EXE/PDB. First/second-chance AV stops showed
DpiListener's destructor calling UninstallListener through released native memory
(the virtual dispatch slot contained feeefeee). The captured stack, typed pointer
and raw-memory evidence live in
`build-gacui/artifacts/teardown-timing-cdb-5f0699abb9be45bd933892b4f64b5462` and
`build-gacui/artifacts/teardown-timing-cdb-847e1360a1c74d0e9d8522b8662fae6a`.
No callback hit-count or heap-symbol analysis is claimed: those diagnostic
commands were unavailable/invalid, while exception/register/stack evidence was
successful. Both owned debug sessions were terminated and disposed before repair.

The pinned native Destroying dispatcher mutates its live listener list when the
host/graphics listeners unregister, so a later adapter's Destroying can be skipped.
The final native destructor uses copied-list/Contains-checked Destroyed dispatch.
The adapter now clears its pointer at Destroyed, retaining the ability to uninstall
while native destruction is merely in progress. The framework itself is unchanged.
PASS text preceding a crashed process is explicitly not suite acceptance.

### Final integrated acceptance

The frozen final source was rebuilt as RelWithDebInfo/x64 for AegisubGac and all
thirteen GUI suites. Every complete suite process, including teardown, exited
successfully under its unchanged90-second bound:
`build-gacui/video-sizing-accepted-build.log`,
`build-gacui/video-sizing-accepted-suite-results.json` and
`build-gacui/video-sizing-accepted-*-e2e.log`. Final timing, clipboard, document-ops
and media-seek runs no longer exhibit the diagnosed teardown failure. These are
ordinary fresh post-repair supervisor runs, not a claimed post-repair CDB session.

Primary sizing artifact:
`build-gacui/artifacts/gacui-media-commands-3dea290880db4f27b6dbf5af5b8b6373`.
The scene uses1280x720 and720x1280 sources with independently colored corner
patches. It observes actual initial window growth, work-area containment and
unchanged200% zoom, then uses actual native scrollbar thumb dragging to reach
all four corners. Each corner must be visible in the freshly captured owned-window
composition and match the independent pixel color oracle. It never sets scroll
position programmatically or treats an offscreen full-surface readback as proof
of visible accessibility. All transport/seek/frame/time/zoom controls remain
visible, within the pane, outside the scroll ancestry and nonoverlapping with the
image viewport. Source generation, decode count, frame, document, history and
transport are unchanged throughout. Main agent reviewed the final top-left and
bottom-right captures for both orientations and the detached wide/tall captures.

At120DPI, landscape200% has a3200x1800 physical viewport; portrait200% has1800x3200.
The canvas remains at least that large at every observed scroll endpoint. The
main client grows to the current2048x1104-DIP work-area capacity when required,
without reducing zoom; deliberate smaller1040x800-DIP clients expose both native
image scroll axes. Detached960x620 and620x900 requests aspect-fit the entire frame,
show all four markers, update effective percentage text, and have hidden/disabled
image scrollbars with actual view offset zero. Redocking restores200% rather than
retaining the fitted percentage. `video-sizing-geometry.tsv`,
`video-sizing-main-growth.tsv`, `video-sizing-native-scroll.tsv` and
`video-sizing-scroll-layout.tsv` retain actual canvas/view/range/input measurements.
Sizing scene elapsed about8.4seconds. Existing GPU/device limits still apply;
physical multi-monitor DPI transitions and extreme zoom/device-limit boundaries
are not part of this acceptance.

Scroll calculation is asynchronously queued by the predefined framework control.
Fixtures therefore use three bounded ordinary owned-window task/layout/render
phases, not unbounded retries. Scrollview bars deliberately do not auto-focus;
the native input scene uses their actual thumb/track geometry instead of changing
product focus policy to satisfy a test. Both ExtendToFull axes are false for the
docked world and true for detached: full parent alignment would otherwise ignore
the docked natural minimum and remove the necessary scroll ranges.

Retained-source pixel checks now distinguish an unchanged full source/subtitle
viewport from a legitimately resized black canvas. Diagnostics demonstrated
440x288 versus440x420 canvases with identical320x180 viewport and every RGBA byte
unchanged. Only display-mode/source-reopen/failed-open retention sites compare
complete viewport dimensions and every pixel/channel, with unchanged authority
and exact settled physical-target checks. No clamped crop or small sample replaces
that oracle. The immutable original source oracle survives replacement/reopen/
draft-cleanup, and only after all those proofs does the workspace adopt a freshly
captured stable whole-canvas baseline for its later unchanged Undo/glyph checks.
White-pixel, black-letterbox, outside-parent opacity and other whole-FBO guards
remain. Clipboard failed-Cut and document structural-Undo still pass their original
whole-FBO comparisons after bounded native settling.

Final workspace and real-media artifacts:
`build-gacui/artifacts/gacui-workspace-dce2e3513aaf468293ac0509f72455cc` and
`build-gacui/artifacts/gacui-media-workflow-41c08b7c0a254fcca916bf861074ed4a`.
The main agent also reviewed the real decoder/multilingual subtitle compositions
at1040x740,1280x800 and1600x1000. The real source and subtitle are complete, video
controls remain present, and the temporary video header collapses at its XML
outer boundary; the new one-DIP scroll border is checked separately rather than
relaxing the header assertion. These are current-theme visual checks, not a
whole-workspace same-DPI wx pixel-diff or physical scan-out guarantee.

The full C++ target was rebuilt and run afresh on a private desktop under180seconds:
2825 cases,2789 passed,36 conditional skips,zero failures/errors;
`build-dir/video-sizing-final-desktop.json` and
`build-dir/tests-runtime/video-sizing-final-results.xml` record the actual run.
All nine changed CPP files received valid clang-tidy in the separate build-tidy
database, with current generated-resource headers:
`build-tidy/video-sizing/accepted-results.json` and `*-accepted.log`.
No new local modernize/performance warnings remain. Modified lines were formatted;
XML compilation and diff checks passed. No unit tests, global input, clipboard
content operation, third-party submodule edit or shared Exact change was added.

## Detached video title, location and source lifetime (2026-10-05)

The user explicitly chose strict wx persistence: save native screen X/Y and
maximized state, not manual width/height. The existing Video/Detached/Last/X,
Video/Detached/Last/Y, Video/Detached/Maximized and Video/Detached/Enabled options
are reused without extending the shared configuration schema. The default config
has X/Y=-1, Maximized=false and Enabled=false; wx calls PersistLocation without
size_too, so it has no detached Width/Height keys. Source/zoom determines the size
on each reattachment/open rather than replaying a previous manual resize.

XML now owns the compiled detached Window's400x300 initial client size,360x160
preferred minimum, taskbar visibility and chrome flags. Native ownership,
reparenting, persistence and source state remain C++. A small generated-window
subclass observes the framework's own Moved hook and saves actual physical bounds
and native maximize state; it does not install another raw native listener.
Programmatic restore/initial source fitting suppresses saves. Position is applied
before source fitting so the saved monitor participates in the work-area limit.
Even before a first decoded frame supplies geometry, the initial/cached window
is clamped before it is shown. Normal positioning is nonactivating; native saved
maximization follows ordinary wx/Win32 maximizing behavior, not an artificial
transient minimize sequence. Test noninterference comes from a private desktop,
not a claim that production native maximize never activates its own application.

Actual detached host state is distinct from wanted detachment. Explicit menu
redocking or titlebar close clears Enabled. Closing the accepted video internally
returns controls to the main host and hides the secondary window while keeping
Enabled=true. A subsequent accepted loaded source automatically detaches; failed
first opens do not display an empty detached host. The cached HWND may be reused
while hidden instead of destroying/recreating the wx dialog, retaining the owned
control/session model without claiming native pointer identity parity. Preference
can be stored before a source exists, but no actual host is opened until loaded.

The title is exactly Video: followed by the accepted Unicode filename including
its extension. Failed/cancelled replacements retain the previous source and
caption; a successful replacement updates them. wx Project's candidate-first
open path returns on failure without a null-provider announcement, while actual
CloseVideo announces nullptr; this distinction is preserved rather than using
opening/error messages as title data. Missing detached preference/location/title
integration originated in6395d7cdf. The27e545f68 size path remains source-derived,
now coordinated with location restoration rather than overwriting it.

Persistence writes the existing active runtime options/profile. This increment
does not change the prototype application's temporary-profile startup policy or
write the wx/exp user's real profile. Serialized private-profile data and workspace
recreation are tested; independent normal application relaunch/profile policy,
physical multi-monitor/DPI migration and native OS minimization UX are not claimed.

### Fresh native/profile verification

The final RelWithDebInfo/x64 build of AegisubGac and thirteen GUI targets passed:
`build-gacui/detached-lifecycle-integrated-build.log`. All thirteen complete suite
processes passed under unchanged90-second private-desktop bounds;
`build-gacui/detached-lifecycle-integrated-suite-results.json` and
`build-gacui/detached-lifecycle-integrated-*-e2e.log` retain the actual results.
A final test-only vector-return move was rebuilt and rerun independently:
`build-gacui/detached-lifecycle-final-media-commands-build.log` and
`build-gacui/detached-lifecycle-final-media-commands-e2e.log`.

Final lifecycle artifact:
`build-gacui/artifacts/gacui-media-commands-6c2b251ebda44121860118bae7db5b00`.
The scene opens Unicode-named accepted sources, detaches through the actual native
Video menu, moves/resizes the owned HWND using native window positioning, and
maximizes/restores through WM_SYSCOMMAND. It saves actual35,45 coordinates,
maximized flag and wanted state to the private profile's real config.json via
Options::Flush, then parses serialized Video/Detached data and rejects Width/Height
keys. Stage JSON copies prove source-close Enabled=true and titlebar-close
Enabled=false, independently of the live host flag. Workspace recreation restores
position and native maximization. Deliberately negative offscreen coordinates
-100000,-100000 restore to an observed on-screen normal window without persisting
the programmatic correction over the original profile. Native maximized outer
resize borders can extend outside the work area as standard Windows behavior;
normal restored windows are checked wholly within the selected monitor work area.

The actual title retains the old Unicode basename for failed and gated-cancelled
replacement, changes for accepted replacement, and changes again on automatic
reopen. Cancellation is explicitly a registered non-menu command, not a claim of
clicking a removed menu leaf. Every rendered source/subtitle viewport RGBA byte,
source/frame/decode authority, document/history and stopped transport is preserved
where expected. Actual source-close unmounts/hides the secondary view while wanted
stays true; failed first open does not show an empty detached host; next successful
open auto-detaches. Actual native titlebar close clears wanted and the following
source remains docked. No manual size is restored: the760x650 native resize is
followed by source-derived450x200 normal native bounds for the small fixture.

The main agent reviewed the final Unicode-title and clamped-position window
compositions. The title is readable without the old generic caption, and all
video controls remain visible in the source-sized normal host. The scene records
native bounds, saved options, actual/wanted/visible flags, accepted title, source,
frame, history and current canvas/viewport in detached-lifecycle-state.tsv;
its complete supervisor run took about12.4seconds. Destruction after native resize
also verifies that the owned HWND is gone and the process exits successfully.
Ordinary fixture reset paths explicitly isolate wanted preference; the dedicated
recreation paths preserve it. No source or pixel failure case was removed.

The full C++ target was rebuilt and run afresh under180seconds:2825 cases,
2789 passed,36 conditional skips,zero failures/errors;
`build-dir/detached-lifecycle-final-desktop.json` and
`build-dir/tests-runtime/detached-lifecycle-final-results.xml` record the actual
run. All three changed CPP files passed valid clang-tidy with current generated
headers in the separate build-tidy database:
`build-tidy/detached-lifecycle/results.json` and `*-final.log`; no new local
modernize/performance warning remains. Modified lines were formatted, XML
compiled and diff checks passed. No unit test, shared Exact arithmetic/schema,
third-party submodule or real-user clipboard/profile change is included.


## Video context menu and natural-frame export (2026-10-05)

XML now owns the wx video_context inventory: Save PNG snapshot, Copy image to
Clipboard, their no-subtitles variants, Copy coordinates to Clipboard, and Reset
Video Pan, with the original three separators. A generated CustomControl owns
its embedded ToolstripMenu through a control-host component; C++ supplies state
and actions rather than dynamically constructing menu items. Right-click opens
an owned popup against the actual docked/detached video host. An armed colour pick
still consumes right-click as cancellation without opening the popup. Source
close and host reparenting dismiss the popup.

Frame exports are not screenshots of the diagnostic shared FBO: they have natural
provider-visible dimensions, independent of host fit, selected zoom, scrolling,
letterbox and SAR display stretching. The source and overlay renderer layers are
retained separately without duplicating source textures. Subtitled export renders
the accepted upload into a temporary ordinary FBO with restored GL state, without
writing or locking the shared presentation output. Raw export obtains the
requested frame from the provider worker and copies its baked BGRA visible crop
into top-left RGBA. This follows wx's requested-raw versus retained-subtitled
frame distinction while adoption is pending. Diagnostic CaptureRgba remains a
read of the last completed presentation FBO, not an export API.

The existing file-dialog service receives the wx PNG save request and shared
snapshot naming/collision operations. A local copy of the path resolver supplies
current video/script directories without mutating global tokens; dummy video
resolves the screenshot video token to script, and an unavailable directory falls
back to the native home directory. A missing extension gains .png; an explicit
suffix is preserved. Cancellation returns before capture or writing. Toolkit
native images provide PNG encoding and clipboard image submission. Because the
native encoder can silently fail, encoded output must contain PNG signature/IEND
and fully decode through WIC with the expected size before opening the output
file. Open/write/close or clipboard submission failure is reported explicitly.

Coordinates use PlayRes, like wx VisualToolBase, and Vector2D's comma-separated
format. They come from the actual context-click point transformed through the
current image viewport; letterbox coordinates may be negative rather than being
clamped. Reset Video Pan returns the Gac image-scroll offsets to zero without
changing its base zoom. Separate wx visual-tool content zoom/pan gestures are not
introduced by this increment.

### Fresh verification and reproducible artifacts

AegisubGac and fifteen GUI targets built in RelWithDebInfo/x64:
`build-gacui/video-context-integrated-final-build.log`. Fifteen complete suites
plus video and media-commands compatibility runs passed under unchanged90-second
private-desktop bounds: `build-gacui/video-context-integrated-suite-results.json`
and `build-gacui/video-context-integrated-*-e2e.log`. Final test-only static-analysis
adjustments were rebuilt and the media-commands scene rerun in both modes:
`build-gacui/video-context-final-media-commands-build.log` and
`build-gacui/video-context-final-media-commands-{default,compatibility}-e2e.log`.
The supervisor's CompatibilityPipeline option now also configures media-commands,
so its recorded forced-pipeline flag matches the actual child environment.

Final default artifact:
`build-gacui/artifacts/gacui-media-commands-e72e76776a3649319b20fb5a35655c88`.
Final compatibility artifact:
`build-gacui/artifacts/gacui-media-commands-d22b055b57774a35a504962386406f57`.
Both scenes finish successfully after native teardown (about10.7 and9.7seconds).

The scene uses actual owned native right-clicks and popup leaf clicks, checks all
six labels and nine item positions in both hosts, and independently decodes fake
clipboard/native PNG pixels through WIC. A640x360 source with1280x720 PlayRes and
visible ASS glyphs proves subtitled/raw separation at two docked zooms and two
actual detached fit sizes. A pending requested frame1 versus accepted frame0
proves byte-for-byte retained subtitled pixels and independent raw frame1 colour
without changing session adoption authority. A second provider has640x360 storage,
visible crop16,12,608,336 and SAR1.5: every exported608x336 pixel is checked against
independent source/corner oracles (48x52 cropped marker extents), while the actual
display uses the SAR-adjusted aspect ratio. Unicode filenames, implicit extension,
explicit suffix, chooser cancellation, missing-directory failure, scroll reset,
Escape and source-close popup dismissal are included. Document/history, source,
frame and stopped-playback invariants remain checked.

At125% DPI, the native logical/device/logical round trip can deliver a point one
unit lower than requested. The fixture independently checks that round trip and
uses the observed delivered point for strict .01 script-coordinate comparisons;
it does not relax the assertion. video-context-state.tsv records actual fit zoom,
requested/delivered points, clipboard coordinates and export geometry. Actual
menu/letterbox/crop window compositions and Unicode PNG files are retained. The
main agent reviewed the final popup inventory, natural PNG without letterbox, and
complete SAR/crop window composition.

FakeClipboardService is mandatory before creating any window, and its identity
is asserted during the scene. Private desktops do not isolate the system
clipboard; no native clipboard read/write or snapshot/restore is performed by
this E2E. File chooser acceptance/cancellation is injected at FileDialogService;
this new scene does not claim fresh native save-picker visual validation. Native
external clipboard consumers, rotation/vflip variants and each screenshot
preference-directory combination remain outside this scene's runtime coverage.
Context-leaf application hotkey registration and remaining disabled Video menu
capabilities are separate follow-ups, not claimed complete here.

The complete C++ target and fresh private-desktop run passed:2825 cases,
2789 passed,36 conditional skips,zero failures/errors;
`build-dir/video-context-final-build.log`,
`build-dir/video-context-final-desktop.json`, and
`build-dir/tests-runtime/video-context-final-results.xml`. All five changed CPP
files completed clang-tidy against the separate build-tidy database with current
generated headers: `build-tidy/video-context/results-final.json` and `*-final.log`.
No new local modernize/performance warning remains; nonblocking readability
warnings are not represented as a warning-free result. Modified lines were
formatted and diff checks passed. No unit tests, shared Exact arithmetic changes,
configuration-schema extensions or third-party submodule edits were added.


## Shared video context commands and configured shortcuts (2026-10-05)

The earlier context-leaf shortcut follow-up is now implemented. All six existing
wx command names are registered in WorkspaceMediaCommands. The XML popup retains
its visual inventory and supplies command captions; its one click listener
chooses the workspace dispatcher when installed, otherwise the standalone video
controller. Registration adds no second click listener, no visible controls and
no default keyboard mappings. wx's default hotkey resource has no bindings for
these six actions, so configured Video, Default and application-local GacUI
contexts remain user choices rather than invented defaults.

The shared dispatcher applies editor/modal/lifetime authority and nonrepeat
policy before execution or status publication. The local controller also checks
recognized names, loaded source, no replacement opening, an accepted frame and
healthy presentation. Popup enablement queries the same registered predicates.
Known disabled/repeated commands are consumed without clipboard, chooser or pan
effects, preventing fallthrough to an unrelated previous manager. Pending frame
adoption with an accepted upload remains ready: subtitled capture exports the
accepted frame and raw capture reads the requested frame, as in the preceding
increment. Workspace teardown removes both context callbacks and dismisses the
popup before video ownership is released; standalone action execution remains
available without retaining a destroyed workspace dispatcher.

Coordinates now track actual display mouse move/down/up rather than only a
context-click point, making configured keyboard copy useful after pointer motion.
Leave, source changes and reparenting retain the last display point like wx;
without a previous point Vector2D's default string is copied. Existing text-input
protection, popup shielding, exact Video focus selection and the detached host's
own shortcut manager remain the routing boundaries. Native text Ctrl+C is not
replaced by a conflicting configured Default image-copy chord. Command status
uses the existing XML captions, not internal command identifiers.

### Fresh native-key and authority verification

AegisubGac and fifteen GUI targets built in RelWithDebInfo/x64:
`build-gacui/video-context-commands-integrated-build.log`. Fifteen complete GUI
suites and video/media-commands compatibility runs passed under unchanged90-second
private-desktop bounds: `build-gacui/video-context-commands-integrated-suite-results.json`
and `build-gacui/video-context-commands-integrated-*-e2e.log`.

Final default artifact:
`build-gacui/artifacts/gacui-media-commands-afbc5444026b41449a88281ebbd21f8e`.
Final compatibility artifact:
`build-gacui/artifacts/gacui-media-commands-6fa76f93a9cb4f8aa72432be470ba55e`.
The full scene finishes after teardown in about10.5 and12.2seconds respectively.
Its existing natural-frame/crop/lifecycle cases also remain present and passing.

The new scenario executes six actions through each of three custom hotkey
contexts (18 actual native-key executions), then all six actual popup mouse
leaves. A mandatory process-local FakeClipboardService subclass counts writer
creation; independent chooser and clipboard deltas reject duplicate execution.
Saved images are independently decoded, pan reset checks real nonzero offsets,
and native WM_KEYDOWN repeat-bit messages plus dispatcher repeats must have no
action. Live copy remapping from F3 to F12 is exercised. Native Ctrl+C copies the
selected word Native from a pre-established transparent ASS body without changing
text, selection or document/history. Popup-owned function keys/characters do not
reach export or underlying editing. Detached input uses its own real host/focus
and copies coordinates from a newer delivered mouse move, not the older popup
click. Source generation, frame choice, stopped playback and history invariants
remain checked.

Empty, failed-first-open, pending-first-open, pending-replacement-open, modal and
modal-pending-completion states recognize and consume all six commands without
execution; their native popup buttons are disabled by the shared query. Pending
request1/accepted0 remains enabled and yields accepted subtitled and requested raw
images without prematurely dispatching adoption callbacks. Fixture viewport and
focus acquisition use bounded owned layout/render barriers and actual visible
image/clip intersections, not clicks outside a scroll viewport or relaxed
assertions. The text-copy setup occurs before the history baseline: clearing a
body after typing would still create revisions, so the scenario does not conceal
intentional edits inside a no-mutation invariant.

video-context-shortcuts.tsv records actual execution counts, source/viewport and
pointer geometry, command names, expected/copied coordinates and authority stages.
The actual main window, native context popup, detached window and natural PNGs
are retained. The main agent reviewed these fresh window compositions: the popup
inventory is unchanged, the Native body selection is preserved, and the complete
detached video/transport/fit readout remains visible. All input is owned/private;
no global mouse/keyboard or system clipboard-content operation is used. Default
maps and real-user profile files are untouched.

The complete C++ target and a fresh private-desktop run passed:2825 cases,
2789 passed,36 conditional skips,zero failures/errors;
`build-dir/video-context-commands-final-build.log`,
`build-dir/video-context-commands-final-desktop.json` and
`build-dir/tests-runtime/video-context-commands-final-results.xml`. All three
changed CPP files completed clang-tidy against the separate build-tidy database
with current generated headers:
`build-tidy/video-context-commands/results-final.json` and `*-final.log`.
No new local modernize/performance warning remains; nonblocking readability
warnings remain distinct from successful analysis. Modified lines were formatted
and diff checks passed. No new unit test, shared Exact arithmetic change,
third-party edit, font/color component evaluation or additional default binding
was introduced. Remaining disabled Video menu capabilities, shortcut-caption
presentation and earlier rotation/vflip export coverage are not claimed complete.

Follow-up acceptance of the same context-shortcut port found that a newly opened
native popup needs its queued layout and render work to settle before owned mouse
input. A layout-only barrier could leave stale hit testing; diagnostic capture
incidentally rendered the popup and hid the race. The acceptance scene now uses
two fixed owned layout/task/render phases, without diagnostic capture, retries or
weaker action assertions. Default and compatibility pipeline runs both passed
all 15 media-command scenarios with fresh artifacts, recorded in
`build-gacui/popup-render-barrier-e2e.log` and
`build-gacui/popup-render-barrier-compat-e2e.log`. The fresh actual context popup
was reviewed and retains exactly the six wx actions. The modified smoke CPP was
formatted and clang-tidy completed against the separate database with current
generated include precedence; `build-tidy/popup-render-barrier-final.log`
contains no new modernize/performance warning on the changed lines.

## Multi-config generated include propagation

Ninja Multi-Config exposed a code-generation integration defect introduced by
`0fd334207a`: the legacy `CMAKE_CFG_INTDIR` spelling remained literal in propagated
compiler include paths even though the XML generator produced the expected
configuration-specific source directory. Multi-config compiler includes now use
`$<CONFIG>` while existing staging/output paths and single-config behavior remain
unchanged, preserving the project's CMake compatibility floor.

The existing Visual Studio RelWithDebInfo application and media-command target
built successfully (`build-gacui/gac-generated-includes-vs-build.log` and
`build-gacui/popup-render-barrier-build.log`). The three independent Ninja
Multi-Config lanes built the application and their video-details, video-jump and
subtitle-properties smoke targets using the same fix; their retained build and
analysis records are under `build-gacui/artifacts/parallel-ports/`. This does not
claim those components have passed integrated acceptance. A fresh complete C++
run passed 2825 cases, with 2789 passes, 36 conditional skips and no failures:
`build-dir/gac-generated-includes-final-desktop.json` and
`build-dir/tests-runtime/gac-generated-includes-final-results.xml`.

## Video Details XML port

The existing Video Details menu command now opens an XML-owned selectable-field
modal matching wx's eleven metadata fields, optional matrix/warning rows and OK
keyboard behavior. Provider metadata is copied into a dialog snapshot; availability
requires a loaded non-opening source rather than a successful displayed GPU frame.
The main workspace owns the modal even when video is detached. Source replacement,
close/cancel, reparent and workspace teardown retire the modal and restore owner
availability; no new visible menu leaf or default key binding is added.

Integrated Visual Studio RelWithDebInfo builds of AegisubGac,
gacui-video-details-smoke and gacui-media-commands-smoke passed:
`build-gacui/video-details-integrated-build.log`. Fresh private-desktop E2E covered
Unicode paths, rational FPS, metadata defaults/optional fields, selectable read-only
text, OK/Enter/Escape, native menu/custom shortcut routing, detached hosts, source
and owner lifetimes. The two dedicated scenarios and all fifteen existing
media-command scenarios passed (`build-gacui/video-details-integrated-e2e.log`
and `build-gacui/video-details-integrated-media-e2e.log`). The fresh full dialog
composition was reviewed: all eleven rows and OK are visible and Unicode metadata
is intact. Artifact directory:
`build-gacui/artifacts/gacui-video-details-ef82e7c3c7114d7db8884ffa487abb91`.

The complete C++ target built and passed; a second fresh finite private-desktop
run retained independent XML/metadata records with 2825 cases, 2789 passes,
36 conditional skips and no failures/errors:
`build-dir/video-details-integrated-final-desktop.json` and
`build-dir/tests-runtime/video-details-integrated-final-results.xml`.
All six changed CPP files are byte-identical to the independently formatted and
clang-tidy-checked lane sources. Their successful separate-database analysis logs
are preserved under `build-gacui/artifacts/parallel-ports/video-details/logs/`,
without new local modernize/performance diagnostics. This acceptance does not
extend to the not-yet-integrated Jump To, subtitle properties or style components.

## Jump To XML port

The existing Video Jump command now opens a two-field XML modal using wx's
frame/time coupling and existing time/frame conversion semantics. Native input
supports digit-overwrite time editing, insert-mode configuration and whole-time
clipboard operations. Out-of-range frame input remains permitted and the existing
seek path performs final clamping; malformed edits retain the last valid target.
No shared Exact arithmetic change or invented default binding is included.

Playback stops before opening; the main workspace owns the modal for docked and
detached video. Source generation and pending-completion guards prevent stale
acceptance, retain command authority until the queued completion retires and
restore video seek focus. Source replacement/close, reparent and destruction
cancel source-owned work rather than seeking a replacement source.

Integrated RelWithDebInfo AegisubGac, video-jump, video-details and media-command
target builds passed (`build-gacui/video-jump-integrated-build.log`). Fresh bounded
private-desktop acceptance passed four Jump scenarios plus the two Details and
fifteen media-command scenarios; records are
`build-gacui/video-jump-integrated-video-jump-e2e.log`,
`build-gacui/video-jump-integrated-video-details-e2e.log` and
`build-gacui/video-jump-integrated-media-commands-e2e.log`.
The main agent reviewed the fresh VFR frame dialog: frame 7 couples to 0:00:00.44,
with both fields and OK/Cancel completely visible. Native mask, clipboard,
out-of-range clamp, detached routing, stale acceptance and shutdown cases are
covered by the retained artifact directory
`build-gacui/artifacts/gacui-video-jump-6370765385e449008ef430dc09ff3acd`.

The current complete C++ binary passed another finite private-desktop run:
2825 cases, 2789 passes, 36 conditional skips and zero failures/errors,
`build-dir/video-jump-integrated-final-desktop.json`. The integrated shared
video/window/menu CPP files completed separate-database clang-tidy, with no local
modernize/performance diagnostics (`build-tidy/video-jump-integrated-*.log`).
Unchanged new dialog and smoke sources retain their independent lane formatting
and successful tidy logs under `build-gacui/artifacts/parallel-ports/video-jump/`.

## Subtitle Properties XML port and first-batch integration

The existing File Properties leaf now opens an XML dialog matching wx's script
attribution, PlayRes/LayoutRes, effective resolution, video-fill actions, matrix,
wrap and scaled-border settings. The menu-only registry entry does not invent a
hidden button. Acceptance applies one script-info history transaction without
resampling dialogue contents; Cancel and unchanged OK preserve history. Deferred
acceptance rejects changed document revision, loading state or video identity.
No additional success/advice status text is added.

RelWithDebInfo AegisubGac plus the properties, jump, details and media-command
targets built successfully (`build-gacui/subtitle-properties-integrated-build.log`
and `build-gacui/subtitle-properties-integrated-media-final-build.log`). Three
fresh private-desktop properties scenarios passed, including real Y4M video
resolution, invalid input, native controls, atomic Undo/Redo/save, no-op acceptance,
stale intent and teardown. The actual 570x638 dialog was reviewed: every field,
complete wrap choice and OK/Cancel/Help are visible. Artifact:
`build-gacui/artifacts/gacui-subtitle-properties-8a633966743c4d3e8aaae151952e69ab`;
`build-gacui/subtitle-properties-integrated-e2e.log` records the fresh result.
Jump and Details dedicated scenarios also passed on the combined product.

All fifteen existing GUI targets were rebuilt. The seventeen process gate
(including real media workflow/seek and video/media-command compatibility modes)
initially exposed one existing workspace test-oracle failure at 96 DPI; its other
sixteen processes passed. The tooltip test fix in `7f9bf2bb7` derives exact themed
border geometry and native DPI rounding and uses an existing genuinely multiline
help string, retaining growth/shrink and no-mutation assertions. The corrected
workspace process passed freshly (`build-gacui/parallel-tooltip-accepted-e2e.log`).
Original failure logs remain; final per-process log references and all seventeen
accepted results are in `build-gacui/parallel-first-batch-final-suite-results.json`.
The menu inventory now explicitly includes subtitle/properties and accounts for
one fewer unimplemented leaf; native command guard assertions are unchanged.

The complete C++ target built earlier in this unchanged-core batch and the fresh
finite private-desktop full run passed 2825 cases: 2789 passes, 36 conditional
skips, no failures/errors (`build-dir/parallel-first-batch-final-desktop.json`).
Changed integrated editor/menu/smoke CPP files completed separate-database tidy
with no new local modernize/performance diagnostics; records use
`build-tidy/subtitle-properties-integrated-*.log`. The unchanged document, dialog,
workspace ownership callback and dedicated smoke sources retain their lane tidy
and formatting evidence under
`build-gacui/artifacts/parallel-ports/subtitle-properties/logs/`.
This batch claims menu/dialog integration, not activation of all remaining wx
main-toolbar entries or the still-independent font/color/style components.

## Unsigned ASS colour parsing checkpoint

The Gac colour entry parser introduced in `131fc807b4` accumulated eight hex digits
in signed int. Alpha bytes at or above 0x80 make that multiplication/addition
overflow signed range, so the otherwise valid ASS word relies on undefined C++
behavior before channel extraction. The minimal fix uses uint32_t arithmetic;
accepted syntax, byte order, alpha meaning and invalid-input rejection are
unchanged. This bug fix is separate from the larger XML colour-picker port.

RelWithDebInfo AegisubGac and gacui-editor-smoke built successfully. The existing
representative multilingual editor E2E now types &HFF332211 through the owned
native colour entry and accepts with Enter, checking the exact colour/alpha tags,
body synchronization and Undo before continuing the font/dialog flow. Fresh
private-desktop execution passed with a 90-second bound:
`build-gacui/color-ass-unsigned-e2e.log`; actual entry composition is retained in
`build-gacui/artifacts/gacui-editor-9c8ff7b8d3d64bb2bd24e67eb0e2eb69`.
This validates high-bit input behavior, not a deterministic symptom of undefined
behavior on the old compiler. The complete C++ target built and a fresh finite
private-desktop run passed 2825 cases, 2789 passes, 36 conditional skips, zero
failures/errors (`build-dir/color-ass-unsigned-final-desktop.json`). Both changed
CPP files completed separate-database clang-tidy with no new warnings in the
added lines; inherited constructor/readability warnings remain, recorded in
`build-tidy/color-ass-unsigned-*.log`. Modified ranges were formatted.

## XML colour picker and nested-consumer acceptance

The ASS-only placeholder is replaced by an XML-owned colour picker with RGB,
HSL/HSV, ASS/HTML, optional alpha, the five wx spectrum modes, spectrum/component
sliders, recents, owned dropper/magnifier and OK/Cancel/Help. Shared conversions
and 0-255 scales are unchanged. Recents preserve current alpha; Escape cancels the
whole picker. Sampling retains its source and rejects cancelled/replaced/expired
replies, with captured state retired before external cancellation. Native DCs are
scope-owned. Inline editing remains completion-only and creates one history item.

Main-agent source/visual review removed the extra status/advice row and retained
wx alpha guidance only as its tooltip. The picker/magnifier/recents are arranged
in the right input region; preview is intrinsically 40x40 and numeric fields do
not stretch their last row. Invalid drafts retain their content and block OK
without adding status controls. Sampler failures stop capture and are logged.
Native-detached destruction is exercised before picker cleanup.

Fresh exact-coordinate evidence caught lossy native-to-logical-to-native sampling
at 120 DPI. Native move/up events now sample their original device coordinates.
Strong ancestor bounds also found logical minimum501 converted to native626 and
back to500, cropping the footer by one pixel. The chooser's own view rounds the
native fit upward and enforces its declared minimum at the native move boundary,
including callers that force layout before a click; no vendor/shared arithmetic
was modified, assertion weakened or arbitrary extra padding introduced.

RelWithDebInfo AegisubGac, dedicated colour and existing editor targets built.
All four representative native colour scenarios passed, covering five actual
popup choices, independent gradient pixels, high alpha, invalid drafts, recents,
owned D2D source/reentrancy, Unicode inline acceptance and Undo/Redo/save. Final
all-ancestor run retains the original force-layout-before-click contract without
a render workaround:
`build-gacui/color-editor-consumer-boundary-e2e.log`, artifact
`build-gacui/artifacts/gacui-color-picker-85c4c1804aa3407bbb8884295e8baaf8`.
The main agent reviewed the fresh spectrum/fields/buttons composition. Existing
editor and media-command scenarios passed on the integrated component as recorded
in `build-gacui/color-editor-rounding-boundary-editor-e2e.log` and earlier unchanged
menu-dispatch `color-editor-integrated-media-commands-final-e2e.log`.

Independent Style and Manager consumers were then rebuilt against the exact
frozen root component and passed their registered finite private-desktop tests,
with original ancestor checks preserved. Manager exercises nested colour
Cancel/Accept, draft-only preview, Style Apply and exact Undo/Redo/bookmarks.
Their retained source-specific artifacts are collected under
`build-gacui/artifacts/parallel-ports/`; these lane results do not replace the
later central integration gates for those components.

The complete C++ target was built in this batch and a fresh finite private-desktop
run passed2825 cases,2789 passes,36 conditional skips,no failures/errors:
`build-dir/color-editor-final-boundary-desktop.json`. Both changed CPP files
completed final separate-database tidy with no own modernize/performance warning:
`build-tidy/color-editor-final-boundary-*.log`. The new smoke source was fully
formatted; existing CPP modified ranges only. No new unit test was added.
Default real-screen capture and external Help browser launch were deliberately
not exercised; injected owned pixels validate the boundary without reading the
user's desktop. Earlier clipping/coordinate failures remain in their artifacts.

## Colour form hierarchy correction

The previous colour-picker acceptance covered behavior, visibility and ancestor
containment, but did not establish the wx form hierarchy. Reviewing the wx native
reference and `dialog_colorpicker.cpp` exposed flattened group captions, stacked
RGB/ASS/HTML/Alpha fields and oversized controls. XML now retains the Color spectrum,
RGB color, HSL color and HSV color GroupBoxes. The RGB group has three paired rows:
Red/ASS, Green/HTML and Blue/Alpha. HSL and HSV remain side by side, with the owned
dropper, magnifier and recents below. Spectrum-mode label and dropdown are vertically
centred; numeric editors use compact stacked arrow buttons including decimal alpha.
Control typography is 12 DIP, with 6-DIP spin arrows. The spectrum is 256 DIP inside
its border; component/alpha strips retain 10-DIP colour content plus border/marker.
Rendering and native click coordinates use the same inset. No shared colour/time
arithmetic or vendor sizing implementation was changed.

Visual review uses fresh 120-DPI white-seed HSV/H/alpha-zero captures comparable to
the reference, plus chosen-colour and alpha-disabled states. A new native structure
scenario checks real group ancestry, paired geometry and pointer-based RGB/alpha
spin input in addition to the four existing channel/spectrum/sampling/document
scenarios. The exact report ordering remains enforced by the supervisor. ASS entry uses the wx `GetAssOverrideFormatted()` RGB-only form `&HBBGGRR&`.
Alpha stays in its independent decimal/hex fields and is preserved when ASS RGB
is edited, including legacy eight-digit input accepted by the existing parser.
No shared formatting/parser rewrite is involved. Fixture recent palettes are independent of the
user's saved palette.

The corrected main-worktree RelWithDebInfo build of `AegisubGac`,
`gacui-color-picker-smoke` and `gacui-editor-smoke` succeeded. Fresh native runs
passed all five colour scenarios and the existing editor suite with finite
90-second supervisors, no global input and normal process exit. Evidence:
`build-gacui/colour-form-integrated-{color,editor}-e2e.log` and source-specific
artifacts `build-gacui/artifacts/gacui-color-picker-0d38779c590b4cb282d7ae4de596181f`
and `build-gacui/artifacts/gacui-editor-31f78705464a4c0899ba012451540cf3`.
The complete C++ target built; a fresh private-desktop run bounded at 180 seconds
passed 2825 cases (2789 passed, 36 skipped, zero failures/errors), recorded in
`build-dir/colour-form-final-desktop.json`. Both changed CPP files completed
separate-database analysis with no own modernize/performance warnings; the copied
four-file source identity matches the reviewed lane snapshot. Style, Font and
Manager structural revisions remain separate pending central integration; their
lane results do not certify that future combined source snapshot.

ASS RGB and alpha separation was then checked against the wx update path:
`UpdateFromAss` updates RGB/HSL/HSV but does not publish parsed alpha. The Gac
picker now displays `GetAssOverrideFormatted()` and always preserves the separate
alpha during ASS input. A native `&H0000FF&` edit with alpha 128 visibly produces
red while retaining `&H80&`/128; changing alpha is exercised independently before
one-step inline acceptance, Undo/Redo and save. Legacy eight-digit parser input
still cannot overwrite the alpha. Shared `agi::Color` storage formatting is unchanged.

Fresh integrated colour and editor runs passed with normal exit under their
90-second bounds: `build-gacui/colour-ass-proof-e2e.log` and
`build-gacui/colour-ass-rgb-editor-e2e.log`. The exact red/alpha capture is retained
in `build-gacui/artifacts/gacui-color-picker-14790dda7a274ac4b9c850845f265851`;
editor evidence is in `build-gacui/artifacts/gacui-editor-57825540d643417a9084313800716eac`.
The complete C++ private-desktop gate was rerun, with the same 2825 cases,
2789 passes, 36 skips and no failures/errors under its 180-second limit.
Three changed CPP files completed separate-database clang-tidy without new own
modernize/performance warnings. Fresh Style and Manager lane consumers also
passed their five native scenarios after replacing combined colour input with
independent RGB and alpha actions; exact expected document colours/history were
retained. These consumer artifacts remain separate from later central port gates.

## Central custom-font integration

The wx custom Font chooser is now XML-owned: editable family popup, conditional
variant combo, numeric size spin, centred style toggles, explicit replacement
permission, and a separate information group containing Copy All. No system font
chooser is ported. Family matching uses the existing shared catalog/policies;
preview callbacks publish only through the document's bounded temporary-preview
boundary. Preview retirement precedes persistent editing/history/save/selection
boundaries and preserves newer text, line identities and UTF-16 bookmarks.

First-show review found both a lazy nonwrapping information-width clip and delayed
native intrinsic sizing. The owned information content now has the actual viewport
width as its minimum while retaining natural long-line horizontal scrolling. The
owned native view fits its initialized intrinsic minimum before Show and rounds
native minimums outward. Six immediate post-Show openings assert the declared
130 information height before any test capture/render, including catalog-unavailable
owners. Repeated expand/shrink, long-line End scrolling, stale preview authority,
reentrant close and owner teardown remain covered.

Central RelWithDebInfo `AegisubGac`, Font and existing Editor targets built; the
original wx-enabled build also built `Aegisub` and `gtest-run` to check the neutral
DTO extraction. Registered Font/Editor native tests passed with 90-second private-
desktop supervisors; CTest's outer deadline allows supervisor cleanup. Fresh root
Font evidence is `build-gacui/artifacts/gacui-font-picker-e1ecaf79f45e489396ed64f7e73a1ed1`,
with the exact first-frame minimum and full catalog-unavailable text. The finite
180-second complete C++ run passed 2825 cases, 2789 passes, 36 capability skips,
zero failures (`build-dir/artifacts/font-central-cpp-5380f34cfe9c4899861516e8ba75a959`).
Separate-database tidy covered all four modified/new CPP files with no new own
modernize/performance warning on changed lines. Style/Manager integration and the
released dependency upgrade remain subsequent increments.

## Central Style Editor and wx entry integration

The grouped XML Style Editor and real libass preview are integrated behind the
wx metadata Edit button beside the style combo. The entry is enabled only for
the actual assigned style; the existing direct API's fallback seed remains intact.
Styles-only model updates refresh the combo/entry without discarding staged actor,
effect or numeric drafts. Apply/OK publish one transaction, preserve IDs/bookmarks
and use last-compatible script winners; rename Yes/No/Cancel and earlier duplicate
editing retain the wx conflict semantics. Font previews are retired before staging
style-reference edits so temporary tags cannot enter persistent history.

The owned view fits before the first Show, preserves valid saved physical dimensions
rather than re-canonicalizing them through logical DPI coordinates, and persists
wx Style Editor position/size policy with owner-monitor/inclusive-edge clamping.
Deferred Editor cleanup is restricted to the old instance's pointer and lifetime;
ordinary close/reopen is exercised, not a forced two-queue rapid-reopen race claim.

Fresh central RelWithDebInfo App/Style/Font/Workspace/Editor builds and four registered
native tests passed. The six Style scenarios include actual XML-entry clicks,
first-layout sizing, exact physical reopen/offscreen geometry, staged multilingual
drafts across external styles updates/Undo, nested independent RGB/alpha edits,
font-preview retirement, managed New/Copy and duplicate/reference history cases.
Root visually reviewed the fresh form and primary metadata entry; source evidence:
`build-gacui/artifacts/gacui-style-editor-d901551b00dd45e4a3723d7f918316e0`.
The 180-second complete C++ gate passed 2825 cases, 2789 passes, 36 existing skips,
zero failures (`build-dir/artifacts/style-central-cpp-cbf7c7a8d9c549ed8b784ed7eec997fd`).
Five CPP files completed separate-database tidy, with no own modernize/performance
warning on changed lines. Manager central integration remains the next increment.

## Central modeless Styles Manager integration

The XML Catalog/Storage/Current script form is integrated with fitted nonresizable
geometry, bitmap movement rails/tooltips and wx physical-position persistence.
The existing Subtitle menu and main toolbar slot 14 now route `tool/style/manager`
through the existing font-model factory. Reopening raises the same modeless instance;
only child modals block the main owner. Styles replacement/Clean retire transient
Font preview state before staging and publish exact guarded history transactions.

The real native routing scene caught the old lane completion's `RefreshRows(false)`
call: that function reloads the body and timing regardless of its flag, losing a
staged timing draft and caret. Closing Manager now releases only its own guarded
old instance and refreshes commands/focus; model signals update styles. Main selection
remains usable while Manager is open, and actor/effect/style projections and drafts
retain their existing owners. No extra visible menu/toolbar controls were added.

RelWithDebInfo App/Manager/Style/Font/Workspace/Editor targets built and all five
registered private-desktop native suites passed. Root reviewed the actual Manager
opened through the existing UI and its retained owner draft/body selection. Exact
positions, old-instance lifetime, nested RGB-only ASS/separate alpha and Style
Apply/Undo/Redo remain covered. Fresh primary evidence:
`build-gacui/artifacts/gacui-style-manager-e716203e3c5040a1b0947653e3362be7` and
`build-gacui/artifacts/gacui-workspace-b31ddb6d48634848b47862648c4d5f71`.
A rebuilt complete C++ target and fresh 180-second process gate passed 2825 cases,
2789 passes, 36 skips, zero failures/errors (`build-dir/manager-central-final-desktop.json`).
Six CPP files completed separate-database tidy with no own modernize/performance
warning. TXT options remain a distinct unported dialog and are explicitly deferred,
not imported silently. The parallel port batch is integrated; released GacUI upgrade,
easy-layout and the new Windows automation experiment follow this checkpoint.

## TXT import settings and predefined-selector lifetime

Style Manager TXT import now uses a generated XML/ez options dialog before its
existing background reader. OK alone updates the existing three options;
Cancel/Escape/X preserve options and the complete document/history. Ordinary
GacUI Open remains ASS/SSA, and the shared TXT parser is unchanged. Form and
footer have separate easy-layout owners so input tracks do not stretch OK.

The normal-speed HTTP scene discovered a Release 1.5.0.0 predefined-selector
lifetime defect: asynchronous VM completion could invoke two raw FilePicker
callbacks after first Finalize. A matching WER dump and independent review
identified this chain. The fingerprint-checked build-local runtime adaptation
now owns those event tokens through an existing GuiComponent and detaches both
at Finalize. The vendor submodule/release pin remains clean and unchanged.

RelWithDebInfo App and all affected fixtures built. The registered TXT HTTP
scenario, five native suites and four existing Color/Style/Font/Manager HTTP
regressions passed. Fresh final default/UTF-8 draft/Manager pixels were reviewed;
independent complete style/history/config/parser oracles and strict JSON artifacts
are retained in the build directory. A fresh 180-second private-desktop complete
C++ gate reported 2825 cases, 2789 passes, 36 existing skips, no failures/errors.
Precise limits, including parent-child teardown extremes, generic fixture-owner
history and ASCII-only parser observation, are recorded in gacui-text-import.md.
Resample Resolution is a separately frozen source candidate, not yet integrated
or runtime-accepted by this checkpoint.

## Central Resample Resolution integration

The existing Subtitle command and toolbar slot now open the wx-aligned XML/ez
Resample form. Script/video references, dimension-only reset enabling, AR rules,
manual/symmetric margins and guarded completion use the existing shared policy.
The narrow document adapter transforms a detached copy and publishes one full
history transaction without replacing live dialogue nodes or folding references.
The shared resampler and withdrawn Exact/time/grid arithmetic are unchanged.

The actual HTTP scene uses hosted Video menu controls and stock SDK file/message
decisions, no canned paths. Its isolated profile seeds the normal last-video
folder, the real selected folder is checked, and actual FileName/Open input
selects the generated video. No-video/loaded-video, validation, playback Stop,
AR/symmetry, stale document/provider, no-op Redo/dirty and complete transformation
Apply/Undo/Redo scenes pass with normal exit. Final default/manual/reopen pixels
were reviewed, including compact margins and XML-centered dimension separators.

Normal RelWithDebInfo App/affected producers rebuilt. The registered Resample
HTTP scene and seven directly related native suites pass. Six changed CPPs ran
separate-database tidy with no new own modernize/performance findings. The fresh
180-second full C++ gate reports 2825 cases, 2789 passes, 36 existing skips and
zero failures/errors. Actual warning Yes/No, nonempty attachments and temporary
fold-view projection remain explicitly outside this scene's coverage.

Playback also exposed a prior detached-pane subscription lifetime defect;
its introducing XML ownership change and matching crash are recorded separately.
Teardown now returns the stopped pane to its owning main layout before deleting
its secondary host, preserving the SDK recursive finalization protocol. This
repair is an independent commit, not a resampler or fixture workaround.

Select Lines is the next independent source-only candidate. Its modeless dialog,
shared matcher, selection actions, draft-preserving grid refresh and dedicated
HTTP scenario have independent static review; it is not yet runtime accepted.

Final cross-component SDK-port acceptance: 15/15 registered HTTP/native cases
pass. The independently diagnosed shared-tooltip positioning borrow is retired
synchronously before content removal. The TXT file-input driver now waits within
its original deadline for the actual SDK loading and enabled states before its
single Open click; it does not retry or substitute a file answer. Both repairs
are separate from Resample and retain their own failure evidence.

## Select Lines integrated checkpoint

The wx modeless Select Lines command is now bound to an ez-layout XML form. The
existing matcher handles all fields and matching modes; selection publication
uses the existing grid-only refresh when the active row is unchanged, preserving
the owner timing draft and caret rather than reloading the editor. No shared
matching or time arithmetic is changed.

Fresh HTTP native-input, Editor and Document Ops gates pass (3/3), and the actual
form capture was reviewed. The complete C++ gate has 2825 cases, 2789 passes,
36 existing skips and no failures/errors; separate-database analysis of the four
changed CPPs introduces no own modernize/performance findings. See
docs/gacui-select-lines-port.md for reproducible evidence and coverage limits.

Shift Times is the next independent source lane. It is not yet build/runtime
accepted, and its dedicated document operation must mirror wx time/frame and
history semantics without reviving withdrawn shared Exact arithmetic changes.

Select Lines visual correction: the wx In Field group is one horizontal row,
not four vertical rows. Its standard buttons now use minimum-sized columns,
with Help separated from OK/Cancel/Apply; the form no longer expands these
buttons to fill the window. The new actual capture and the representative HTTP
layout checks passed. Earlier unclipped-form acceptance did not establish this
arrangement parity and is superseded by the focused comparison.

## Shift Times integrated checkpoint

The time/shift menu and existing toolbar slot now open an ez-layout modal form.
Time input reuses the editor's Gac-only timestamp editing policy rather than
adding an unrestricted string field. XML owns time/frame enablement; the host
retains wx context and persistence policy. Shared core/time arithmetic is not
changed. Final native HTTP input, actual form review, Editor/Timing/Hotkey/Select
Lines and real-media input workflow gates pass, as does the full 2825-case C++
gate (2789 passed, 36 existing skips). An extra isolated native row-clipboard
probe is environment-blocked by named Window Station creation error 5, before
its target starts; it is not counted as passing.

Translation Assistant and Timing Post-Processor now have independently reviewed
source candidates in separate lanes. Their authored native scenarios and source
checks are not central build/runtime/visual acceptance; they are not yet merged.

## Timing Post-Processor integrated checkpoint

Translation Assistant is already integrated in the preceding checkpoint. Timing
Post-Processor now uses the wx plain integer-field form rather than additional
spinner buttons. XML owns checkbox-derived threshold/bias enablement and the two
domain-state bindings; nested layouts isolate distinct shared tracks, compact
footer buttons remain minimum-sized, and the styles percentage row absorbs
available height without forcing a tall empty right panel.

The final fresh native form captures were reviewed. Timing HTTP plus nine
related collector/editor/grid/workspace/timing/document/playback/translation gates pass
(10/10); the complete 2,825-case C++ gate has 2,789 passes and 36 existing skips.
Separate-database analysis introduces no owned modernize/performance findings.
See `docs/gacui-timing-processor-port.md` for reproducible evidence and explicit
real-media/lifecycle/DPI coverage limits. Shared Exact/grid time arithmetic is
unchanged.

The overflow fix was first validated on exp, then imported independently. The
Gac adapter publishes stable dialogue-base timings atomically and keeps a failed
processor open for correction. Valid owner timing drafts commit before opening;
Cancel/no-op adds no processor transaction and does not reload the editor.

## Karaoke timing copier integrated checkpoint

The existing tool/time/kanji entry and toolbar slot now open the XML ez-layout
Copier. It reuses the shared karaoke parser and matcher, with allocator-neutral
snapshots and a revision-checked atomic text publication. XML owns matching
action enablement. Invalid Start retains accepted work; valid missing/empty
pairs reset to an empty display without an extra notification, matching the
exp-first Start repairs imported as independent commits.

The final nine-group native HTTP scenario passes with actual matching/warning/
empty-pair capture review; freshly rebuilt Editor/Timing/Document Ops gates
pass 3/3. The complete local C++ gate is 2,825 cases, 2,789 passed and 36
existing skips. See docs/gacui-karaoke-copier-boundary-review.md for reproducible
artifacts, exact behavior coverage and remaining limits.

Preferences, About and Log Viewer are integrated and independently verified.
Preferences exposes the nine approved effective options and disabled previews;
Restore Defaults remains scoped to the live options. Font portability audit and
name/variant normalization now use one wx-equivalent dialog and the existing
shared analysis rules. Its isolated native scenario verifies real process-private
fonts, revision-checked Apply, stale-plan rescan, complete literal document
preservation and multilevel Undo/Redo. The main XML layout uses a full-width
single-column grid with an independent header layout, and details start at the
first line. See docs/gacui-font-audit-native.md for reproducible evidence and
coverage limits. The retained built-in Export workflow is now integrated: its
native scenario exercises filter ordering, exact CFR/Reverse and normal VFR
output, real format/charset choices, stock Save/overwrite/error transactions,
and editor draft/history boundaries. Original form/popup/error captures were
reviewed after restoring one-row filter buttons, inline charset controls and
wrapped descriptions. See docs/gacui-export.md for reproducible evidence and
remaining Automation and additional coverage gaps; this is not complete
wx export parity.

Export's additional native boundary scenario now covers ordinary Cancel and
actual Win32 caption Close preference persistence, changed-charset Save picker
cancellation, and Reverse VFR with complete independent ASS literals and writer
timecode state. Twelve assertion groups pass with normal exit; all six fresh
native captures were reviewed. See docs/gacui-export.md for the reproducible
artifact and remaining untested boundaries. Shared export/time arithmetic is
unchanged.

EBU STL options now use an XML ez-layout modal with the reusable NumericSpinner.
Native HTTP covers all option groups, validation, stepping and empty-default
confirmation, Cancel, settings restoration, real Unicode STL output with a
nonzero frame offset, and settings retained after a real conversion error.
Output validation focuses on critical header/cue fields rather than hashes or
whole-file comparisons. Actual form and error captures were reviewed; natural
left-column group heights keep Display radio spacing uniform. The lifecycle
scene distinguishes blocked ordinary modal owner Close from fixture-driven host
disposal, which completes without unconfirmed Save or output. See
docs/gacui-ebu-export-options.md for reproducible evidence and untested boundaries.

Timecodes and keyframes now have Video-menu Open/Save/Close routes through the
existing filepicker. The effective timeline is shared by frame editing, playback,
subtitle frame context, audio keyframe markers and timing references; raw provider
FPS remains separately available to Export. Closing external files restores the
current provider data; closing video retains the effective project timeline, as
in wx. Native file/popup captures were reviewed and the seven directly related
gates pass. See docs/gacui-timeline-files.md for critical-field output evidence
and explicit generation, Recent-menu and linked-file persistence gaps.

### Timeline Recent and ASS references checkpoint

Timecodes and Keyframes Recent are now XML-templated observable menus, with
numbered MRU entries, disabled Empty state and direct path loading. ASS timeline
references resolve against the subtitle directory and rebase on Save As.
Never/Always/Ask association handling follows wx; pending video acceptance defers
association application and preserves references during Save As. Audio/video
linked-file loading and scene-change keyframe generation remain separate gaps.

The linked-timeline HTTP scene passes with the existing filepicker and message
services, native submenu hover/click, a real gated VFR provider, before/after
acceptance saves, missing-file preservation and no subtitle-history changes.
Eight related native gates and the complete C++ gate pass (36 existing skips).
Original Empty/Recent/Ask captures were visually reviewed; no hash or whole-file
comparison was added. See `docs/gacui-timeline-files.md` for evidence and limits.

### Dummy Video and display aspect ratio checkpoint

Use Dummy Video now uses an ez-layout form, the reusable decimal/integer spinner,
and the accepted RGB-only color editor. Valid acceptance dispatches the existing
Dummy provider; cancellation preserves options/source/subtitle authority. FPS is
explicitly limited to six fractional digits by the current filename contract.

Override AR presets and the custom form use accepted display state and the
shared parser, without changing raw video geometry. A new source resets AR only
after new frame metadata reaches the surface. Native menu, cancellation, parsing,
stock errors, detach/dock and source replacement scenes pass. Original menu/form
and video captures were reviewed; the prompt uses four separate XML labels.

Visual validation also exposed and fixed the existing detached chrome sizing
feedback, preserving requested video height through AR changes and Flow wrapping.
Private-desktop automation now queries its own UOI_IO state instead of requiring
access to the protected input desktop. Fail-closed checks and owned window IDs
remain in place; no desktop switch or global input is introduced.

See `docs/gacui-dummy-video.md`, `docs/gacui-video-aspect.md`,
`docs/gacui-detached-video-sizing.md` and
`docs/gacui-private-desktop-automation.md` for evidence and limits. SceneChange
keyframe generation remains disabled pending exp-first shared fixes. Overscan
and content zoom/pan remain separate migration work.


### Overscan checkpoint

The existing Video Overscan entry now toggles the persisted option and its XML
selection mark. The final display-only pass preserves wx cubic geometry, AR
threshold and two independently blended layers without stencil infrastructure.
User frame exports remain video/subtitle-only. The native HTTP workflow and
original-image review cover paused redraw, both AR branches, actual dual-axis
scroll, odd detached black bars, redock, playback/seek, source PNG and subtitle
isolation, and close without residual display. Related native gates and the
complete C++ gate pass. See `docs/gacui-video-overscan.md` for reproducible evidence
and explicit DPI/clipboard coverage limits. Content zoom/pan and Reset Pan remain
the next independent migration: scroll-origin reset is not wx content reset.


### Content zoom, pan and Reset Pan checkpoint

The existing scroll-action options now drive native wheel content/window zoom
and horizontal/vertical pan. Captured middle drag continues across the display
boundary and ends on release/capture/lifecycle boundaries. Content transform is
independent of specified zoom and native scroll positions; both Reset Pan entry
points share the existing command and clear content zoom/pan only. Detached
middle pan remains available at content zoom one, while fit wheel and actual
resize reset it, matching wx. Pointer consumers convert GL bottom-origin to
screen top-origin coordinates; source exports remain independent of the display.
The representative HTTP scene, native shortcut/context gate, original-image
review, eleven related gates and complete C++ gate pass. See
`docs/gacui-video-pan.md` for evidence and explicit untested combinations.
Shared SceneChange cancellation/publication repairs are proceeding separately
in the exp main-checkout session, not in this Gac migration commit.


### Audio/Video Recent and native-size checkpoint

Audio and Video Recent now use the existing XML observable menu template and
shared MRU owner. Actual menu actions reopen without a picker, promote accepted
opens, preserve history on Close/cancellation and remove failed attempted paths
according to wx category rules. Default Gac media factories reuse the readable
path preflight before decoder selection; shared provider algorithms are unchanged.
See `docs/gacui-media-recent.md` for the representative native workflow, original
popup review, final 15-target gate and complete C++ evidence.

Fractional-DPI layout/capture no longer round-trips native client sizes through
integer logical units. Explicit video-host sizing rounds up only undersized axes
and retains the monitor clamp. Fresh physical geometry barriers strengthen the
Overscan and pan scenes without relaxing viewport, color or anchor assertions.
See `docs/gacui-native-size-rounding.md` for root cause, introduction history and
final original-image review. SceneChange generation remains disabled until its
Gac-owned asynchronous/cancellable job is implemented; exp shared prerequisites
are imported and verified separately.


### exp SceneChange shared prerequisites checkpoint

The exp cache-retention and explicit-publication/error-priority repairs have
been imported as separate commits. Current Gac/wx affected targets build; the
complete C++ run reports 2828 cases (2792 passes, 36 conditional skips). Four
fresh native gates and three representative private-desktop HTTP scenes pass,
and all eleven new scene captures have primary original-image review. A real
SceneChange provider run additionally passes nine cancellation/publication
checks using the reused fixture/runtime. See
`docs/gacui-scenechange-port-notes.md` for exact logs, artifacts and limits.

Generation remains disabled: backend/token consistency is under independent
exp-first review, followed by a Gac-owned cancellable job with provider
retirement, staging/publication and keyframe-owner supersession safeguards.
Shared prerequisite success is not a completed Gac SceneChange UI port.


### Prepared SceneChange request checkpoint

The exp backend-request strengthening is integrated as `5a69cbeeb`, including
the Gac media-seek forwarding adapter. An optional prepared request snapshots
the backend API by value; its cache token and actual scan share that snapshot.
This removes dependence on host modality, but is not a reproduced ordinary wx
confirmation race and does not bind provider/video lifetime.

Current Gac/wx affected targets build. The complete C++ gate passes 2829 cases
(2806 passes, 23 conditional skips). Real provider evidence covers four full
dual-backend scans with preference changes and nine retained cancellation/
publication checks. Five Gac native gates and three fresh HTTP scenes pass;
all eleven new captures have primary original-image review. Exact evidence
and remaining owned-job boundaries are recorded in
`docs/gacui-scenechange-port-notes.md`. Generation remains disabled until the
Gac cancellable operation, retirement and late-adoption lifecycle is complete.


### Owned SceneChange session/cache checkpoint

The wx-independent cache naming, advisory manifest and retention helpers now
live in one shared module without changing their policies. VideoSession owns
cancellable SceneChange jobs, per-operation prepared requests, stop-aware
confirmation, coalesced progress and staged/parsed publication. Borrowed work
finishes before provider retirement; source generation and independent
keyframe ownership prevent late adoption after manual reload/close or replacement.
Pending jobs refuse raw-frame Sync while retaining immutable Details access.

Four final native gates pass, including four new complex enabled SceneChange
workflows within the existing session producer. Current affected Gac/wx targets
build, the full C++ gate reports 2829 cases (2806 passes, 23 conditional skips),
and three fresh HTTP regressions pass with primary review of eleven originals.
See `docs/gacui-scenechange-session.md` for exact evidence, baseline failures,
publication/cancellation semantics and limits. These new scan workflows use a
controlled source; they do not certify real-scanner generation UI. The XML
entry remains disabled until confirmation/progress/transport/color-pick wiring
and representative real-backend native E2E are complete.


### Manual SceneChange frontend checkpoint

The existing generation menu is enabled only for an eligible ready source.
Stock wx-worded confirmation feeds the owned session; the passive ez:Layout
view projects progress and a centered96logical Cancel without a second worker
or generic BackgroundTask loop. Button/Escape/native-caption cancellation and
stock failure after modal restoration are verified with real WWXD/10000frames.
Busy raw export, color picking, seek/context/transport are guarded, and generation
disarms an existing pick. Complete errors wrap without dropping UTF8 detail.

The final representative scene validates all twenty expected cuts, six consumed
backend events, retained old-cache bytes/keyframes and source/owner/draft state,
then normal exit. Eight related native targets pass; complete C++ results are
2829cases (2806passes,23conditional skips). Primary reviewed six SceneChange and
eleven related original images; production automation is restored OFF. See
`docs/gacui-scenechange-ui.md` for exact artifacts, rejected earlier forms and
input/coverage limits. Automatic video-open cache adoption/no-cache prompting
is still a gap; cache-file Open is not represented as automatic reuse.

### Automatic SceneChange frontend acceptance

The automatic video-open gap in the preceding manual checkpoint is closed.
Eligible accepted sources silently adopt valid cache or use the existing stock
missing-cache Yes/No and owned scan/progress route. Unsupported sources remain
quiet. Linked timeline Ask/Always/Never ordering and manual late supersession
are covered by a representative real 10000-frame WWXD native HTTP scene, with
exact independent keyframe/audio projections, normal exit and primary review
of six originals. See `docs/gacui-scenechange-auto.md` for current evidence,
shared exp-first ownership repair, regression records and coverage limits.

### Associated media, audio entry points and command/settings acceptance

ASS audio/video references now join the existing linked timeline flow with one
stock Never/Always/Ask decision, generation-safe async ownership, saved frame/AR/
zoom, four-reference Save As rebasing, failed-candidate retention and explicit
close metadata. Ordinary automatic audio follows SceneChange before track choice
without falsely superseding pending associations. See
`docs/gacui-associated-media.md` for real10000-frame/multitrack evidence and limits.

The XML Audio menu now binds wx from-video/2h30 blank/noise commands, using existing
providers and choices. Actual signed PCM and rendered UNORM16 waveform, playback
Stop on replacement and real-track Cancel/retry are verified without audible
output. See `docs/gacui-audio-open.md`.

All18 currently registered main29 routes are bound;11 unsupported routes stay
explicitly disabled. Four existing editor-menu placeholders are connected, and
Preferences-close command recovery preserves pending metadata. See
`docs/gacui-main-toolbar.md`. Preferences adds14 effective Audio/Video settings
while retaining202 readonly previews and exactly23-key default scope; the current
native form, persistence and preservation acceptance is in
`docs/gacui-preferences-port.md`. ZIP, Automation host and Tools compatibility-menu
removal remain separate work; this batch is not total Gac/wx parity sign-off.

### Historical reconciliation after key-point alignment

The preceding checkpoint entries are historical records, not a current missing-
feature inventory. At the key-point checkpoint main-toolbar coverage was 27 of 29,
with `am/meta` and `tool/assdraw` unimplemented; that native scene verifies only
that checkpoint's inventory. The later shared Lua host implements `am/meta` as
Manager/rescan/reload dispatch, so 27 of 29 is not the current count. See
[current toolbar routes](gacui-main-toolbar.md) and [key-point alignment](gacui-align-to-video.md).
Manual and automatic SceneChange are accepted separately in their dedicated
frontend documents. The workspace redundant Tools menu is removed, while the
standalone editor retains its deliberate fallback (`gacui-tools-menu-audit.md`).
Those items must not be reintroduced as gaps by quoting an earlier checkpoint.

The earlier Automation host-port plan is superseded by the implemented shared
Lua runtime and Gac Manager, macro menu, parameter forms and export adapters.
Current acceptance and explicit limits are recorded in
`gacui-automation-port.md`; the old audit did not itself enable these entries.
Font collector ZIP and ASSDraw remain separate deferred capabilities. Dedicated
acceptance documents retain their actual lifecycle, DPI and backend coverage
limits; toolbar registration counts do not imply complete Gac/wx parity.

## Concise successful-load status

Visual review of the real linked-media scene exposed the legacy activity message
`Loaded. Body edits are written to the document immediately.`. The second sentence
explained implementation behavior and was truncated in the status column. The
successful `EditorWindow::Open` callback now reports only `Loaded.`; document
adoption and editing/save policy remain unchanged, as do diagnostic error messages.
The verbose caption originated in `dd245b37ace921bda1bc99cd8afff41833966be3`.

The affected RelWithDebInfo production and native targets build. The complete
28-case Workspace smoke passes, including
`WorkspaceStatusRemainsVisibleAtStartupAndMinimumSizes`, real subtitle adoption,
row/history actions and Save. The real associated-media/Preferences scene also
passes after the caption change. Fresh original settled media capture
`build-gacui/artifacts/gac-linked-media-consumers/gacui-automation-associated-media-http-014e38eb89724cba859e8db248504c39/export-capture-14.bmp`
shows the full `Loaded.` caption beside `Open Video...` with intact footer layout.

Changed-line formatting and full-rule separate-database clang-tidy were run on
EditorWindow. The changed caption line introduces no modernize/performance
finding; the existing Shift Times exception-pointer-copy warning remains outside
this change. No SDK, shared timing algorithm or XML layout changed.

## Backup page increment

Automatic Backup Enable and Path are now editable, including the existing native
folder chooser. The pending checkbox controls path/Browse availability through
XML bindings. Apply/Cancel/defaults retain the established Preferences behavior.
Accepted eligible source opens produce the original-byte `.ORIGINAL` copy before
adoption; failed copy leaves the old editor state available. Periodic autosave,
autosave after every change and external-change detection remain gray previews.
See `gacui-preferences-port.md` for the precise consumer and reuse boundaries.

## Autosave document boundary

The Gac document now supplies a committed-content revision and an owned save
snapshot that excludes temporary font-preview text. Existing ASS serialization
is reused; layout and pending-input behavior are unchanged. Periodic autosave,
autosave after every change and external-change detection remain readonly until
their actual consumers are connected. See `gacui-component-reuse.md` for the
content-clock scope, snapshot contract and validation evidence.

## Periodic recovery-file consumer

AutoSave Enable, interval and Path on the Backup page are now connected to a
periodic committed-snapshot consumer. The interval uses the existing common
NumericSpinner and the path uses the standard native folder chooser. XML owns
the enable bindings and ez:Layout rows. Original-source Backup keeps its separate
accepted-open behavior; external-change detection remains a gray preview. Recovery files preserve committed content and project-reference
targets without marking the editor saved or dismissing pending drafts.

Final acceptance uses the twelve-group periodic native scene and the full
Preferences regression documented in gacui-preferences-port.md. Primary
review of the fresh original enabled/disabled form images confirms the compact
interval and unchanged native directory chooser. Live control geometry checks
alignment and relative field width. The shared reference fix and Gac-specific
Automation base configuration fix are independent commits; the SDK is unchanged.

## Save after every committed change

The Backup page now binds Autosave after every change to the existing
App/Auto/Save on Every Change option. Pending changes, Apply, Cancel, OK and
Restore use the same Preferences baseline and XML checkbox binding as the other
implemented settings. The existing default is false.

The Gac document captures a committed ASS snapshot and writes the named original
file in the background. A successful atomic publication marks that snapshot's
history revision saved; write failures retain dirty content and edit history.
The current-source fingerprint is checked before publication. The shared history
saved checkpoint determines subsequent input coalescing, matching wx semantics.
Periodic recovery copies remain a separate feature.

Load, New, Undo, Redo, live font previews, untitled documents and non-ASS inputs
do not trigger original-file writes. A new commit or document/save boundary
invalidates older pending work. The existing workspace media-reference callback
also supplies automatic save snapshots. XML owns the editable checkbox. External-change detection is implemented in
the separate section below.

The focused HTTP acceptance command is:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts -AutosaveEveryChange
build-gacui/RelWithDebInfo/gacui-preferences-options-e2e.exe `
  build-gacui/artifacts --autosave-every-change
```

Each run creates its own artifact directory with the complete original-file
oracles, document/history states, HTTP traces and private-desktop Preferences
captures. Independent Apply, reset and verify processes check persisted settings
and unrelated configuration sentinels.

Current acceptance artifacts are under
`build-gacui/artifacts/save-every-change/gacui-preferences-http-ab012986c8a5489eb04c5586035d1aa9`.
The HTTP scene passed all eighteen named groups and exited normally on an
inactive private desktop in 33.4 seconds, with no global input or real clipboard
access. Primary review of both original Backup-page images confirmed the
pending checked state and the restored unchecked default. The separate
`preferences-options-17918058388262135-70944` artifact in the same parent records
successful Apply, reset and verify in three fresh processes. The complete C++
`test-aegisub` gate ran 2866 cases: 2843 passed and 23 were conditionally skipped.

The source-format boundary uses a valid legacy SSA fixture. Gac's native
subtitle loader reads ASS/SSA; this feature does not add SubRip parsing.
Lifecycle scenes verify source preservation after manual Save, New and Load,
but do not add a production writer gate to force a specific publication race.

The complete existing Preferences scene passed thirteen groups in
`build-gacui/artifacts/save-every-change-regression/gacui-preferences-http-62dffba5e3064e88a41a13c2d8897226`.
The unchanged twelve-group periodic recovery scene passed in
`build-gacui/artifacts/save-periodic/gacui-preferences-http-a6d6643d122f4832a239eb1205294160`.
All modified C++ files were checked with clang-tidy using the independent
CMake-generated build-tidy database; there were no parsing errors in the final
checks, and new saver modernize/performance diagnostics were resolved.

A preceding periodic run under the longer
`build-gacui/artifacts/save-every-change-periodic-regression/gacui-preferences-http-72f90a3d90c64457952c3c66d16998c4`
root retains a failed local-script existence query while reopening a recovery
copy. Its composed path was 265 characters and its normalized existing target
was 208 characters. The identical scene passed under the shorter root without
changing assertions or skipping reopen. Windows path-length handling in the
shared script-reference lookup remains an independent exp investigation; the
exact native error and introducing change have not been established here.

## Recovery Lua references beyond the Windows query limit

The longer periodic-recovery failure above has now been investigated exp-first.
The raw parent traversal can exceed MAX_PATH even when the resolved script exists
at a shorter path. CDB recorded both GetFileAttributesExW and CreateFileW failing
with ERROR_PATH_NOT_FOUND (3) for a 307-character raw query. Metadata querying
introduced by 3ff31b5f55 and raw mapping paths retained since 3222275750 expose
these two boundaries; recovery relocation in 6240f1c32 made the composed query
longer. The local-reference extraction and shared loader retained earlier wx
behavior rather than introducing those native limits.

The independent exp commit 6de77b9fc, cherry-picked as ee553d45e, normalizes
ordinary over-limit Windows paths before metadata lookup and script
canonicalization, keeps that reduced candidate if canonicalization fails, and
uses the same canonical path helper for local and autoload scripts. Device,
extended-path and non-Windows semantics are retained. This fixes an overlong
traversal to an existing shorter target; it does not promise general support for
resolved targets that themselves exceed MAX_PATH.

The Gac neutral runtime E2E was rebuilt and ran eighteen cases and 119 checks,
with zero failed checks. The recovered local Lua macro actually changed the
subtitle, with a 297-character raw query resolving to a 117-character target.
Its result is `build-dir/artifacts/lua-reference-gac-neutral-e2e/result.json`.
The complete Gac C++ gate ran 2866 tests: 2843 passed and 23 were conditionally
skipped, recorded in `build-dir/artifacts/lua-reference-gac-cpp-gate.stdout.log`.

## Detect external subtitle changes

The Backup-page checkbox now edits App/Auto/Reload External Changes, default
true. Apply and OK take effect immediately. Disabling it stops both reload and
current-file overwrite/recreate prompts; enabling it establishes a baseline from
the then-current disk contents. Reapplying the same enabled value does not
silently accept an unhandled change.

Gac supplies a native directory-notification adapter to the shared WatchedFile
150 ms debounce policy. Full content fingerprints are scanned in the background,
so same-size, same-mtime replacements are detected. A changed existing file has
the wx Yes/No reload question and the dirty-document discard warning. A moved or
deleted file has an OK warning and keeps the complete current document in memory.
No acknowledges that exact disk version for reload prompts, while retaining the
trusted save baseline for a later overwrite decision.

External reload uses the normal subtitle parser, a new document/history and the
new disk Properties, including active row and grid scroll position. It suppresses
associated-file loading, keeps actual audio/video/timecodes/keyframes and the
current video position, and updates saved media references from the actual
sessions when preparing a later save. Invalid editor input, other modals, linked
media loading and actual Lua execution defer the external prompt. New, Load and
Save As retire prior target observations; successful own writes refresh the
baseline rather than prompting about themselves.

Manual and per-change saves share the wx overwrite/recreate decision. A Yes
approves the exact fingerprint captured before that question: a second external
change while the modal is open rejects the write, preserves dirty memory and
leaves the newer author's file intact. Publication also rechecks that approved
version. Detection and save prompts use the existing native interaction service;
the SDK is unchanged.

The background fingerprint reader permits READ, WRITE and DELETE sharing and
reads metadata and content from the same native handle. It therefore does not
block an editor's atomic replacement. An independent native experiment in
`build-gacui/artifacts/native-external-open/share-probe/result.json` records the
old CRT reader rejecting ReplaceFileW with error32, versus the native shared
reader allowing replacement while its existing handle retains the old snapshot.
Missing and delete-pending paths retain the moved/deleted-file behavior; other
native failures preserve the existing exception family and report their error
code. Reads check cancellation every32KB and do not retry.

Disk scroll restoration is queued after the native list's layout calculation,
then uses the realized row height. A generation guard discards an obsolete
restore if the document or another requested restore changes first. This keeps
the disk active/scroll state without seeking video, rather than clamping against
the previous document's smaller range.

The native scene waits for a new saved revision, clean memory and independently
expected disk events/media before an external author publishes the next version.
It also flushes the six settings produced by actual dummy-media and timeline
imports through Preferences OK before testing single-key Apply. These barriers
keep incomplete saves and legitimate earlier settings changes from becoming
false failures or false single-key passes. Save As uses the current dialog
folder plus a basename, and checks both the exact resolved destination and a new
native acceptance event before checking watcher retirement.

Final RelWithDebInfo native acceptance uses freshly rebuilt AegisubGac,
gacui-preferences-http-smoke, gacui-preferences-options-e2e and
gacui-automation-http-smoke. All GUI runs use an isolated inactive desktop,
private clipboard and bounded total/request timeouts; a timeout fails the run.

| Gate | Actual result | Artifact |
| --- | --- | --- |
| ExternalChanges | 43 cases passed; normal exit, no timeout | `build-gacui/artifacts/ext-final/gacui-preferences-http-cadcd18650b944c08c4c8cdf92d8889d/external-results.json` |
| Actual Lua busy/cancel and deferred external decision | Four external cases and three registry baseline cases passed; normal exit, no timeout | `build-gacui/artifacts/ext-lua-final/gacui-automation-http-32fdd2c008344622ad8040857afcf47a/result.json` |
| Existing complete Preferences scene | 13 assertion groups passed; normal exit, no timeout | `build-gacui/artifacts/ext-pref-final/gacui-preferences-http-b130471f17a4487d85ccd38f90bd87c0/result.json` |
| Fresh-process external option Apply/reset/verify | Three independent processes passed; stored external option false/true/true; unrelated full option tree unchanged | `build-gacui/artifacts/ext-opt/preferences-options-17918114148713411-43720/result.json` |
| Complete C++ gate | 2866 tests: 2843 passed, 23 conditional skips, exit0 | `build-dir/artifacts/external-changes-final-cpp-gate.stdout.log` |

The ExternalChanges artifact lists the exact case IDs and independently checked
state/disk evidence. It includes manual and automatic modal second-author races,
same-size/same-mtime replacement, invalid native editor drafts, distinct disk
Properties versus live media, disk active15/scroll10 with video25 retained,
missing-file recreate, disabled overwrite prompts, re-enable baseline, and old
watch retirement after Save As/New/Load. New and Load each explicitly answer No
to the exact ordinary associated-media question before freezing their watcher
oracle; an unexpected external question still fails. Native screenshots retain
the pending/restored checkbox and actual reload/overwrite/delete/race prompts.
The primary review inspected original images, including the complete45row grid.

The final per-change save regression also passed all18 cases with normal exit
and no timeout: `build-gacui/artifacts/ext-every-final/gacui-preferences-http-89a9abc77ac2424dbc3468c2c7dc66ed/result.json`.
The periodic regression was rerun under its original long artifact parent and
passed all12 cases, including
AutosaveNativeLoadScriptCanonicalizationAndRecoveryPreservesNonlocalTokens:
`build-gacui/artifacts/save-every-change-periodic-regression/gacui-preferences-http-0d3d038689d14b6ab64f91c5bbc75aac/result.json`.
This closes the earlier long-directory recovery failure with the separate Lua
path fix; the old failed artifacts remain available for comparison.

Run the native gates from the repository root with the rebuilt RelWithDebInfo
fixtures. Use the preferences runner with no switch, -ExternalChanges,
-AutosaveEveryChange or -Autosave, one bounded run at a time. The automation
runner uses -Suite external-changes. Example reproduction commands:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 -Executable build-gacui/RelWithDebInfo/gacui-preferences-http-smoke.exe -ArtifactsRoot build-gacui/artifacts/ext-final -ExternalChanges
pwsh -NoProfile -File tests/smoke/run-gacui-automation-http-smoke.ps1 -Executable build-gacui/RelWithDebInfo/gacui-automation-http-smoke.exe -ArtifactsRoot build-gacui/artifacts/ext-lua-final -Suite external-changes
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 -Executable build-gacui/RelWithDebInfo/gacui-preferences-http-smoke.exe -ArtifactsRoot build-gacui/artifacts/save-every-change-periodic-regression -Autosave
```

All ten changed C++ translation units were checked using the separate build-tidy
compile database, with native-reader and grid-layout follow-up checks after
their final changes. Checks exited0 with no parsing errors or new modernize-/
performance- warnings; existing diagnostics remain. The source and binary
versions were frozen during the final native runs. No SDK modification, new
unit test or retry-based acceptance was used.

### Automation general preferences and float configuration follow-up

The five Automation General settings now have editable Gac controls and retain
existing option keys and defaults. Base is consulted by the next local-reference
operation; Include is adopted by newly constructed or reloaded Lua instances;
Autoload is cached by a workspace and adopts new roots on restart. Applying
these paths alone does not reload the current script collections. Trace retains
Gac's existing invocation-time threshold. The activation details and reproducible
native scenarios are in `docs/gacui-preferences-port.md` and
`docs/gacui-automation-port.md`.

Export now consumes Autoreload Mode: none, local, global, or both. This is an
explicitly requested Gac addition because the current wx Export path stores the
option without consuming it. Reload happens before obtaining filter pointers,
configuration dialogs, or an export lifetime lease. A selected script load error
retires its old features and stops Export; a repaired script is loaded on the
next attempt. Valid pending editor input remains pending when Export is cancelled;
invalid input prevents script initialization.

The independent shared Lua float repair landed first on exp as `af9a929d8` and
was integrated into Gac as `c4f72b654`. Configuration serialization now uses
shortest round-trip binary64 text and a locale-independent complete numeric
reader, with the inherited parser retained for legacy input forms. The actual
SaveSettings/new GenerateConfigDialog/LoadSettings/ProcessSubs chain passes all
22 neutral-runtime cases and 167 checks in both build trees, including the four
`export_float_*` cases. This repairs in-memory export parameter settings; ASS
disk persistence remains outside this increment.

The RelWithDebInfo `test-aegisub` gate in
`build-dir/artifacts/automation-preferences-cancel-cpp-gate` exits normally with
2,843 passed and 23 conditional skips out of 2,866 tests. Changed C++ translation
units have no new modernize/performance warnings in their changed hunks. Native
Preferences acceptance is recorded separately with its actual scenario artifacts;
these build/static results alone are not evidence of complete UI acceptance.
Native error-path diagnosis found a cancellation-boundary issue in the new Export
reload path. The actual OK click and stock dialog Close/Closed chain succeeded,
but an already-reported loading failure propagated UserCancelException through
the generic command error callback, stopping the strict fixture's state updates.
ShowExport now catches cancellation only around its context provider and returns
before constructing Export settings or a dialog. Other exceptions retain the
normal error path. The strict fixture assertion is unchanged, and the failed
experiments remain available; F10 capture and input routing were ruled out by
native/CDB observations rather than bypassed.
The completed native Preferences run is
`build-gacui/artifacts/automation-preferences-final/gacui-automation-http-70a0f6d01def4e22b16a2addcf7978bb`.
All 25 named scenarios pass, including complete pending/Apply/Cancel/default
configuration checks, real Base/Include/Autoload/Trace consumers, four reload
scopes, local failure short-circuiting global initialization, both repaired Lua
versions, valid/invalid editor drafts, and persisted Autoload execution in a
second native process. Both processes exit normally with code zero; the bounded
180-second supervisor reports worker exit zero and no timeout. Actual Lua output,
configuration trees, state snapshots and screenshots are retained in that run.
The fresh-process snapshot is in its `reopen` subdirectory; acceptance is recorded
in the parent result.
After the cancellation fix, all six existing Automation native HTTP suites pass
with normal process exits and no supervisor timeout: Macro 21, Dialog 15,
Manager 20, Export 5, Startup 18 and Media 8 (87 named scenarios). Their final
artifacts are under `build-gacui/artifacts/automation-preferences-regression-*`.
The final C++ gate above was rerun after the same fix.
Final static-analysis records match the SHA-256 of all seven changed C++ units,
with zero errors and no new modernize/performance warnings in changed hunks.
The existing editor warning outside those hunks is retained in the report.
The final generic Preferences run, including corrected gate-aware descriptor
reporting, passes all 13 assertions in
`build-gacui/artifacts/automation-preferences-generic-metadata-final/gacui-preferences-http-81fe83003508471498f141895216f83c`.
It exits normally with worker code zero and no timeout under its 120-second
supervisor. Only report metadata was corrected; the inventory, complete-config
and reset assertions retain their original strict comparisons.

### Ordinary SRT documents and wx save decisions

Ordinary Open now accepts SRT alongside ASS/SSA. SRT uses the shared format
reader and its configured default-style catalog; ASS/SSA retain their existing
UTF8 interpretation. Loading still prepares a separate document and checks
cancellation and source fingerprints before adoption. Failed and cancelled
loads retain the old document, history, selection and pending editor input.
The shared SRT parser has no per-line stop-token interface, so this change
claims cancellation at the surrounding phases and before publication, rather
than interruption of each parser iteration.

Ordinary Save consults the actual shared writer's CanSave predicate. A
representable SRT stays SRT; attachments, non-Default event styles and unsupported
ASS overrides route Save to the existing ASS-only Save As picker. Cancelling
that picker preserves drafts and source bytes. Unused non-Default style
definitions do not cause rejection. Font preview is evaluated using its pristine
snapshot; committing unsupported font tags makes SRT require ASS Save As.

SRT uses App/Save Charset rather than preserving the input encoding. Its shared
writer transforms a copy by sorting, removing comments, recombining overlaps
and merging consecutive identical text. It leaves the live document intact.
With UTF8 selected, empty and all-comment documents produce a BOM-only file
and reopen with zero events. Every-change saving uses the same format predicate
and a staged source-checked publication; periodic recovery copies remain ASS.
Own writes update the external-file baseline, external SRT reload uses the same
reader, and Save As changes the watched target. Other formats are outside this
increment. See `docs/gacui-srt-workflow.md` for the reproducible native scenario
and final evidence.

A shared detection defect was reproduced through an actual 53-byte no-BOM UTF8
SRT: uchardet returned no encoding, Detect classified it as binary, and the
reader failed with Cannot convert from utf-8 to binary. The empty-result binary
fallback dates to `f733297499`. The repair landed first on exp as `4d41f1d5658`
and was integrated here as `8cbd8c00148c`. It recognizes strict non-ASCII UTF8
text before statistical detection, preserving BOM/magic priority and the
original heuristic fallback for legacy encodings and invalid byte sequences.
The actual SRT detection/read/write/reopen scenarios include no-BOM Unicode,
a four-byte codepoint crossing the 64-KiB boundary, Windows-1252 and UTF16 BOM.
The shared neutral-runtime E2E on exp passes 28 cases and 193 checks, with zero
skips; this includes the original 22 cases and 167 checks. Invalid-byte fallback
is compared using the original 64-KiB detector input protocol; it does not claim
that uchardet never misclassifies invalid UTF8. The optional WITH_UCHARDET=OFF
branch records real conditional skips and has been statically reviewed; it has
not received a separate build/run in this increment.

The final native SRT runner passes all 29 stable cases in
`build-gacui/artifacts/srt-final-oracle-repair-srt/gacui-preferences-http-8df8e5497137408c8bd697d346d37a0b`.
It exits normally; the 200-second supervisor reports worker exit zero and no
timeout. The final 300,000-cue cancellation sample is 631 ms; the earlier
433-ms sample is retained separately. Complete file oracles, exact milliseconds,
old-document/draft snapshots and picker adoption generations are checked, with
fixture setup distinguished from native interaction in the dedicated report.
The related final native gates pass ExternalChanges 43, EveryChange 18,
Periodic 12, Backup 14 and General Preferences 13; document operations pass 14.
Integrated neutral-runtime verification passes 28 cases and 193 checks. The
RelWithDebInfo full C++ gate passes 2,843 tests with 23 conditional skips out
of 2,866, with process exit zero and no timeout. All five changed Gac C++ units
have matching static-analysis hashes and no new modernize/performance warnings
in changed hunks.

The separate Gac test-contract repair `eaa1294c9917` checks the five editable
Automation default literals and retains a complete comparison of every other
setting. Its earlier periodic Restore failure is preserved. The first
EveryChange run also remains preserved: a native Preferences click was queued
without another state publication, for an unknown reason. One bounded diagnostic
rerun passes the original 18 assertions with unchanged deadlines and product
code; this is not evidence of a product fix. The final gate records and source
manifest are in `build-gacui/artifacts/srt-final-gates/summary.json` and
`build-gacui/artifacts/srt-final-oracle-source-sha.json`.

### Default style catalog Preferences and shared consumers

The five default style catalog fields are now editable stock choices. Their
candidate list combines the shared disk catalog names, the literal `Default`
and all five configured strings, including empty and missing names. Gac sorts
and deduplicates wide strings to match the current Windows wx string ordering.
Apply retains the current candidate list; reopening Preferences or confirmed
Restore rebuilds it. Pending selections use the existing Apply/OK/Cancel
transaction, and all five restored defaults are the literal `Default`.

The next native New ASS, ordinary SRT Open or accepted external SRT reload
consumes the selected catalog through the existing shared default-file
initialization. Missing and empty catalog names retain the built-in style
without rewriting the option. A catalog without a `Default` definition adds its
other styles while retaining the built-in `Default`. Changing Preferences does
not restyle the current document or consume its drafts. SRT keeps its shared
format save decision and writer; this increment adds no other ordinary Open
formats. See `docs/gacui-default-styles-workflow.md` for the native scenario,
complete document/configuration oracles and reproducible command.

The scenario prepares catalogs through actual native Style Manager transfer,
style editing and color selection. A fixture-only configuration Flush fence
then persists the earlier ColorPicker RAM state before measuring Preferences
Apply. The fence checks the full document and full configuration, allowing only
the previously selected ColorPicker last coordinates and recent-color list.
The subsequent Apply comparison excludes exactly the five catalog leaves and
checks every other configuration value. The initial disabled-choice failure,
the earlier preparation/configuration failures and the corrected three-digit
millisecond-input failure are retained separately. No shared production defect
was established by those setup and typing fixture failures.

The bounded parallel Preferences click diagnosis remains inconclusive. Two
attempts retained the original click, observation and exit assertions and their
finite deadlines. The first was stopped by startup symbol-loading interference;
the second observed native input, command dispatch, Preferences Show and state
publication for all nine show generations, but CDB stopped at the process exit
event and the original five-second exit check failed. The second diagnostic is
therefore a failed runner with no accepted assertions, not a passing gate or a
product fix. The old missing-publication failure was not reproduced, and the
trace lacks per-request correlation. Its actual result and limitations are in
`build-gacui/artifacts/preferences-click-cdb-rva/status.md`; the first attempt
is retained under `build-gacui/artifacts/preferences-click-cdb`.

Periodic recovery verification exposed a separate shared atomic-save failure.
The longer final artifact roots included valid 247- and 248-character targets
whose derived temporary names had 13 additional characters. The Windows stream
could not open that temporary path. Actual failed states reported filesystem
errors; the shorter diagnostic roots had passed because their derived paths
fit below the same boundary. The temporary trace source was restored exactly,
and the post-failure dump scenario completed normally without creating a dump.
Neither diagnostic run is used as the final Periodic acceptance.

The shared repair landed first on exp as `00bc00610a9b` and was integrated into
Gac as `96f8c4631dbf`. It preserves temporary basename, extension, same-directory
placement and close/rename semantics, using the extended absolute Windows path
form only when the temporary path reaches the CRT limit. The test-first actual
staging/Close/whole-byte/ASS-writer/reopen scene
`atomic_ass_save_temporary_path_boundary` fails the inherited implementation and
passes all eight strict checks after the repair. The complete exp neutral run
passes 29 cases and 201 checks, and its full C++ gate passes 2,808 tests with
two conditional skips. UNC and drive-relative handling received source review;
the new dynamic boundary sample uses a local Windows destination.
The final post-shared Gac gates use the closed eight-source manifest in
`build-gacui/artifacts/default-styles-final-gates/post-shared-source-sha.json`.
All seven native scenes passed with normal process exit and unchanged deadlines:
Default Styles 23, Generic Preferences 13, SRT 29, External File 43, Every Change
18, Periodic 12 and Backup 14 assertions. Periodic passed in the original long
`native-periodic` artifact root after the shared repair. The final default-style
large-load cancellation completed in 483 ms for 300,000 events and 21,488,898
bytes. Document operations passed 14 cases, neutral runtime E2E passed 29 cases
and 201 checks, and the full RelWithDebInfo C++ run passed 2,843 tests with 23
conditional skips. Changed-source tidy checks reported no new modernize or
performance warnings. The accepted results, retained failures, source hashes
and bounded click-diagnosis limitations are indexed by `post-shared-summary.json`
in the same artifact directory. The independent final review confirmed the
actual native results, process supervisors, unchanged runner contracts and all
eight current source hashes; the separate click-publication issue remains unknown.

### Shortcut preferences editor and shared-map transactions

The Hotkeys page now supports wx command/chord search, context-grouped rows,
New/Edit/Delete, native keyboard and auxiliary-mouse capture, and the existing
Apply/OK/Cancel/Restore lifecycle. It edits the same shared hotkey instance and
retains unsupported commands, duplicates, legacy profiles and valid empty
configurations. Apply replaces owned snapshot contexts while preserving contexts
introduced outside that snapshot. Confirmed Restore immediately persists the
compiled shared defaults plus existing Gac host defaults and reopens the dialog.

The pinned graphics host's Alt-before-shortcuts ordering is corrected by a
strict build-local patch, with native menu fallback, modal/popup guards and
owner-disposal checks preserved. Vendor sources and shared parsing, persistence
and migration code are unchanged. A stale native Automation-menu test is
corrected independently for the local Lua host introduced in c08da79bb.

The frozen final x64 RelWithDebInfo/Skia build passed the 34-checkpoint continuous
native workflow across six normal-exit processes, including body, grid, audio,
video, modal suppression, Restore, reopen and fresh restart. The final hotkey,
document-ops and complete 15-case media-commands gates passed. Seven inherited
preference/file workflows passed, covering drafts, load cancellation, default
styles, SRT, external changes, autosave and backup. The full C++ suite reported
2866 tests, zero failures and 23 skips. Modified C++ files received clang-tidy
checks with new modernize/performance warnings corrected.

Source provenance, exact scenario IDs, reproducible commands, screenshots,
artifact paths and verification limits are recorded in
[gacui-hotkeys-preferences.md](gacui-hotkeys-preferences.md). The source manifest
is `build-gacui/artifacts/hotkeys-commit-source.json`; the accepted native
workflow is `build-gacui/artifacts/hotkeys-commit-validation/gacui-preferences-http-dee882dee4024227972ad44bf1973562/`.
The older unrelated click-publication issue remains unknown. Commands Bar and
other ordinary-open formats were outside this increment. The later
[Commands Bar port](gacui-commands-bar.md) implements that editor and consumer;
use the [2026-10-20 reconciliation](gacui-probe-progress.md#current-roadmap-reconciliation)
instead of treating this historical scope exclusion as a present absence.
