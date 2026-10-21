# Current-video subtitle intake (FILE-03)

## Consumer and ownership

`subtitle/open/video` is the File-menu consumer for text subtitles in the
currently loaded Matroska video. It is not a file picker and not the secondary
subtitle/bitmap overlay workflow. Video open caches the shared text-track
availability probe in its opened-video summary on the existing background worker;
menu refresh does not rescan the container. No video, opening video or no cached
text-track availability disables the command. The editor's existing busy/modal
and replacement gates still apply.

The command owns the accepted source path, source generation and open revision.
Its guard borrows the VideoWindow only while the command owner's weak lifetime
remains valid. It is checked before and after the dirty-decision modal and again
before backup, adoption or MRU publication. Closing, reopening the same path or
starting even a later cancelled video-open attempt invalidates the old source
request. Dropping a stale result must retain the current subtitle owner, draft
and history, not run a metadata refresh as if adoption had succeeded.

The shared SubtitleLoader still owns format settings, track choice and the
background extraction runner. Matroska skips file-charset detection; embedded
ASS metadata is retained, whereas UTF8 tracks use the captured SRT-default seed.
Cancelling dirty replacement or track selection is not adoption. The container
is read-only for subtitle save: explicit ASS conversion retains its complete
source bytes and does not invent a writer backup for the original video.

## Shared adoption policy

The former external-reload callback is generalized to one typed adoption owner,
not supplemented with another loader or a global configuration override:

| Consumer | Subtitle UI | Media policy |
| --- | --- | --- |
| Ordinary Open/Recent/startup | Fresh | Existing linked-file policy |
| External reload | Restore previous UI | Preserve current media |
| Current-video subtitles | Fresh | Preserve current media |

Current-video intake matches the shared wx `LoadSubtitles(video, "binary",
false)` intent. With automatic linked-file loading Always, an embedded subtitle
file can have empty or conflicting media references; adopting it must not unload
the video/audio, display an associated-files question or seek to its active line.
The workspace's existing RAII preservation boundary and Discord replacement
preservation implement this policy. Ordinary Open must still honor the actual
user linked-file preference; external reload must retain its UI-restoration
behavior.

## Predeclared acceptance

The protocol in `build-gacui/artifacts/file03-remaining/` declares three complete
final FILE-03 native attempts, separate from the three already used TEXT native
attempts, and shares the remaining six of eight directed CTest cycles and one
of two complete C++ runs. Each native attempt is one 600-second worker run,
610-second supervisor and 625-second CTest, without resetting the scenario
clock. Failures and raw artifacts are retained.

The component sequence was authored before implementation. It distinguishes
availability, dirty and track cancellation, successful media-preserving fresh
adoption, stale close/same-path reopen/cancelled open attempt, external reload
and ordinary linked-media behavior. The native composition joins explicit TXT,
MicroDVD, ASS and SRT with real audio and a playable two-subtitle-track video in
a shared profile, then conversion, Recent and two startup consumers across
three normal GUI processes. It uses Always during the core preservation cases,
actual nonzero video position and Subtitle Sync enabled; only afterward does a
real Preferences interaction select Never for the ordinary intake phases.

The playable fixture retains all subtitle codec-private and packet payloads from
its documented source, with a 64-by-48, 25-FPS, 12-second video stream. It is not
the subtitle-only Matroska fixture masquerading as a video decoder test.

### Retained component failure and preflight correction

Directed cycle 3 passed editor, workspace, progress and Style Manager but failed
media commands before the new workflow at its old XML inventory recorder. The
new command is a File leaf; the recorder visited only Audio/Video/View/Help/
Timing. Its raw TSV contains 81 unique commands, zero duplicates, and exactly
one missing member of the 82-command map: subtitle/open/video. The test-only
repair visits File's actual media-bound leaves as well, without replacing the
whole-map/duplicate/state assertions or claiming File editor/Recent coverage.
Raw failure `24717768c20b4515b8eb3cba8f4cd4a2` remains retained.

Directed cycle 4 then passed all 24 media cases and STATUS passed, including all
nine current-video/policy cases, in raw run
`772c3b537a1c4b1392b95acf18facdee`. The previous cycle's other four suites
were green on the same production source. Both trial and nontrial builds passed;
all six changed C++ translation units received clang-tidy with no new local
modernize/performance warning. Complete C++ run 2 passed 2925 of 2947
executed tests, with 22 existing optional renderer skips. The earlier complete
run and every failed cycle remain retained; none was relabelled as a pass.

Before any final native launch, independent source review rejected a proposed
oracle requiring renderer construction revision to advance. Renderer reuse is
legal: PrepareRenderer can retain the provider while ApplySubtitles generates a
new current frame. The corrected scene requires newer accepted frame, upload
and drawn revisions with the same source/frame and actual owned host, while
allowing unchanged renderer identity. Offline checks accept that distinction
and reject 55 report corruptions plus 13 source/frame/draw corruptions. These
are preflight evidence, not another native run or proof of backend behavior.
### Final native attempt 1 retained

Run `d07d33bcac154d1884547b1decc4a481` passed the first seven cases,
including real FFV1 video open, blank audio, both cancellation paths, exact ASS
and UTF8 adoption, source-preserving conversion and actual new-frame draws at
frame 75 with linked loading Always and subtitle sync enabled. Renderer identity
legitimately remained 1 while accepted frame revisions advanced 6 to 7 for ASS
and 8 to 9 for UTF8; upload/draw advanced 16 to 17 and 18 to 19 respectively.
This is useful partial evidence, **not a passing complete CTest**.

The original CTest exit is 8: the later Preferences transition used a shared
visual-workflow helper bound to Alt+O, whereas this scene deliberately seeded
app/options to Ctrl+Shift+P. The dot-sourced helper override was the cause;
retained Controls shows no Preferences window or popup after the wrong input.
The scoped scene must invoke its own actual seeded shortcut and then reuse the
existing Preferences geometry/readiness barrier. No production change or
larger timeout is needed. All source, Controls, images and failure stacks remain
in the original entry-file03-composition run directory.
## Final revision-bound acceptance

The second complete `gacui_entry_file03_composition_http_smoke` passed CTest
exit 0 in 60.59 seconds, raw run `f61827354b42460c8d0a4d0035d46918`.
Worker and supervisor passed with no timeout, nine exact cases, three distinct
zero-exit GUI processes and one three-request normal UIA lifecycle. The report
contains five current-video menu inputs, four explicit charset choices/pickers,
one TXT options stage, one FPS choice, five track choices, four extraction-job
receipts, five media-preservation receipts, four original-byte backups, two
ordinary startup operands and the exact owned Preferences input receipt.

The real General popup was captured with Never/Always/Ask in order, then Never
was accepted for ordinary Recent and restart phases. The core current-video
cases had already passed under Always with subtitle sync and frame 75. ASS and
UTF8 require a newer accepted frame plus newer matching upload/draw revisions,
not merely a completed decoder or reusable renderer. Root inspection covered
the actual native captures, independent content, policy popup and final restart
continuation. Original container bytes and all shared TXT defaults survive the
three normal process lifetimes; no charset override is persisted.

### Bounded-run ledger

| Run family | Used / declared | Original outcomes |
| --- | --- | --- |
| Existing-API preimplementation red | 1 separate | Expected TXT rejection; build 0, CTest 8 |
| Directed postimplementation cycles | 4 / 8 | 1 failed stale unsupported-TXT oracle; 2 editor pass; 3 failed media File inventory; 4 media pass; unaffected suites passed on final product |
| Complete C++ | 2 / 2 | Both exit 0, each 2947 ran / 2925 passed / 22 existing optional skips |
| TEXT native | 3 / 3 | Two retained harness failures, then complete eight-case pass |
| Final FILE-03 native | 2 / 3 | One retained shortcut mismatch, then complete nine-case pass |

No count was reset, no failed scene removed and no additional run requested.
Protocol, original exit codes/JUnit, full build/tidy/CTest logs, exact source
patches and limited binary/result bindings remain under
`build-gacui/artifacts/file03-remaining/`. All complete native raw artifacts are
under `build-gacui-preferences-validation/artifacts/entry-text-charset/` and
`artifacts/entry-file03-composition/` within that same build tree. Fixture
provenance and full eight-packet comparison are under
`build-dir/artifacts/file03-fixture-generation/`; the old failed 81-of-82 media
inventory receipt remains under `build-dir/artifacts/file03-tests/`.

```powershell
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo `
  -R '^gacui_entry_file03_composition_http_smoke$' --no-tests=error --output-on-failure
```

FILE-03's supported consumer capabilities are complete. Evidence is Windows
RelWithDebInfo, Automation trial, isolated inactive desktop, OpenGL and 120 DPI.
There is no claim of runtime certification for every encoding, native SSA,
bitmap-only Matroska, legacy Matroska backend, non-English native locale,
default-profile runtime, Discord side effects or Linux/macOS. Component video
uses an injected provider; this final scene separately covers the real playable
FFV1 fixture. Matroska header scanning still has no bounded cancellation latency;
the existing general SRT-default worker snapshot limitation remains separately
tracked rather than being presented as fixed by this consumer integration.
