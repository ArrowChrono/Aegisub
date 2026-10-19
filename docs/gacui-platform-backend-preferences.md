# GacUI platform/backend Preferences

## Baseline and scope

This topic starts at `979793cccf23d01be2491f5fbe9bd92ec39849ec` on an
independent `agent/gac-platform-backend-preferences` branch. That baseline
already includes native video-slider keyframes (`469876d01`) and the audio
overlay-font consumers (`979793ccc`). Historical acceptance files are not
new acceptance evidence for this topic.

The implementation connects **Audio > Use Skia Audio Display (restart
required)** to its existing shared `Audio/Display/Skia/Enabled` option.
`AudioWindow` samples the option once at construction, in addition to the
GacUI build capability and the explicit `AudioDisplayBackend::Legacy` test
boundary. Apply/OK persist it, Cancel does not, and Restore resets it to the
existing shared default (`false`). Apply does not destroy/recreate a display,
provider, player or staged subtitle owner. Closing/reopening a media source
in the same window does not apply a restart setting.

The checkbox is enabled only in `WITH_GACUI_SKIA_AUDIO=ON` builds. In an OFF
build it reflects but preserves the stored value and cannot be edited/reset
through this GacUI control. An enabled build with the option off uses the
existing Direct2D mono-waveform consumer, not an automatic graphics-error
fallback. An explicit Skia content/presentation error remains an error; it
does not silently change the selected backend.

Existing Skia-specific fixture profiles explicitly opt in. The shared default
is not changed to keep historical experiments passing.

The native alternative is mono waveform-only: Spectrum actions remain disabled,
and its existing peak/average drawing and colors do not consume the Skia-specific
waveform-style/color-scheme preferences. This topic does not claim those settings
alter native waveform output.

## Capability matrix (Windows Gac target)

A root CMake option or a wx implementation alone is not Gac reachability.
The following matrix records the actual Gac creation/lifetime paths.

| Preferences row | Gac consumer/registration | Outcome in this topic |
| --- | --- | --- |
| `preview017` Skia audio display | `AudioWindow::AudioWindow`, `AudioSkiaView`, existing `AudioSession` content worker; Direct2D `AudioWaveform` alternative | Implemented constructor-time selection and transactional checkbox; restart required |
| `preview110/111` Skia grid / ClearType | `SubtitleGrid` derives from GacUI `GuiVirtualListView`, with GacUI row/header compositions and text elements; there is no Gac Skia-grid adapter | Remain disabled; wx grid and ClearType values preserved |
| `preview194/195` Avisynth down-mixer / sample rate | Shared AVS code consumes these options only after host registration. Built-in audio table has PCM/Dummy and conditional FFMS2/LsmasNative, not AVS. Gac startup never invokes `RegisterAvisynthProviderFactories` | Remain disabled; compiled AVS support is not advertised as a selectable Gac provider |
| `preview200` PortAudio device | Its source/define are added to wx `Aegisub`, not `aegisub_gacui_host`; Gac links the shared XAudio2 player | Remains disabled; no device enumeration or output is claimed |
| `preview201` OSS device | Not a Gac registered player; platform-specific wx backend | Remains disabled; Windows configuration values are not OSS runtime evidence |
| `preview205` video renderer | `VideoWindow` captures the backend option when constructing `CompositedVideoSurface`; its primary renderer is OpenGL or compiled libplacebo, with an independent OpenGL subtitle overlay | Enabled by the [renderer integration](gacui-video-renderer-preferences.md); Apply persists without replacing the current surface, restart required |
| `subtitleProvider` subtitle provider (formerly `preview206`) | `VideoSession` subscribes to `Subtitle/Provider`; the factory catalog exposes libass and discovered CSRI renderers. libass emits a premultiplied overlay, while CSRI emits a baked BGRA frame | Enabled; Apply asynchronously replaces the subtitle renderer and redraws without restarting the application or reopening media. Actual activated provider is observed separately from the stored preference |
| `preview208..210` AVS old-version / runtime / memory | Consumed by `AviSynthWrapper` only on the unregistered AVS provider path | Remain disabled; existing values preserved |

Relevant source boundaries: `src/ui/gacui/audio_window.cpp`,
`src/ui/gacui/subtitle_grid.cpp`, `src/ui/gacui/video_session.cpp`,
`src/ui/gacui/composited_video_surface.cpp`, `src/ui/gacui/CMakeLists.txt`,
`src/audio_provider_factory.cpp`, `src/avisynth_provider_registration.h`,
`src/audio_player.cpp`, and the provider/player sections of `CMakeLists.txt`.
The disabled controls now explain these concrete boundaries rather than
claiming only that their editing UI is missing.

The subtitle-provider setting follows the shared factory fallback policy when a
stored provider or runtime is unavailable; fallback does not rewrite that
preference or prove that the requested provider activated. CSRI discovery needs
an actual app-local `csri` plugin, not merely the `WITH_CSRI` build option. This
live setting is independent of the startup-only video-renderer and audio-display
settings. The new `-SubtitleProvider` workflow and its runtime prerequisite are
documented in [advanced media reproduction](gacui-advanced-media-preferences.md#live-subtitle-provider-workflow).
The isolated workflow now passes all eight cases with actual CSRI pixels; historical
backend/locale results in this document do not establish its acceptance.

No ASS editor syntax coloring/completion/IME or Visual Tools work is included.
No shared media/backend implementation is changed.

## Localized backend messages

Backend captions and capability help now use the same gettext catalog and
`TranslationContext` as the remaining GacUI UI. The former thirteen-message
SDK-only bilingual table has been removed; its Chinese translations are retained
in `po/zh_CN.po`. See [GacUI localization](gacui-localization.md) for the complete
language-selection and message-ownership contract.

`App/Language` selects the startup language. Changes apply after restart, not
when the SDK application locale changes. The SDK locale is synchronized once at
startup for framework behavior; changing it independently must not change the
application's gettext text or discard a Preferences draft.

The `-BackendLocale -UiLanguage en_US|zh_CN|zz_ZZ` scenario starts separate
profiles and validates exact XML and C++ captions, fallback, real UIA editing,
Apply, Cancel, reopen, owner state, options and configuration bytes. Its native
SDK en/zh/fr switches deliberately assert that the startup gettext language
remains unchanged. Native Preferences and tooltip captures accompany each
startup language; the original bounded worker, supervisor and request timeouts
remain in effect.

## Historical root integration checkpoint (before the shared Rename fix)

This checkpoint records the root candidate at `8c0f8d8627116eb5aa8d4175f0a37d7277b14950`, before the shared Rename fix. The statements below are historical and do not describe the current validation state.
The root's initial-toolbar split fix and current Text-column locator are
preserved. The original backend worktree remains unchanged pending final
acceptance and evidence retention. No feature commit or integration is claimed
at this checkpoint.

The following results belong to the combined backend candidate **before** the
localized-message changes; they are not acceptance of the later source:

| Run | Actual result |
| --- | --- |
| `broot-20261016-142349981-38072` | ON Build10 completed with exit 0 |
| `broot-20261016-143150713-33584` | Toolbar, native/Skia seconds, character counter and notification-owner completed; Generic hit its original 110-second worker deadline after eight assertions; all later cases stopped |
| `gdiag-20261016-151453763-12500` | One explicitly bounded diagnosis on unchanged source/binaries completed all thirteen Generic assertions and normal exit; worker elapsed 107487.392 ms |

The diagnosis did not fix or explain the earlier timeout. Identical request
prefixes had substantially different latencies. Both the fixture and worker
incurred CPU cost; the diagnostic host samples did not show sustained full-host
CPU saturation. Matching telemetry for the failed run is unavailable, so neither
host pressure nor a candidate performance regression is established. The
remaining worker margin was only about 2.5 seconds. The failed run is retained,
not waived or replaced by the later green observation.

Root evidence is under `build-dir/artifacts/` in those three run directories;
the comparison summary is the diagnosis run's
`analysis-backend-generic-deadline.json`.

The localized candidate, before the lookup-lifecycle fix, has the following
additional results. The first locale failure remains retained; its test-only
correction does not change the
production MRU range or any deadline or assertion:

| Run | Actual result |
| --- | --- |
| `broot-20261016-154344266-75704` | Localized-source ON Build10 completed with exit 0 |
| `broot-20261016-154737790-74652` | The new locale scene entered MRU 17 above the existing maximum 16; the form correctly rejected it, and the five-second wait failed before any locale case or capture |
| `broot-20261016-160859868-15312` | After correcting only the test/document draft to legal non-default MRU 15, all four exact locale cases completed with normal exit; worker elapsed 10899.4674 ms, initial and restored locale both `zh-CN`; root viewed both English/Chinese Preferences and actual caption-tooltip final-composition images |
| `broot-20261016-160954636-68788` | The first five ON cases completed, then Generic again hit the original 110-second worker deadline, after nine assertions at 110054.5578 ms; all later cases stopped |

One authorized segmented diagnostic then retained these additional results:

| Run | Actual result |
| --- | --- |
| `gprof-20261016-163725280-52720` | Only the temporarily instrumented HTTP fixture target was built; exit 0 |
| `gprof-20261016-163832268-32820` | The unchanged Generic scenario again reached its original 110-second deadline, with eleven assertions and 972 requests; dedicated native/worker measurements were retained |

The last native periodic sample measured 722997 lookups taking 54.9870114 seconds
within 61.6911465 seconds of inclusive observation time, about 89.1 percent.
Worker segments also incurred cost and overlap native waiting; the categories
and processes must not be added together. Probe overhead was not fully removed,
and the native sample was not a final lifecycle snapshot. The evidence supports
removing this major lookup cost, not attributing all historical latency variation.

The current source keeps the ordinary lookup table as a value member of its
existing Preferences window. It borrows the fixed generated controls, initializes
the same 408 mappings once, and preserves unknown-name exceptions. Form reload,
locale changes and reopening reuse those controls; there is no new owner or
provider/session replacement. Both temporary probes were removed. The following
uninstrumented results belong to this lookup/backend candidate:

| Run | Actual result |
| --- | --- |
| `broot-20261016-164931112-12796` | ON Build10 completed with exit 0 |
| `broot-20261016-165140738-73484` | Standalone Generic completed thirteen assertions and normal exit; worker elapsed 85879.1832 ms |
| `broot-20261016-165333837-28540` | Four locale cases completed with normal exit; worker elapsed 8804.7169 ms; all four newly captured images exactly matched the previously root-viewed counterparts |
| `broot-20261016-165440113-57148` | The first nine ON entries completed, including Generic, real entry, Live Debug and Backend ON; AudioDisplay stopped after fourteen assertions at its original five-second state wait |

AudioDisplay's saved current frame had eight dotted seconds markers and four
solid timing endpoints, but the scene required four markers in the entire mixed
collection. Rendering was current (`pending=false`, `drawn=revision=37`). The
authorized test-only correction selects solid timing markers at five collection
sites in this WAV-only scene. It retains exactly four selected/primary endpoints,
all numeric width/pixel constraints and all-marker interference checks. It does
not disable seconds, change production code or extend any deadline. This selector
is not a universal claim that all solid markers are timing boundaries: other
scenes may also contain video-position or keyframe markers.

| Run | Actual result |
| --- | --- |
| `broot-20261016-172033735-21972` | Corrected AudioDisplay completed forty-six assertions and normal exit at 90974.5633 ms; seven raw-pixel measurement cases covered waveform/spectrum fit/in/out and applied thickness five; root viewed representative final native compositions |
| `broot-20261016-172247466-38268` | Remaining ON entries completed: Parameters 66 cases, Colors 6 assertions, Unlisted 1 assertion, Skia/native Overlay 10 cases each, related CTest 7/7 and Preferences process CTest 1/1 |
| `off-configure-20261016-173109999-25844` | Independent fresh OFF configuration completed; 98 compared fields had no mismatches, and the sole product-feature difference was `WITH_GACUI_SKIA_AUDIO` |
| `off-build-20261016-173234920-63624` | Fresh OFF application and HTTP-fixture build completed at 891618.3 ms within the unchanged 900-second cap |
| `off-native-20261016-174831660-55284` | OFF startup/capability case completed, then real audio loading failed its original five-second state wait; one completed assertion, worker elapsed 19604.4321 ms, supervisor worker exit 1 without supervisor timeout |

The first OFF failure's last state reports configured Skia enabled, actual Direct2D and typed
Skia availability false, as required. It also reports audio not loaded, no player
created and a PCM-provider rejection of the generated stereo WAV. That file is
48 kHz stereo WAVE_FORMAT_EXTENSIBLE with 32-bit IEEE-float samples. No OFF
waveform capture or successful shutdown is claimed from this failed run. This
failure remains retained alongside the later authorized runtime correction.

Read-only comparison identified a missing decoder-deployment prerequisite. Both
profiles select `ffmpegsource`; ON loads FFmpegSource successfully, whereas OFF's
runtime log recorded failed FFMS2 and LsmasNative app-local probes. At that
checkpoint neither DLL existed in the new OFF output or its `runtimes` subdirectory. Both
existing production runtime DLLs match the corresponding ON copies by SHA-256.
The reviewed CMake rules stage libass/XAudio2, not those decoder plugins; explicit
compatible decoder deployment is already a documented real-media prerequisite.
This is not evidence that compile-OFF removed provider support.

The authorized environment correction and single subsequent attempt retained
the floating-point stereo fixture, profiles, configurations and deadlines:

| Run | Actual result |
| --- | --- |
| `off-runtime-20261017-005318120-61088` | Only the existing matching FFMS2/LsmasNative DLLs were deployed from production output; source/destination hashes match, both OFF executables remain unchanged; static x64 import/API-set prerequisite checks found no unresolved direct dependencies |
| `off-native-20261017-005351219-67776` | FFmpegSource loaded 48000 Hz / 2880000 samples with one source and player; native waveform request/source 1/1, 1266 columns and six draws without source/waveform errors; the retained Audio-page reopen then failed strict editable inventory after the first formal case, worker elapsed 10812.6137 ms |

The new inventory failure has exactly 15 pages and 213 fields, but reports 111
editable identities against the expected 107. The only extras are color swatches
118-121. Their outer controls are capability-disabled in OFF, while the fixture
maps interaction to each inner button and serializes its local `GetEnabled()`.
GacUI's effective inherited state is instead `GetVisuallyEnabled()`. This fixture
revision does not separately serialize that value; the disabled-state diagnosis
is derived from the outer binding and SDK propagation contract. All 213
preview records are identical between the first-case and final snapshots: audio
loading did not enable these controls. The initial General-page opening used a
different layout check; reopening retained Audio and first exposed this oracle
failure. Product picker guards remain present, and the native renderer does not
consume these four Skia color options.

The subsequently authorized correction changes only this fixture observation
from `GetEnabled()` to `GetVisuallyEnabled()`. It does not change product behavior,
click targets, expected inventory, configuration or deadlines. The effective
getter inherits parent enablement but does not incorporate visibility; controls
on other Preferences pages therefore remain part of the strict inventory.
Both failed runs and the correct runtime prerequisite remain preserved.

The corrected observation was rebuilt for ON and OFF, then validated OFF first:

| Run | Actual result |
| --- | --- |
| `off-build-20261017-013628280-81308` | Both affected OFF targets built, exit 0, no timeout; 98 semantic comparison fields have no unexpected differences |
| `broot-20261017-013806257-61324` | Original ten ON targets built, exit 0, no timeout |
| `off-native-20261017-013948393-77184` | Both exact OFF cases passed, Boolean `skia_available=false`, normal exit, worker elapsed 10271.8646 ms; original 200/5-second supervisor/request bounds |
| `broot-20261017-014111684-29772` | All 17 original ON matrix entries completed, exit 0, no timeout, complete logs; both mutexes released |
| `broot-20261017-015354694-19704` | All four locale cases passed with normal exit and original 110/120/5-second worker/supervisor/request bounds |
| `broot-20261017-015444607-78500` | Canonical full C++ target failed, exit 1 without timeout: 2866 tests ran, 2842 passed, 23 skipped, one failure in `lagi_fs.rename_overwrites` |

The successful OFF run observes exactly 15 pages, 213 fields and 107 editable
identities. Swatches 118-121 now actually report effective `enabled=false` while
retaining their inner input-capable targets. Its final native waveform has one
request/source, 1266 columns and eleven draws, with no Skia content requests,
sources or tiles. The retained final Direct2D composition BMPs were inspected:
the backend checkbox is checked but disabled, and the real native waveform is
nonblank. The two OFF cases do not cover changing the disabled backend option
through Apply/OK; an unchanged-option Accept inside media loading is not such
coverage.

Within the uninterrupted ON matrix, Generic has 13 unique assertions and normal
exit, with worker elapsed 77654.8335 ms under its unchanged 110-second limit.
Real entry has 31 assertions and its 13 expected invalid-start boundaries; Live
Debug has ten assertions. Backend ON has Boolean capability true and all twelve
exact cases; AudioDisplay has 46 assertions. The other matrix entries include
toolbar, both seconds renderers, character counter, notification owner, audio
parameters/colors/overlays, seven related process tests and one headless test.
These results do not waive earlier failures or explain all latency variation.

The full-target failure is retained at `full-cpp/stdout.log:2266-2270` beneath its
run directory: `Rename("data/rename_in", "data/rename_out")` unexpectedly threw
at `tests/tests/fs.cpp:116`. The summary at lines 6723-6752 records the single
failure, not a compiler failure or timeout. The outer invocation completed in
47445.2 ms under its original 900-second bound and released both mutexes. The
exception type, OS error and cause were not recorded by that assertion and remain
unknown. Neither a transient environment cause nor a product regression is
assumed, and no rerun, ACL change or repair has been made for this failure.

One subsequently authorized CDB diagnostic is retained in
`build-dir/artifacts/rename-cdb-20261017-020837210-61652`. It launched only one
test target, with the exact filter
`lagi_fs.rename:lagi_fs.rename_overwrites`, under both existing mutexes and a
120-second diagnostic execution bound. It did not invoke test setup, change ACLs,
modify sources, install dependencies or alter acceptance deadlines.

The initial stop confirmed the expected x64 test image and matching private PDB.
Actual image disassembly confirms `__std_fs_rename` calls `MoveFileExW` with flags
3, returns zero on success and forwards `GetLastError()` on failure. This verifies
the implementation boundary, not a runtime failure value.

The diagnostic itself failed before test execution. The first client reported a
transport timeout despite server-side completion markers; the second reported
that bounded client cleanup was not yet confirmed, with its server transcript
ending at the entry/return-breakpoint command. No resume command was sent, no
test RUN records or entry/return observations were produced, and no two-case XML
exists. The watchdog ended the owned session at the 120-second bound, with
120174.9 ms recorded including termination overhead. Output drain completed,
both mutexes were released, and the server, target and both client PIDs were
subsequently confirmed absent. The test binary hash remained unchanged.

This is failed diagnostic orchestration, not a pass, a reproduced Rename error,
or a scenario in which the problem was not reproduced. The original exception
and native error remained unknown. At that checkpoint, no second target launch
or acceptance rerun had been performed. Detailed request status and verification
are retained in the diagnostic's `review.json`; the failed full run remains
separate and unchanged.

One separately authorized direct diagnostic is retained in
`build-dir/artifacts/rename-cdb-direct-20261017-023020191-80516`. The startup
command file was written before launch, with two independent flat breakpoints
and no remote server/client or nested breakpoint setup. The same unchanged test
image, runtime directory, two-case filter, mutexes and 120-second execution bound
were used. Test setup was not run; product/test sources, ACLs and acceptance
budgets were unchanged.

This diagnostic actually completed both specified cases, each once, in their
original relative order. `two-case.xml` records exactly two run/completed cases,
zero failures/errors/disabled/skips; `stdout.log:164-216` has both RUN/OK pairs
and the two-pass summary. Actual native stacks associate the first entry/return
with `lagi_fs.rename` at `fs.cpp:106` and the second with
`lagi_fs.rename_overwrites` at `fs.cpp:116`. Both return observations stop at
`__std_fs_rename+0x10`, immediately after `MoveFileExW` and before `test eax,eax`:
`debugger.log:184/206` records `EAX=1` for both. There were two success markers
and no actual failure, C++ exception or access-violation markers. LastError was
not read on either success; no failure error code was obtained.

The direct debugger exited with code zero after 14784.6 ms, without timeout.
Logs completed, both locks were released, the debugger and target were confirmed
absent, and the binary hash remained unchanged. The target's native process exit
code was not independently logged and is not inferred from the debugger's zero
exit. These observations are retained separately in this run's `review.json`.

The accurate result is that the original failure was not captured in this one
filtered, debugger-instrumented run. It does not reproduce the full suite's
setup, preceding tests or timing, and does not prove the original problem is
fixed or absent. Its cause remains unknown. As authorized, no further diagnostic
launch, full-suite rerun or acceptance continuation was performed.

### Historical acceptance stop

This was the acceptance state at the first full-target failure. The later Rename fix and full C++ rerun are recorded in the current validation addendum below. At that earlier checkpoint, fresh tidy analysis, independent commit-parent builds/tests, feature commits, integration and original worktree retirement were unexecuted. The prepared tidy harness was designed to generate fresh packed-resource headers through the existing CMake target; it had not actually been executed at that checkpoint.

## Shared Rename fix and current validation addendum

This addendum records evidence gathered after the historical checkpoint above.
The shared Rename repair, independent parent acceptance and final backend
acceptance are complete within the Windows scopes listed below. All earlier
failures remain evidence; later passes do not erase or reclassify them. At this
source-commit checkpoint, final branch integration and original-worktree
retirement have not yet been attempted. Their post-integration result belongs
to `build-dir/artifacts/preferences-wave2/atomic-final/retirement.json`.

### Evidence and source history

CDB captured the final public failure on the 52nd pair of original cases. The ETW sequence at event 374575 shows the gtest thread starting class 10 rename, followed by a successful `SourceGit` PID 25668 Create of the existing `rename_out` with share 7, a QueryInformation (class 34) on the same file object, then `STATUS_ACCESS_DENIED` (`0xC0000022`) on the gtest thread's same IRP. SourceGit's Cleanup followed 3.9 microseconds later. This establishes that the SourceGit metadata query-open was still active when the failed completion occurred; it does not exclusively establish the internal NTFS or filter-driver path. The ETW data and bounded analysis are retained under `build-dir/artifacts/rename-fileio-20261017-053101163-65272/`.

The history review identifies a long-standing limitation, not a confirmed support-to-regression path. Commit `d3c33d5e7ca876907546e9c80af524b4a780ab93` (2010) first selected legacy `MoveFileEx` overwrite behavior, but the preceding CRT did not support overwrite, so that change does not establish an earlier supported behavior that later regressed. Commit `1e0f08c0ed8e857e2d251cc93d80dbc77d9a4968` (2013) introduced the public filesystem wrapper and inherited the Windows limitation. Commit `691fe572cd24136beb414a24f107e94083654641` (2026) changed Boost to `std` while retaining `MoveFileEx` with `REPLACE | COPY_ALLOWED` before and after; this revision is not the regression introducer. The fix was developed in exp and committed as `a911fcd6de8947723aafd8edf8b97d43eb7324a4`, then applied as Gac commit `037cd6b9582e4a283712156cdc7381f1b124afb7`. The validation below ran in the Gac checkout against the identical five-file fix; it is not a separate exp build result.

### Focused tests and full C++ rerun

Test-first validation ran the six Rename cases before the implementation change: the two positive regression cases failed as expected, while the other four passed. After the fix, all six cases passed. The retained artifacts are `build-dir/artifacts/rename-test-first-20261017-054737118-78048/` and `build-dir/artifacts/rename-fix-focused-20261017-055114154-21272/`.

The full C++ target then completed in run `broot-20261017-055425606-61252`: 2870 tests, 2847 passed, 23 skipped, zero failed, 44.865 seconds, within the original 900-second outer bound. The 23 skipped tests matched the prior skipped-name set; the summary-only comparison records exact set equality. The original failed run remains preserved. See `build-dir/artifacts/broot-20261017-055425606-61252/full-cpp/` and `build-dir/artifacts/rename-shared-fix/full-skip-comparison-v2.json`.

### Bounded pressure observation

A bounded run repeated the original two Rename cases 1000 times each in one target process. The retained event/console review found 2000 original cases completed in 8.270 seconds under the 120-second bound. The original wrapper result remains failed: its PowerShell XML adapter read the root `Name` attribute instead of the structural tag and rejected the valid test XML. A separate offline review of the same artifact verified the bounded case-pairing contract; it did not change the wrapper owner record, reclassify the wrapper run as green, or prove the original problem absent. See `build-dir/artifacts/rename-fixed-pressure-20261017-060216957-61992/review.json`.

### Fresh clang-tidy

The first fresh tidy attempt failed because its compile commands retained a PCH dependency; that failure is preserved under `build-dir/artifacts/rename-tidy-analyze-20261017-060752525-47312/`. The second fresh configuration disables precompiled headers and analyzed all three affected translation units: `libaegisub/common/fs.cpp`, `libaegisub/windows/fs.cpp`, and `tests/tests/fs.cpp`. Each invocation exited 0 with no compiler errors. The changed lines had zero `modernize-` or `performance-` diagnostics; 13 `readability-` diagnostics were recorded as non-blocking. This is the changed-line diagnostic result, not a measured warning delta against a same-configuration baseline. See `build-dir/artifacts/rename-tidy-v2-configure-20261017-061338374-60960/` and `build-dir/artifacts/rename-tidy-v2-analyze-20261017-061422721-70664/`.

### Independently validated parents

The AudioDisplay scenario repair and Preferences lookup optimization are
independent commits, not inseparable parts of the backend capability:

| Final parent | Accepted scope and evidence |
| --- | --- |
| `6c4851b50f15eaece7f864da5f15d0252e6e021b` | Only the five solid-boundary classification assumptions change; the exact four-boundary, width and pixel assertions remain, and collision checks still consider every marker. Its own build completed in 143.551 seconds, and AudioDisplay completed 46 assertions and normal exit in 63.470 seconds. See `adp-20261017-061941683-43872` and `adp-20261017-062248430-47856`. |
| `a583bfa42ca0cc7cd1aff8e80c32eece0aafac93` | Cache the same 407 control entries for the fixed Preferences-window lifetime. Its own build completed in 28.975 seconds; Generic completed all thirteen assertions and normal exit in 90.452 seconds, without changing its 110/120/5-second limits. See `cp-20261017-062558398-47256` and `cp-20261017-062655553-37492`. |

Both commits were reconstructed from separately validated scratch commits;
their respective trees are exactly equal. The mapping is retained in
`build-dir/artifacts/preferences-wave2/atomic-final/accepted-parents.json`.
The lookup parent also has a fresh no-PCH compilation database and a successful
23.521-second Preferences tidy invocation, with no compiler errors or changed-line
modernize/performance diagnostics. The first preparation failed before compiling
because Ninja rejected an unsupported `-d norebuild` argument. That failure is
preserved in `cptidy-prepare-20261017-062957597-31808`; a separately versioned
helper removed only those invalid arguments. The actual preparation and analysis
are `cptidy-v2-prepare-20261017-063440402-64352` and
`cptidy-v2-preferences-20261017-063703571-21256`.

### Final backend acceptance

The final product and test sources were frozen throughout these runs at tree
`49ec53ecedb6556232f851e5c3c1f29aca7fee68`. Only this documentation was updated
afterward. The final binaries embed the precommit parent revision; they are not
claimed to embed the later feature-commit identifier. The exact source and shared
five-file exp/Gac binding is retained in
`build-dir/artifacts/preferences-wave2/atomic-final/final-source-binding.json`.

All run directories below are under `build-dir/artifacts/`:

| Gate | Actual result | Evidence directory |
| --- | --- | --- |
| Final ON build | Ten targets; exit 0, 270.807 seconds within 1800 seconds | `bfinal-20261017-064254415-40296` |
| Final ON native matrix | All seventeen selected runners completed with exit 0, complete logs and no timeout | `bfinal-20261017-064741270-46236` |
| Backend locale | Four cases, normal exit in 10.673 seconds; English, Chinese, unsupported-locale fallback and initial-locale restoration | `bfinal-20261017-070030888-44084` |
| Independent OFF build | Exit 0 in 242.644 seconds within its original 900-second bound | `off-build-20261017-070155961-46760` |
| OFF native backend | Two cases, normal exit in 12.830 seconds | `off-native-20261017-070618063-24332` |
| Final full C++ | 2870 tests, 2847 passed, 23 skipped, zero failures; owned command 58.122 seconds within 900 seconds | `bfinal-20261017-070729264-68676` |

The seventeen ON runners cover Toolbar, native/Skia seconds, character counter,
notification ownership, Generic Preferences, the real application entry point,
Live Debug, backend ON, AudioDisplay, audio parameters, both color inventories,
both overlay backends, related native workflows and the headless boundary. Each
keeps its original inner and outer limits. The final full C++ skip-name set is
exactly the original 23-name set; see
`build-dir/artifacts/preferences-wave2/atomic-final/final-full-skip-comparison.json`.

The locale run checks all twelve new help strings and the caption through actual
controls. Four retained native final-composition images were also inspected:
English and Chinese Preferences plus their actual backend tooltip popups. The
other eleven tooltip popup surfaces were not individually inspected as pixels.

The OFF run observes fifteen pages, 213 preview fields and 107 enabled editable
controls. Its backend checkbox remains visibly disabled while preserving the
stored `true` value. The actual audio window reports `Direct2D`, Skia unavailable,
zero Skia requests/sources/tiles, and one waveform request/source with 1266
columns and ten draws. Its native Preferences and waveform captures were
inspected; configuration values alone are not treated as final rendering proof.

### Final fresh backend analysis and limits

A new `build-tidy-backend` directory was configured without precompiled headers.
Its semantic cache fields and feature switches were checked against the accepted
ON configuration, and existing code-generation targets prepared its resource
headers. Configure and preparation both completed within their original bounds:
`btidy-configure-20261017-070924722-82680` and
`btidy-prepare-20261017-071045571-77932`.

The three product, four fixture and one editor translation units all completed
clang-tidy with exit 0, complete raw logs/exported diagnostics and no compiler
errors, each within 300 seconds. The editor is unchanged but remains in the
acceptance scope. Evidence is in `btidy-product-20261017-071312211-50132`,
`btidy-fixtures-20261017-071542394-83692` and
`btidy-editor-20261017-072237892-3016`. No modernize/performance diagnostics
intersect the changed lines. This is not a same-configuration baseline warning
delta or a claim that all included headers are warning-free.

Non-blocking static-analysis findings are retained, including possible `_Rep`
leaks at `src/ui_dispatch.h:140` and `src/ui/gacui/editor_window.cpp:2950`, a
null-control call in the unchanged HTTP helper at
`tests/smoke/gacui_preferences_http_smoke.cpp:192`, and possible use-after-release
paths through `vendor/gacui/Import/Vlpp.h:7012/7020`.
These are potential static findings, not observed runtime failures or proven
new regressions. They are not silently suppressed or fixed by this feature.

Runtime coverage here is Windows x64 RelWithDebInfo with the stated ON/OFF
configurations. Unix, older Windows, SMB, unsupported extended-rename filesystems,
directory/symlink replacement and individual destructor counts were not exercised.
The bounded Rename pressure observation increases confidence only within its
specified case pair and duration; it does not prove absence of every race.

The original backend worktree's WIP is integrated as these clean atomic commits,
not as a feature commit made in that original worktree. Retirement follows final
commit and fast-forward integration, after preserving its staged/unstaged patches,
its own untracked source additions and backend evidence. The retirement manifest
records the actual outcome rather than presuming physical deletion succeeded.

## Reproduce

Run all commands from the repository root, using an independently configured
Windows `build-dir` and `RelWithDebInfo`. Reuse dependency installs read-only;
do not copy or write another session's build tree. Enable
`AEGISUB_BUILD_GACUI_HOST`, `WITH_GACUI_SKIA_AUDIO`, `WITH_SMOKE` and
`WITH_TEST`, and `AEGISUB_GACUI_AUTOMATION_TRIAL` for the HTTP fixture. At this baseline `WITH_TEST` also requires
`AEGISUB_BUILD_WX_HOST=ON`; a wx-free configuration must not pretend to have
run the full unit suite.

The commands below are reproduction commands; their `--parallel 2` setting is build parallelism. The full C++ acceptance recorded above used a separate 900-second outer process bound.

Acquire the host-visible Windows named mutex
`Local\AegisubGacPreferencesBuild` for compilation/linking. Acquire
`Local\AegisubGacPreferencesNativeE2E` for native process runs. Both waits
must be finite; time waiting for arbitration is not added to a test's own
supervisor deadline. MSBuild node reuse is disabled for this topic's independent
build. Do not run the mutex inside a private sandbox object namespace.

```powershell
cmake --build build-dir --config RelWithDebInfo --target AegisubGac gacui-preferences-http-smoke gacui-skia-audio-window-smoke gacui-media-workflow-smoke gacui-workspace-smoke gacui-preferences-options-e2e gtest-run --parallel 2 -- /nr:false /p:CL_MPCount=2
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-dir/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-dir/artifacts/backend-preferences/http -AudioBackend -Port 8978
cmake --build build-dir --config RelWithDebInfo --target test-aegisub --parallel 2 -- /nr:false /p:CL_MPCount=2
```

The HTTP scenario retains the existing 200-second supervisor, 190-second worker
and 5-second request bounds. It uses a real sixty-second stereo signal
(modulation/chirp), overlapping/comment/Unicode ASS, selection and invalid
staged metadata, advancing XAudio2 playback, three fresh processes, final native
composition captures and Skia raw surface captures. Its twelve planned report-safe case
names cover startup/capability, waveform/spectrum output, pending/Cancel in both
directions, single-key Apply while playing, source close/reopen, restart into
Direct2D/Skia and normal exits with the complete ASS events unchanged.

Source/player creation counts, cleared content, source-generation advance and
normal exits are observed. The fixture does not expose destructor counters;
it must not be reported as proving individual destructor counts. Native Skia
smoke remains the direct content/error/teardown regression.

## Historical backend-worktree validation record

The following investigation predates the root integration checkpoint. Its
relative evidence paths refer to the original backend worktree. Results and
blocking statements below describe those earlier revisions, not the current
root candidate; they are retained to preserve the failed evidence.

The completed build is recorded in
`build-dir/artifacts/backend-preferences/build-success.json`; all seven named
targets above linked successfully. The configuration uses C++20, Windows x64,
RelWithDebInfo, Gac Skia audio ON, and the separate wx Skia paths OFF.

Completed existing regressions so far:

| Run | Actual result |
| --- | --- |
| Generic Preferences HTTP | Passed, normal exit, 13 retained assertion IDs; result schema has no case-count field |
| AudioDisplay Preferences HTTP | Passed, normal exit, 46 retained assertion IDs; result schema has no case-count field |
| `gacui_preferences_options_process_e2e` | Passed |
| `gacui_preferences_linked_media_process_e2e` | Passed |
| `gacui_media_workflow_smoke` | Failed at `same real AV providers: Real-media transition timed out`; no completed provider-state diagnostic |
| `gacui_skia_audio_window_smoke` | First four checks passed, then failed because the native Audio menu did not open |
| `gacui_workspace_smoke` | First ten checks passed, then failed at tag-display text/rendering verification |

These three native failures are not waived. Their supervisors exited with code
1, without reaching their outer timeout; no full native-suite pass is claimed.
The JUnit report is `build-dir/artifacts/backend-preferences/native-regressions.xml`.
Related per-process artifacts are named by the retained
`build-dir/artifacts/backend-preferences/native-regressions.log`.

The unfiltered canonical `test-aegisub` target completed on an inactive desktop
with exit code 0 in 50.89 seconds (600-second process bound): 2728 tests total,
2695 passed, 33 skipped, zero failures/errors/disabled. Skips are not passes.
They belong to the drawing/VSFilter, native-library Unix naming, placebo-runtime
and Avisynth test groups. The fresh report and execution metadata are
`build-dir/artifacts/backend-preferences/full-results.xml` and
`build-dir/artifacts/backend-preferences/full-desktop.json`.

All seven changed C++ translation units completed clang-tidy with exit code 0
using a separately generated Ninja C++20 RelWithDebInfo compilation database.
There were no clang diagnostic errors. The 547 modernize/performance warning
records include repeated existing header/dependency findings; none intersects
the changed C++ or header lines. This is not a claim of a warning-free project.
See `build-dir/artifacts/backend-preferences/tidy-summary.json` and
`build-dir/artifacts/backend-preferences/tidy-diff-check.json`.
The first analysis attempt's missing generated-header errors are preserved in
`build-dir/artifacts/backend-preferences/tidy-initial-generated-header-mapping`;
the final database maps Ninja's configuration placeholder to the own validated
Visual Studio tree's `RelWithDebInfo/Source` generated headers.

### Earlier AudioBackend acceptance was blocked, not passed

The ordinary run at that checkpoint is
`build-dir/artifacts/backend-preferences/http/gacui-preferences-http-82ae9caa1e4f4cb2b49c8290f0ee5047`.
It records five completed assertion IDs: startup/capability, actual Skia waveform
and spectrum output, pending-disable Cancel, and Apply-disable while playback
advances without replacing owner/source/player identity. Its result has no final
case-count fields because the workflow did not finish; the planned twelve cases
must not be reported as passed.

The following same-process source close succeeded and cleared content. During
reopening, the third real file Accept event began but did not complete. Both this
ordinary run and the separately labelled diagnostic run wrote the native failure:

```text
GuiWindow::ShowModal(GuiWindow*, const Func<void()>&)#The owner should not have been disabled.
```

The ordinary runner subsequently reported a five-second state-wait timeout;
`fixture-result.txt` preserves the earlier native error. Before/After events and
the last published state distinguish this from a missed click or successful file
acceptance. No process restart had occurred yet. The failed operation is the
workspace Audio Open path, not the initial ASS file Load path.

The first authorized CDB diagnostic retained the original scenario limits and
verified its owned PID, creation time, x64 image and executable fingerprint. CDB
exited within its eight-second bound and reported detach. Its snapshot was already
in UI Automation shutdown/exception dispatch, not the failing Accept call; it does
not establish the specific modal caller or disabled owner. Evidence is in
`build-dir/artifacts/backend-preferences/diagnostic-accept` and is not acceptance.
Shared dialog/SDK code has not been modified or force-enabled.

A separately authorized early first-chance diagnostic verified the same image and
strictly loaded its matching local private PDB. Its first C++ exception was in
system CoreMessaging/text-input code, not `ShowModal`; no owner fields were
observed, and no later exceptions were pursued. The raw log records detach and
`NoTarget`. Its watcher failed to recognize the prompt-prefixed detach line and
therefore reached its forty-second debugger cleanup bound; the original metadata
and watcher remain unchanged, with this discrepancy recorded separately in
`build-dir/artifacts/backend-preferences/diagnostic-firstchance/reconciled-observation.json`.
The diagnostic HTTP failed at its unchanged five-second request deadline and is
not acceptance or evidence of the modal caller.

A third, separately authorized application-guard diagnostic is retained in
`build-dir/artifacts/backend-preferences/diagnostic-modalguard-v1`. It atomically
held both shared build/native locks, verified the same frozen image and matching
private PDB, and detached normally within 2.8 seconds. CDB's source-line-prefixed
`uf` output exposed a parser defect in the ignored watcher: it found no literal
candidates, set no breakpoint, and captured no failing guard or caller. This is
an unknown diagnostic outcome, not successful root-cause evidence. The unchanged
HTTP scenario completed the same five assertion IDs, then reported the native
third-Accept error verbatim; its supervisor did not time out. Both locks were
released at 2026-10-16 03:10:23.882 UTC, and its owned processes exited.

An offline-only correction was then verified against the actual captured `uf`,
equivalent source-line-free and prompt-prefixed variants, and negative function
boundary inputs. Reading the frozen executable's PE-mapped UTF-16 literals
uniquely resolves the error to `GuiWindow::ShowModal+0x2f0` (module-relative
`0x1E2E030`), compiled from `build-dir/gacui-patched/GacUI.cpp:3186`; the adjacent
`+0x2cf` branch is the distinct nested-modal error. The actual predicate is
`owner && owner->GetEnabled()`: both a null owner and a false virtual return
reach this error, so its text alone does not prove a non-null disabled owner.
`offline-guard-resolution.json` preserves the disassembly positions, exact image
fingerprint and literal mapping. No extra target process was launched by this
offline audit. The compiled build-local adaptation does not change these modal
guard or file-confirmation functions; its async scheduling changes cannot be
assigned as the cause without a captured failing call chain. The caller, owner
identity and live modal/native state were still unknown at that evidence point.

The final separately authorized bounded diagnostic in
`build-dir/artifacts/backend-preferences/diagnostic-modalguard-final` did verify
and hit the one-shot owner-error branch. It adapted the frozen instruction/literal
RVAs to the live module base and matching private PDB, then captured the raw stack,
registers, locals and direct modal-record fields without calling target methods.
The debugger detached normally after 8.71 seconds; both shared locks were released
at 2026-10-16 03:24:35.481 UTC. No further diagnostic run is authorized or claimed.

This capture distinguishes two failures:

1. `WorkspaceMediaCommands::Impl::Execute` caught an earlier exception. The existing
   fixture first wrote `The path is illegal.` and its actual `owner.GetEnabled()`
   result `false` to `workspace-native-errors.jsonl`.
2. The backup-mode fixture callback then invoked `NotificationSink::ShowError`
   with its fixed main-window owner. The captured chain is fixture line 2217 →
   `NotificationSink::Show` (`ui_services.cpp:75/78`) → shared fake `ShowMessageBox`
   → `ShowModalDialogAndDelete` → `ShowModalAndDelete` → the owner-error guard.
   It is not a captured `TryConfirm` directly showing its own validation message.

The owner was non-null and matched the saved `rsi`; the record's direct `origin`
equalled that owner, while `current` differed from the new notification dialog.
The notification dialog's own modal record was null. These direct pointer reads
are retained in `post-capture-review.json`. Expanded origin/current objects
contained invalid virtual-base offsets and read errors, so their full fields are
not treated as verified object state. Native OS enabled state was not directly
read, and the exact current-window identity was not independently labelled.
The raw metadata deliberately retains `owner_fields_verified: false`.

There is also a concrete shared path-resolution boundary. The first Audio dialog
published an empty/root folder and a 209-character drive-rooted selection. Reopen
published a 198-character selected folder and the identical existing absolute
selection. `FilePickerControl::GetSelection` and the fixture observation use the
same `ParseDisplayString` input. `TryConfirm` resolves each value with `wd / path`,
but `FilePath::operator/` documents a relative right-hand operand;
Windows `ConcatPath` returns it unchanged only for the empty root. Applying that
source rule to the saved reopen state produces a 408-character string containing
two drive prefixes. `WindowsFileSystemImpl::Initialize` uses a 261-character
`GetFullPathName` buffer and throws the captured original message on an oversized
or failed result. This is strong source-and-state evidence, not a captured stack
at the original throw. Exact local values remain in the artifact rather than
being copied into this document.

The proposed shared repair is to distinguish fully qualified filename input at
the FileDialog selection boundary, preserve absolute input and resolve relative
input against the selected folder. Changing the scenario to a basename would
avoid, not repair, this user-input behavior. The independent app/fixture error
notification path also needs a valid modal-owner/lifetime policy; repairing paths
alone does not prove all notification entrances safe. A single extra zero-delay
dispatch is not such a policy (the app's error reporter already defers that way).
No SDK, path-resolution or notification-owner fix was made in this worktree;
these boundaries are handed to the shared/app follow-up instead of force-enabling
the owner. The original twelve-case backend workflow remains incomplete.

For that second diagnostic, `Check-Process` received an independent five-line
runner change: an existing result whose first line is exactly `STATUS failed`
is now reported verbatim before checking process exit, instead of allowing a later
timeout to obscure it. Missing, empty and passed result files do not become fatal.
The runner revision fingerprints and offline checks are retained in
`build-dir/artifacts/backend-preferences/firstchance-revision.json` and the ordinary
fourth run's `runner-first-failure-offline-audit.json`. The earlier generic and
AudioDisplay HTTP passes belong to the previous runner revision and have not
been reclassified as passes of this diagnostic revision.

Earlier ordinary attempts are also retained: a wrong observer-property name, an
incorrect assumption that geometry targets expose enabled state, and bottom-up
sampling of an actual negative-height top-down BMP. Their scenario-only corrections
preserve the original pixel thresholds (three colors and twenty transitions),
case inventory and deadlines. The BMP decoder now validates its actual header,
pixel offset, 32bpp BI_RGB stride, signed row order and crop bounds; offline
positive/negative-height equivalence and malformed-input diagnostics are retained
beside the third failed run. These offline checks are not end-to-end passes.

`build-dir/artifacts/backend-preferences/validation-summary.json` aggregates actual
results without treating missing fields as success. A small set of critical binary
and result fingerprints is in `build-dir/artifacts/backend-preferences/key-fingerprints.json`.
At that historical checkpoint the compiled-OFF runtime branch and individual
destructor counts remained unverified. No feature commit or integration was
claimed; the worktree and failed evidence were preserved for follow-up.
