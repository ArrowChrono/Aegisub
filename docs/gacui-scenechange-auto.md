# Automatic SceneChange on video open

## Accepted behavior

The production workspace schedules one automatic reuse-cache attempt after an
eligible video source is accepted. A valid cache is adopted silently; a missing
or invalid cache uses the existing stock Yes/No question and owned cancellable
session job. Unsupported providers settle without a question or scan. The
existing passive XML progress view is reused; there is no second worker or
automatic-only dialog implementation.

The scheduled intent captures source generation and keyframe-owner revision.
Source retirement, a manual keyframe change, or a manual generation attempt
supersedes unstarted automatic work. Running work retains the session's source,
revision, cancellation and staged-publication guards. A new video intentionally
resets the previous video's manual keyframes, as wx does.

Pending associated timelines wait for source acceptance, automatic settlement,
modal-editor completion and any in-progress linked-file load. Ask No retains the
automatic result; Ask Yes and Always apply linked keyframes afterwards. Never
only controls linked files, not the missing SceneChange cache question. Ordinary
video reopen does not reapply unchanged document links. Modal owner enable events
post a lifetime-guarded retry after editor completion rather than polling.

## Real native acceptance

Producer: `tests/smoke/run-gacui-windows-automation-smoke.ps1`, HTTP scenario
`scenechange-auto`, with `-CaptureDialogs` and an explicit `-SceneChangeVideo`.
Optional CTest registration is `gacui_scenechange_auto_http_smoke`; it requires
automation trial and a configured representative media fixture. The worker,
scene and individual requests have finite deadlines.

Accepted artifact:
`build-gacui/artifacts/gacui-automation-scenechange-auto-http-f1cc35859f1d4fb2a2dca37780582c53`.
The actual LsmasNative/WWXD source is 10000 frames at 25fps. Its independently
expected generated cuts are exactly `0,500,...,9500`; manual/linked cuts are
`0,2,7,15,31,63`, with exact 40ms-per-frame audio projections.

The scene covers unsupported Dummy, missing-cache No, real generation Yes,
silent close/reopen cache adoption, invalid-cache removal before prompting,
restored cache adoption, actual native manual keyframe Open, linked Ask No/Yes,
Always, Never and unchanged-document reopen. A late actual LoadKeyframes call
through an owned progress-window boundary probe cancels a second real scan at
nonzero progress and retains the manual vector with no cache/staging publication.
That probe is explicitly not native menu coverage during a modal progress view.

`scenechange-auto-critical-results.json` records outcomes `1,3,4,1,4`, exactly
two actual scanner events, complete vectors, retained subtitle owner/draft and
zero staging files. `result.json` reports pass and normal exit. Desktop metadata
confirms an inactive owned desktop, no global input and no real clipboard use.
Existing runtime hardlinks and representative media are reused.

All six current original BMP compositions received primary visual review;
`root-visual-review.json` records acceptance and limits separately from producer
results. Confirmation text/buttons and progress text/bar/percentage fit; Cancel
is narrow and centered. The stock linked-files question expands for its long
resolved fixture path. These captures do not prove full-screen positioning.

Earlier failed artifacts remain failures: runner dispatch selected a different
scene; linked Open initially assumed the unsaved question preceded the file
picker; Always observed retained preacceptance keys; the late relative-path
probe was compared with a different absolute picker path. Final checks follow
actual file-picker-then-discard ordering, require the accepted source generation,
and compare the exact path supplied by each operation. Assertions and timeout
bounds were not relaxed.

## Final regression and production checks

The affected runtime and eleven native smoke suites build in RelWithDebInfo.
Playback, Media Commands, Workspace, Video Session and Video default/compatibility
pass in `build-gacui/scenechange-auto-final-native-ctest.log`. Workflow and Seek
pass in `scenechange-auto-final-fixture-ctest.log`; Timing passes in
`scenechange-auto-final-timing-ctest.log`. The unrelated three fixtures explicitly
disable automatic prompting to preserve their own controlled scenarios; the
dedicated automatic HTTP producer leaves it enabled.

Audio and Color Picker also build and pass after the production configuration
is restored, in `build-gacui/scenechange-auto-final-audio-color-build.log` and
`scenechange-auto-final-audio-color-ctest.log`.

Initial native failures are retained. The independent timing scenario had a
stale assumption after `fd4588cd48`: video close intentionally retains effective
timecodes. Its separate correction asserts retained Frame mode, then actually
closes timecodes before the unchanged exact fallback assertions.

Fresh manual SceneChange, Timeline, Timeline Links and Media Recent HTTP runs
all pass with normal exit; all seventeen regression originals received primary
review with separate `root-visual-review.json` records:

- `build-gacui/artifacts/gacui-automation-scenechange-http-025541fcde844a599e94222fb8683ed6`
- `build-gacui/artifacts/gacui-automation-timeline-http-6f4db297ec664f13899f8af7c2c318a0`
- `build-gacui/artifacts/gacui-automation-timeline-links-http-c5395bb1b8564950b6d355ce59773fe5`
- `build-gacui/artifacts/gacui-automation-media-recent-http-bdb3dc445794496d8f36e0c85a135f05`

wx Aegisub and test-aegisub build successfully after adapting the imported helper
name to the extracted classifier. The initial import compile failure remains
in `build-dir/scenechange-auto-final-cpp-wx-build.log`; the corrected build uses
`scenechange-auto-final-cpp-wx-build-retry.log`. A fresh complete C++ run with
180-second total cap reports 2829 cases, 2806 passes, 23 conditional skips and
zero failures in `build-dir/scenechange-auto-final-cpp-test.log` and
`scenechange-auto-final-cpp-results.xml`.

All changed C++ units complete clang-tidy against the separate database; final
logs use `build-tidy/scenechange-auto-final-*.log`, plus
`scenechange-auto-import-project.log`. Changed-line modernize/performance review
finds no new warnings. Production automation is restored OFF and AegisubGac
builds successfully; final logs are
`build-gacui/scenechange-auto-production-configure.log` and
`build-gacui/scenechange-auto-production-build.log`.

## Shared repair and coverage limits

The exp-first backend-preference ownership fix is imported separately from
`16d2db1db5642065dde215a07ecad88530c76014`. It checks external ownership before
cache adoption; the Gac branch uses the extracted `scenechange::cache::IsCachePath`
classifier with unchanged semantics. The original exp artifact covers native
Preferences Apply for manual and ASS-linked references plus cache-only transitions.

Gac currently has no editable SceneChange backend preference/reload subscription;
this work does not claim to add one. Independent production-flow review covers
modal-close ordering and queued manual-generation supersession, but this HTTP
scene does not dynamically execute owner destruction inside stock modal loops
or manual-generation decline before the automatic callback. Existing session
coverage is not substituted for those UI scenarios. Other-platform/feature-off
builds, every backend/media format, active lock/unlock and all-DPI/cross-monitor
matrices are not claimed.
