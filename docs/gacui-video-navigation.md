# VIDEO-03 Keyframe and Subtitle-Boundary Navigation

## Scope and status

This increment connects the four shared navigation commands to the GacUI
workspace dispatcher:

- `video/frame/prev/keyframe`
- `video/frame/next/keyframe`
- `video/frame/prev/boundary`
- `video/frame/next/boundary`

That increment did not implement `video/focus_seek`. Its focus toggle was a separate
missing command; the new candidate is documented in [slider focus](gacui-video-focus.md). The implementation and focused acceptance recorded below apply
to the then-uncommitted candidate based on `e1764a000`.

Current status: committed as `7046386a6` and merged in `318324c18`; the new
merged-binary media suite passed. See the [four-task integration record](gacui-four-task-integration.md)
for the actual post-merge configuration, evidence and remaining limits.

The four command scenarios have authorized Windows GUI smoke acceptance. This
does not establish acceptance of the separately implemented seek-focus command.

## Keyframe contract

Both directions use `video_navigation_ops::ComputePreviousKeyframe` and
`ComputeNextKeyframe` against the adopted keyframe map. Gac uses the current
`VideoSessionSnapshot::requested_frame`; it has no wx inspection-step anchor or
in-flight inspection-step state. The command seeks through `VideoWindow::Seek`,
which preserves an active Gac playback range when the target remains in range.
These commands do not use `StepVideo` and do not start step audio, regardless
of the `Audio/Plays When Stepping Video` option.

The shared helper defines the boundary cases: next chooses the first keyframe
strictly after the current frame, falling back to the last frame if none exists;
previous chooses the preceding keyframe, choosing frame zero for an empty map.
If the current frame is itself a keyframe, previous moves to the earlier entry
when one exists. For example, at frame 0 with keyframes `{2, 5}`, previous
chooses frame 2, matching the shared helper's lower-bound rule.

## Subtitle-boundary contract

Both directions reuse `video_navigation_ops::PlanNextBoundaryJump` and
`PlanPreviousBoundaryJump`. Active subtitle start and end are the raw
`GetMillisecond()` values converted with the adopted timecodes: start uses
`agi::vfr::START`, end uses `agi::vfr::END`. Comparisons are strict, so a frame
exactly on an active boundary proceeds to the next boundary or neighboring
subtitle.

Next navigation checks the active start, then active end, then the next source
event's start. Previous navigation checks active end, then active start, then
the previous source event's end. Neighbor lookup follows `AssFile::Events`
source order, including comments and rows hidden by folding; it does not use the
visible grid projection. At a neighboring subtitle, selection changes to that
source row before the explicit boundary seek. Gac uses
`SubtitleDocument::ApplyVisualSelection` and
`EditorWindow::RefreshAfterVideoAlignment(true)` so the selected row is revealed
and the editor projection follows it. Navigation is guarded while the editor
cannot navigate selection, including when a timing/body draft or uncommitted
input would be retired by selection change.

Gac supplies exact millisecond subtitle values through `GetMillisecond()`;
these are not rounded through wx's implicit `agi::Time` to integer conversion
before VFR frame mapping.

Changing the active row invokes Gac's existing subtitle-sync behavior. With
`Video/Subtitle Sync` enabled, that callback stops coordinated playback and
seeks the new row's start; the command then seeks the planned neighboring
boundary. With subtitle sync disabled, the existing playback range remains
active if the target is before its end; Gac's existing seek behavior stops
playback when the target is at or beyond that end. Same-row boundary seeks also
use the normal Gac seek path and preserve playback when the target remains in
the active range.

## Focused smoke coverage

The media-command smoke source and runner register these exact scenarios:

- `MediaVideoKeyframeCommandsSeekStrictNeighborsWithoutStepAudio`
- `MediaVideoBoundaryCommandsUseSourceOrderAndTimeModes`
- `MediaVideoNavigationCommandsPreservePlaybackRanges`
- `MediaVideoNavigationCommandsRespectDraftAndSourceGuards`

The authored cases cover CFR/VFR timecodes, strict keyframe neighbors and empty
maps, no-op endpoints, source-order navigation through a folded comment, raw
subtitle timing, selection/reveal order, unchanged subtitle content/history,
playback range behavior with subtitle sync enabled and disabled, and refusal to
change selection while drafts or source guards are active.

## Acceptance record

The authorized GUI CTest `gacui_media_commands_smoke` passed once with exit code
0. Its complete ordered output contained 29 passing scenarios, including all
four VIDEO-03 markers above. A separate playback CTest passed once with exit
code 0. The full unit suite reported 2,778 passed, 50 skipped, and 0 failed
(2,828 cases in 280 suites). All eight `video_navigation_ops` unit cases passed.
The unit run used the wx host, with Gac host and Skia disabled. Its 50 skips
were 11 Skia-off, 1 Unix-only, 17 xyVSFilter, 13 Lsmas, 3 AviSynth, 4 libass
and 1 libplacebo cases; they do not establish those optional runtime paths. The
Gac GUI scenario used its own libass runtime.

The final GUI pass was the one user-authorized run beyond the initial three-run
limit. Earlier outcomes remain part of the evidence:

1. The first run's local media-state wait exceeded its deadline after its
   staging directory omitted `runtimes/ass.dll`; the process exited 1 and the
   supervisor recorded `timed_out=false`. This was not a process-timeout event.
2. The valid red baseline failed the new command-existence check because the
   next-keyframe command was absent. It did not dynamically execute all four
   new navigation scenarios.
3. The first candidate run stopped after three legacy scenarios because its
   fixture used an empty hotkey map, which has no default shortcuts. The test
   setup was corrected to load the real `EditorHotkeyDefaults` map and perform
   the full scan; product behavior was not changed to accommodate the fixture.
4. The authorized final run passed as recorded above.

The test harnesses used for the red baseline and final green were not identical:
the later candidate included test-side designated-initializer cleanup and the
real hotkey-default setup with four command scans. The command, frame and timing
expectations remained unchanged. The red run is evidence that the missing
command was detected; only the authorized green run establishes the complete
scenario results stated above.

There were no automatic retries and no extended timeouts. The runner's 120
second process timeout, CTest's 135 second timeout, and each new scenario's
15 second total deadline remained in force. Original logs and failure records
are retained. The independent changed-source clang-tidy runs exited 0; they
reported zero new `modernize-*` or `performance-*` diagnostics. Existing header
and readability diagnostics remain, including 22 changed-line diagnostics.
The full-suite XML filename argument was malformed by the original command;
its valid report was copied to `unit-full.xml` without changing results or
rerunning the suite.

The retained navigation traces contain 118 rows (59 before/drawn pairs); each
drawn row matched its expected, requested, displayed and drawn frame plus the
upload/drawn revision, with zero mismatches. The playback trace contains six
rows with exact sample ranges ending at sample 280 and zero mismatches. The
guard trace records six owner/source stages where all four commands were
consumed; draft and missing-active-row checks are asserted by their scenario
marker rather than represented as additional trace rows. The final runtime
review receipt records that the scenario output matched the executed binary;
no GUI process remained after the run.

Evidence is relative to the candidate worktree:

- `build-dir/artifacts/video03/authorized-green-junit.xml`
- `build-dir/artifacts/video03/authorized-green-run-result.json`
- `build-dir/artifacts/video03/authorized-candidate-source.patch`
- `build-dir/artifacts/video03/authorized-candidate-identity.json`
- `build-dir/artifacts/video03/playback-junit.xml`
- `build-dir/artifacts/video03/unit-summary.json`
- `build-dir/artifacts/video03/unit-full.xml`
- `build-dir/artifacts/video03/tidy-changed-lines-final.json`
- `build-dir/artifacts/gacui-media-commands-4146b79e2e2346a2bddce214e532edab/`
  contains the three navigation traces.

Acceptance is scoped to the owned Windows GUI/media fixture and the current
candidate. It does not cover burst or unsettled key input, physical audio/video
devices, other real providers, other platforms, alternate DPI configurations,
or UI Automation. This was pre-merge candidate acceptance; the separately run
[merged-binary verification](gacui-four-task-integration.md) does not rewrite
these historical results or expand their coverage.
