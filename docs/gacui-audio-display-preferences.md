# GacUI audio display preferences

Preferences → Audio uses the existing persisted keys and transaction for cursor
scroll locking, boundary thickness (1–5 logical pixels), inactive-line display,
commented inactive lines, and cursor time. Apply changes the current renderer
without closing; OK applies and closes; Cancel discards unapplied edits.
Confirmed Restore writes defaults immediately, so a later Cancel retains them.

## Existing wx behavior and GacUI consumers

Playback follows `Audio/Lock Scroll on Cursor`, independently of active-line
`Audio/Auto/Scroll`. The playback cursor keeps approximately a twentieth of the
viewport as its edge margin. Manual scrolling is retained with locking disabled;
with locking enabled the next playback tick brings an out-of-view cursor back.
Dragging temporarily suspends viewport following; a middle-button seek also
keeps its interaction cursor stable until release.

`Audio/Line Boundaries Thickness` applies to current, selected and inactive
start/end boundaries. The Skia surface converts logical thickness to device
pixels using its horizontal scale, independently of the timeline zoom. The
Direct2D fallback consumes the same option and context ranges.

`Audio/Inactive Lines Display Mode` keeps the wx values: 0 hides unselected
inactive lines; 1 shows the preceding eligible line; 2 shows preceding and next
eligible lines; 3 shows all eligible lines. Neighboring lines are modes 1/2,
not a separate persisted switch. `Audio/Display/Draw/Inactive Comments` controls
eligibility of comments. Selected non-active lines remain visible in mode 0.
The workspace regenerates ranges on active-row, document, selection and timing
draft changes. Skia partitions overlapping ranges with wx priority
Normal < Inactive < Selected < Primary; the primary and selected draft ranges
come from the existing editor timing state without committing the document.

`Audio/Display/Draw/Cursor Time` controls the mouse cursor label, including its
immediate redraw on Apply. Mouse leave removes the cursor; playback uses a
cursor without a time label. Both renderers use `agi::Time::GetAssFormatted()`
(`h:mm:ss.cc`), matching wx. The existing `Cursor Time Format` configuration
entry has no consumer and this round adds no format selector.

The earlier Gac implementation used `Audio/Auto/Scroll` for playback following
in dd245b37a. That commit also added context markers without configured width;
10848684e created Skia cursor frames with an empty label. This round connects
those consumers to their existing options rather than introducing new rendering
infrastructure. wx consumers are `AudioDisplay::OnPlaybackPosition`, dialogue
timing pens, and `AudioDisplay::SetTrackCursor`.

## Reproduce native E2E

From the repository root, with the existing RelWithDebInfo Skia-enabled build:

```powershell
cmake --build build-gacui --config RelWithDebInfo --target AegisubGac gacui-preferences-http-smoke --parallel
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/audio-display-preferences `
  -AudioDisplay -Port 8938
```

The bounded native scenario generates real eight-second PCM audio and six
subtitle events with overlaps and comments. It exercises Preferences transactions,
fresh processes, active-row changes, multiselection and timing drafts, waveform
and spectrum zooms, mouse cursor labels and manual scrolling during real playback.
Artifacts retain exact HTTP states, configuration diffs, generated media,
renderer BMP captures, Skia RGBA captures and boundary-pixel measurements.
Playback JSONL records cursor samples and viewport bounds. Passing acceptance
requires the structured result and normal exit, not compilation alone.

## Acceptance

The accepted native run passes 46 named assertions in 80.962 seconds, across fresh processes with normal exits. Its report is `build-gacui/artifacts/audio-display-preferences/gacui-preferences-http-17aefa3a8eba4d64bf8349969e2ac017/result.json`. Earlier failed setup/oracle runs remain alongside it. Actual waveform, spectrum and mouse-label PNGs were rendered from the retained Skia RGBA captures; the native Preferences image verifies the editable controls.

At 125% scale, thickness 3 produces four device pixels and thickness 5 produces six. The six Fit/In/Out waveform/spectrum scenes compare the frame widths and actual isolated marker pixels. A separate selected/primary draft scene checks all four actual markers and captures the final composition.

The unlocked playback case records manual and final viewport [5000,7000] ms while the cursor reaches 1450.042 ms. The locked case records manual viewport [1425,1925] ms, then follows to [1335,1835] ms with cursor at 1382.021 ms. Native input records and per-tick JSONL retain the transitions.

Both complete C++ suites ran via the canonical `test-aegisub` target in RelWithDebInfo: exp 2810 cases, 2808 passed and two conditional skips; Gac 2866 cases, 2843 passed and 23 conditional skips, zero failures and normal exit. The changed audio consumer, Preferences and fixture C++ files complete static analysis without errors or new modernize/performance diagnostics. The dedicated database under `build-tidy/audio-display-current` is derived from each actual Visual Studio target's RelWithDebInfo compile settings; it is not a direct CMake export. Existing build configuration is retained.


The existing generic Preferences regression passes 13 scenes with normal exit in `build-gacui/artifacts/audio-display-preferences-regression/gacui-preferences-http-a51889a4046e43cea817f9db3eeed5ec/result.json`. The directly related real-audio playback Preferences regression passes 50 scenes with normal exit in `build-gacui/artifacts/audio-display-playback-regression/gacui-preferences-http-ae9d06393e2544b88b6275eed20142ef/result.json`.

## Audio Colors

The six marker-color and scheme controls are documented separately in
[Audio Colors preferences](gacui-audio-colors-preferences.md). They reuse this
view's existing render consumers and do not create another audio pipeline.
