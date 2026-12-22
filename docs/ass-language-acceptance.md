# ASS verification index

Use the [language contract](ass-language.md) and [style identity rules](ass-style-identity.md) for current behavior. The [archive](ass-archive.md) preserves candidate-specific results and reproduction details. Paths under build directories refer to local evidence. Historical timings do not establish performance changes in the current tree.

**Desktop acceptance (7D) remains blocked.** See the [current checks](#candidate-b3c5d2f3c) and [earlier desktop run](ass-archive.md#ass-desktop-acceptance-20-december-2026). Try the [five-line walkthrough](ass-video-actions-verification.md#try-the-editor-and-video-together) to check completion, navigation, preview cancellation, explicit confirmation and undo.

| Question | Historical record |
| --- | --- |
| Which consumers shared a rule at migration? | [Inventory](ass-archive.md#consumer-migration-baseline) and [ownership audit](ass-archive.md#ass-language-core-ownership-audit) |
| Which inputs and controls were exercised? | [6G candidate](ass-archive.md#ass-language-core-6g-candidate-acceptance), [versioned frames](ass-archive.md#table-3--version-real-frames) and [pixel experiments](ass-renderer-experiments.md) |
| Which Windows interactions were checked? | [Problems](ass-archive.md#ass-problems-verification-on-windows), [completion and navigation](ass-archive.md#ass-completion-and-navigation-verification), [quick fixes and video](ass-archive.md#ass-quick-fixes-and-video-sources-on-windows) |
| Which comparisons were measured or rolled back? | [Paired experiments](ass-archive.md#ass-performance-experiments-20-december-2026) and [earlier measurements](ass-archive.md#earlier-local-measurements) |

## GUI checks, 22 December 2026

Windows x64, Visual Studio 18, RelWithDebInfo. The diagnostic checks in `subs_edit_stc_smoke` distinguish the authored transform from the fields each player applies, and check insertion context and exact selections on damaged text. Both Chinese catalogs passed `msgfmt --check --check-format`.

The STC smoke fixture measured 10,000 copies of S03 with the default targets, replacing the first event with plain text. Before and after retaining complete results, initial dialog construction and scanning took 77.8 and 68.4 ms, respectively. The edit through the queued live list update took 3.4 and 2.7 ms. A manual refresh took 127.9 and 99.6 ms. These single runs exclude timer debounce and use a synthetic idle loop. They do not measure desktop input latency. The navigation, sampled text hover and position eligibility checks passed. The export smoke opened the last detail in a 1,000-row virtual list and compared files for all five presets against direct OutputExport publication with identical settings. All matched byte for byte. Invalid budgets, cancellation, selection changes at confirmation and file choice, and an existing path did not publish. The C++ run reported 3,794 passed and 37 skipped.

### Isolated desktop observations

The Windows Sandbox run used networking off, the five-event [video fixture](ass-video-actions-verification.md), portable settings, and the worktree executable rebuilt after the viewport listener change. The executable identified the parent commit `03ad5ce82` because the inspector edits were still uncommitted. No application errors were reported by the guest event log.

- In Simplified Chinese, F4 opened four results and selected the alignment warning. The next F4 selected the second position. Shift+F4 returned from the moving line. Typing while inspecting invalidated the model and left the editor usable.
- At frame 12 (500 ms), the original sample changed 2,369 pixels against the background. Keeping the anchor produced identical BGR pixels. Adopting the other position moved the sample bounds and reduced the list from four to three. One undo restored four results and selected `\pos(500,300)`.
- A lookup at (240, 80) found six candidates including the transparent line. Both targets ranked Moving first. Go to source selected the full move tag. Alt+F4 returned focus to the invoking source button in the no-video run.
- The modeless window followed jumps to frame 48 (2,000 ms), frame 0 and frame 48 again. A subsequent external seek invalidated the view and disabled sampling. Closing after a jump removed the inspector. Without video it reported static sources and disabled both frame actions.
- With high contrast enabled, Traditional Chinese UI Automation exposed translated controls and a selected-row summary. The export wrote all five events. The dotted warning remained visible in the editor. Several native controls rendered missing-glyph boxes in the guest, so visual Chinese coverage is incomplete.

The first isolated run preceded three review fixes. A fresh offline guest running the post-review executable confirmed the first F4, reverse navigation to line 4, disabled repair for the motion conflict, jumps to frames 48 and 0, and invalidation on an external seek. The guest reported no application errors. New STC cases reproduced an early F4 wrap and an alias shown as unavailable for both players. The video controller can signal a matching seek twice when cache adoption falls back to a new request. The inspector now accepts matching notifications throughout its own synchronous call. This fallback was checked against the controller source. The post-review build passed the STC suite including both regressions. The full run again passed 3,794 tests and skipped 37. Both catalogs passed format checks.

These desktop observations do not establish which jumps hit the cache or force an edit or close precisely between request and presentation. Provider tests cover cached seek replacement, delivered timecodes and sample cancellation. Uncommitted-buffer overlays, font replacement during a jump and detached displays were not independently exercised on the desktop.

## Candidate b3c5d2f3c

Windows x64 RelWithDebInfo, 21 December 2026. The binaries identify production revision `b3c5d2f3c`. The Chinese catalogs were compiled separately from `e5ae86a76`. Evidence paths below are relative to `build-dir/7d/r2/` in the test worktree. The [6G tables](ass-archive.md#table-1--consumers) describe the supported scope. VSFilterMod `lua/*` and `pos/3` remain unknown and read-only.

| Check | Observation | Evidence |
| --- | --- | --- |
| Full C++ suite | The repeat of `test-aegisub` ran `gtest-run` in 318 suites. Of 3,871 tests, 3,854 passed, 17 skipped and none failed. The skips match the previous desktop run by name. | `gtest-serial.log`, `load-at-test.txt` |
| Host and consumers | STC on and off builds succeeded. The off build had no Problems or source search command, saved a native edit and exited normally in offline Windows Sandbox. | `builds.txt`, `host.log`, `off.log`, `off-host.log` |
| API and editor | All 13 named CTests passed on a private desktop, including 27 STC checks. The link audit exited 0 and all six scene-cache checks passed separately. | `suite2/registered.log`, `suite2/ctest.log`, `audit.log`, `scene.log` |
| Operations | All eight Motion Apply cases passed in offline Windows Sandbox with the native editor in the STC build, including second-file and style rebinding, native input, commit, undo and exit 0. | `motion2/results.json` |
| Macro and target forms | 35 cases and 245 checks passed, including reset completion, save/reopen and single undo. Each of 16 roots contained 110 forms, 314 frame records and 48 documents. All negative controls were rejected. | `artifacts/6g-macro1/`, `frames.patch`, `verify.log` |
| Loaded renderers | Four fresh restore runs each for pinterf 3.2.0.810 and VSFilterMod 2.5.2.7, each paired with libass 0.17.5. The form and frame tables matched byte for byte across repeats for each configuration and backend. | `modules.txt`, `restore-*.log`, `6g-restore-*/`, `exits.txt` |
| Localization | Both catalogs passed `msgfmt --check --check-format`. Verified 283 message keys in each compiled catalog. The five-line fixture returned four localized results in each UI Automation tree. Several controls showed boxes in place of Chinese glyphs, so the visual check failed. | `all-checked.json`, `zh_CN-uia.txt`, `zh_TW-uia.txt`, `screenshots/007-final-CN.png`, `screenshots/008-final-TW.png` |

The first private desktop launcher exited before starting CTest. The system PowerShell run completed all 13 tests, then stopped during the audit step. The two standalone checks above ran directly. All eight private desktop Motion attempts stopped at canvas discovery (`motion/results.json`). The separate guest run exercised the full workflow.

The first `test-aegisub` run under concurrent load executed 3,871 tests in 318 suites. It passed 3,849 and skipped the same 17 cases as the previous desktop run. Five failed (`gtest.log`). The two perspective wall times exceeded 8 ms, the directory watcher delivered a duplicate notification and reported an unavailable retry, and the RAM audio cache reported zero decoded samples at its deadline. All five passed on the full rerun. Other compilations were still active at its start. The cause of each failure remains open.

The clang-tidy review covers the 31 C++ files changed since `8787f89e5`. The compilation database lacked five entries. Four used matching host flags, and the STC test used its recorded smoke command. After `ass_semantics.cpp` timed out in the parallel pass, all four outstanding files completed serially with exit code 0. The 31 logs contain no errors. Deduplicating diagnostics on lines changed between `8787f89e5` and `b3c5d2f3c` by file, line and check yielded 441 readability warnings and one `performance-unnecessary-value-param` warning on the [sample queue caller token](../src/video_subtitle_sample_queue.h#L24). See `tidy/`, `tidy-serial/status.txt` and `changed-warnings-final.txt`. Both cancellation tests passed.

The uninterrupted keyboard and mouse workflows, style/video round trips, target and fallback combinations, IME, screen reader, high contrast, detached video and cancellation races still lack full desktop evidence. Visible latency, hover tails and working set after closing a document remain unmeasured on this build. The backend timings below cover different operations.

## Fresh verification ledger

The [6G ledger](ass-archive.md#fresh-verification-ledger) identifies the 13 CTest entries, unit-test skips and build configuration. Check the candidate and environment before comparing runs.

See the [second review](ass-archive.md#second-ass-review-21-december-2026) for planning, diagnostics and snapshot measurements. See the [21 December review measurements](ass-archive.md#ass-review-measurements-21-december-2026) for paired core timings and the independent source window check.

## Evidence replay

Follow the [saved evidence procedure](ass-archive.md#evidence-replay) and [later replay](ass-archive.md#independent-replay). A replay checks saved artifacts. Record fresh application and renderer runs separately.
