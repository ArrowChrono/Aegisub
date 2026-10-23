# Video slider focus toggle

## Contract

`video/focus_seek` toggles between the visible video slider and the control that
held focus immediately before the command moved it to the slider. It is a
non-repeating workspace command and uses the existing hotkey dispatcher. Manual
focus changes replace the next remembered return target; a toggle never seeks,
starts playback, commits subtitle drafts, or changes subtitle history.

The remembered control is borrowed, with GacUI's public `GuiDisposedFlag` guarding
its lifetime. Restoration obtains the control's current focusable composition,
not a saved composition pointer, and checks the original owned window, current
host, enabled state, and full visible composition parent chain. A destroyed,
hidden, disabled, or reparented target makes the return a no-op and clears the
record. There is no fallback focus target.

A detached slider activates its actual native host before receiving focus. A
valid return to the main workspace activates that host again. Dock/detach,
explicit video hiding, video close, host destruction, and adapter destruction
clear the remembered target. Hidden video is disabled rather than implicitly
revealed. Modal dialogs and pending modal completion use the existing command
authority gate; source opening, keyframe jobs, and unavailable video also disable
the command.

This is GacUI frontend integration, not a change to the wx command, GacUI vendor,
playback clock, continuous seeking, or visual-tools behavior.

## Verification

The focused scenario is
`MediaVideoSeekFocusTogglesPreviousControlAcrossOwnedHostsAndGuards` in
`gacui_media_commands_smoke`. It covers editor/grid/timing return targets, native
hotkey dispatch, repeat consumption, manual refocusing, hidden/destroyed return
targets, hide/show, rehosting, two-window restoration, modal and deferred
completion, pending source replacement, and no-source disabling. Its
`video-seek-focus.tsv` evidence records actual focused composition equality and
command state with displayed frame and subtitle revision invariants.

The tests were authored before implementation. The candidate based on `a9c003dff`
passed its first authorized Windows GUI run: 37 ordered PASS markers (35 existing,
the focus case, and the time-hint case), followed by `STATUS passed`. CTest exited
0 in 51.51 seconds; the supervisor reported worker exit 0, no timeout, an isolated
desktop, and no global input. All 19 focus evidence rows matched their expected
actual composition. No owned GUI process remained. This consumed one of the
three authorized attempts; no second run was performed.

The same Windows x64 RelWithDebInfo candidate built `AegisubGac`,
`gacui-media-commands-smoke`, and `gtest-run`. The complete C++ console suite
reported 2,809 passed, 29 skipped, and no failures (2,838 cases in 281 suites),
with a parsed XML report. The skipped cases cover 11 disabled Skia drawing,
3 AviSynth audio, 13 Lsmas, 1 platform-specific native-library, and 1 libplacebo
runtime case; they do not establish those optional paths. GacUI and wx hosts,
tests, smoke tests, CSRI, and GacUI Skia audio were enabled; automation trial,
legacy wx Skia paths, and plugin bridge were disabled.

All four changed C++ translation units completed full-config clang-tidy using a
separate compile database and this candidate's generated headers. There were no
primary-owned or changed-line modernize/performance diagnostics; existing header
and readability diagnostics remain. This is not a whole-project warning-clean
claim. The first two configure attempts failed on missing libass and RagBag
header locations; both logs are retained before the successful explicit include
configuration. No native failure was discarded or retried.

Evidence is retained under `build-dir/artifacts/video-focus/` (build, full-suite
XML, full static logs, candidate identities, JUnit, and audit), and
`build-dir/artifacts/gacui-media-commands-d1c6bb41d80e4c07aca5674ad1a75408/`
(actual results, focus/style TSVs, screenshots, and supervisor record). An initial
audit-only PowerShell null count was corrected using XML node counting; the
original summary and unchanged JUnit are both retained.

This acceptance is for the isolated candidate, not subsequent merged combinations.
Other platforms, physical keyboard input, UI Automation, and alternate DPI remain
unverified. No historical media-command result is substituted for this run.
