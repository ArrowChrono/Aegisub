# GacUI Workspace Media Commands and Native Menus

## Scope

The main workspace adds Audio and Video menus and connects already implemented
media operations to the shared hotkey map. This is a host command/focus increment,
not a new playback, seek, provider, waveform or FFT implementation. The existing
audio/video controllers remain the only owners of those operations.

The menu row uses native GacUI toolstrip menus. Audio and Video expose the
framework's `A` and `V` Alt-access keys; leaf items have distinct access keys.
There is no replacement keyboard-navigation framework. General arrow-menu
navigation and complete wx command/preferences parity are not claimed here.
The row takes the skin's intrinsic menu height, not an extra fixed toolbar
budget that collapses the subtitle grid at the existing minimum window size.

## One shortcut resolution

`EditorWindow` retains the single `KeyboardShortcuts` manager and shared
`agi::hotkey::Hotkey` configuration. An optional workspace extension provides a
media-display context and handles commands not owned by the editor. The key is
scanned only once: enabled Always, focused context, Default, and only when no
shared command matched, the existing GacUI fallback. Unsupported matches do not
fall through to a different command or a second scan.

No new default chords are installed. Existing valid or empty user maps remain
authoritative, and live remapping still uses the same map. Shared defaults such
as Ctrl-P, Video Left/Right, and Audio R/H can reach the implemented commands.
Other commands remain available through the menus or an explicit user binding.

Only the exact waveform or video-display focus selects Audio or Video. The
video display is now a focusable custom control, with a normal native mouse
handler establishing that focus. Provider choices, seek/volume sliders, buttons
and their descendants do not become media contexts merely because they are
inside a media panel. Native activation/navigation keys remain with those
controls. Body and timing editors retain typing, selection, navigation,
Ctrl-Space and AltGr protection.

## Supported semantics

This table records the original command increment's subset, not the current
complete inventory. The current dispatcher also includes the later exact audio
consumers described below; the [migration ledger](gacui-migration-ledger.md#audio-video-and-presentation)
separates real operations from missing shared-command routes and acceptance.

| Command | Existing operation |
| --- | --- |
| `video/open`, `video/close` | Existing source open/close and provider choice |
| `gacui/video/cancel-open` | Cancel the current asynchronous open |
| `video/play` | Toggle the coordinated transport; waiting/finishing also count as active |
| `video/play/line` | Play the applied document line |
| `video/stop` | Stop the coordinated transport |
| `video/frame/prev`, `video/frame/next` | Seek relative to the requested frame, not the asynchronously displayed frame; disabled during active transport |
| `audio/open`, `audio/close` | Existing audio open/close and provider choice |
| `gacui/audio/cancel-open` | Cancel the current asynchronous audio open |
| `audio/play/current`, `audio/play/line` | Freeze and audition the current editable timing range |
| `gacui/audio/play-applied-line` | Audition the applied document timing, without applying a draft |
| `audio/stop` | Stop audition and coordinated playback |
| `audio/view/spectrum`, `audio/view/waveform`, `audio/opt/spectrum` | Select or toggle the configured Skia display, when available |
| `gacui/audio/pan-left`, `gacui/audio/pan-right` | Existing half-viewport pan |
| `gacui/audio/zoom-in`, `gacui/audio/zoom-out` | Existing viewport zoom |
| `gacui/audio/fit-selection` | Fit the current range with the existing margin |

The distinction between draft and applied timing is intentional: wx dialogue
`audio/play/line` obtains the current timing markers and freezes them with
PlayRange. It is not the same as the probe's original Play applied line button.
Karaoke's separate whole-line/syllable semantics remain outside this increment.

At source `a69b80fc5`, dynamic-end `audio/play/selection`,
`audio/play/toggle`, `audio/play/to_end` and the before/after/begin/end selection
sections are implemented in `workspace_media_commands.cpp`. They do not silently
alias fixed-range audition; see [playback consumers](gacui-audio-playback-preferences.md#playback-consumers).
Exact `audio/scroll/{left,right}` moves by 128 pixels, and `audio/go_to` centers
without changing zoom. The host-only pan/fit actions remain separate because
their semantics differ. Earlier absent-route descriptions are superseded, not
new runtime acceptance. Missing Shift+wheel amplitude input, navigation/command
compatibility and other retained media gaps are named in the ledger.

## Guards, popups and lifetime

Menu opening refreshes enabled and checked state from the actual controllers.
GacUI collects enabled Alt actions before `BeforeSubMenuOpening`, so root menu
buttons also refresh in `GetActivatingAltHost()` before delegating to the native
implementation. This makes the first keyboard-opened menu work without mouse
prewarming. Root and leaf access keys do not collide: the Audio root uses `A`,
while Play applied line uses `D`, preventing a held root access key from becoming
a playback action after entering the submenu.

Execution checks again, so an item that was enabled before a source/state change
cannot execute against stale assumptions. Only frame steps and viewport pan/zoom
allow repeat; open/close, playback, cancellation and mode changes execute once
per key-down gesture. Recognized disabled/repeated commands are consumed.

Media commands do not apply or discard subtitle drafts or add history entries.
Read-only audition can use a valid draft; applied-line audition continues to use
the document. Invalid/empty ranges stay unavailable. The existing editor modal
and pending-completion guard also protects media commands.

Native GacUI popups are non-activating and can leave keyboard focus in the owner.
The owner must not route its normal application shortcuts through an open popup.
Owned popup detection follows native ownership, excludes tooltips and unrelated
workspaces, and includes closing-but-still-visible popups. Escape dismisses the
popup; ordinary combo dropdown navigation remains native. The character phase
is also protected from leaking into a retained body/timing editor focus. Menu
leaf execution is distinct from this keyboard-only gate: a real leaf click can
still run while its asynchronous close is pending.

Workspace teardown unregisters the extension first, clears the root buttons'
borrowed preparation callbacks, disables/closes/detaches media menus, then
destroys playback and source adapters. The editor restores the
previous shortcut manager. No menu callback should keep a destroyed workspace
or media source alive.

## Validation boundary

The media command smoke uses the existing `OwnedKeyIo` helper and private-desktop
supervisor. It exercises actual controls, native menu windows, the shared hotkey
map, a real subtitle document/history, controlled video pixels and a silent
worker-owned audio player. Fixtures and logs stay in each run's artifact
directory. The process has a 120-second total bound and CTest has 135 seconds;
there is no global input, desktop switch, interactive clipboard or audible
fixture. A direct repeat-flag check supplements, not replaces, native down/up
gestures because the official IO driver rejects duplicate key-down state.

Execution results, failures and exact case names are recorded in the
[progress tracker](gacui-probe-progress.md). This does not close the previously
reported real-video seek defects, dynamic audio timing, native clipboard/IME,
physical A/V synchronization, other GPU/session environments or full migration.

## UI-09 global Help commands

Historical status: implemented and focused-native accepted in the then-uncommitted
candidate based on `e1764a000`. Current status: committed as `932b0251a` and merged
in `318324c18`, with a fresh post-merge media-suite pass. See the
[four-task integration record](gacui-four-task-integration.md); the candidate
results below are not relabeled as mainline runs.

The default Help menu exposes Contents, Changelog, Visual Typesetting, Website
and Bug Tracker. Visual Typesetting follows Changelog before the separator;
this fifth visible entry is intentional even though the inspected wx default
menu does not mount its registered `help/video` command. About and Log retain
their existing owners. The Gac Help menu omits Forums and keeps Check for Updates disabled; language
selection and update checking are outside UI-09.

| Command | Preserved destination |
| --- | --- |
| `help/contents` | `https://mirimirim.github.io/aegisite/docs` |
| `help/changelog` | `https://mirimirim.github.io/aegisite/changelog/` |
| `help/video` | `http://docs.aegisub.org/3.2/Visual_Typesetting/` |
| `help/website` | `https://mirimirim.github.io/aegisite` |
| `help/bugs` | `https://github.com/AmusementClub/Aegisub/issues` |

The platform-independent `help_urls` helper is shared with the existing wx
commands and HelpButton manual-page URL construction. Legacy protocol, path,
trailing slash and fragment placement are preserved rather than silently
modernized. wx browser flags remain unchanged; its debug crash gestures are
not copied to Gac.

All five Gac entries use the existing command binding, captions, shared hotkeys
and modal/pending/repeat gates. They are global operations and do not require a
subtitle document. The existing default F1 resolves to `help/contents`; this
batch adds no new default chord and does not override authoritative user maps.
The Windows host owns synchronous default-browser dispatch. Launch failure is
reported through the existing command error sink, not silently retried.

### UI-09 verification record

The independent `build-ui09` configuration is Windows x64 RelWithDebInfo with
wx, GacUI, unit tests, smoke tests and Gac Skia audio enabled. Existing build
folders are not reused for writes. The complete C++ run has 2,832 cases in 281
suites: 2,786 passed, 46 skipped, zero failed or disabled. The four new tests are:

- `help_urls.global_commands_preserve_exact_destinations`
- `help_urls.manual_pages_preserve_trailing_slash_without_anchor`
- `help_urls.manual_pages_insert_slash_before_first_anchor`
- `help_urls.global_commands_reject_unknown_and_near_match_names`

The final candidate04 full `gacui_media_commands_smoke` run passed: one CTest,
32 exact ordered PASS markers and `STATUS passed`, in 42.6763 seconds
(43.2420 seconds outer process time), with no timeout or automatic retry.
The complete marker inventory was read from `media-commands-result.txt`, not
the CTest-truncated JUnit system-out. All three UI-09 markers passed:

- `MediaUi09NativeHelpUrlsAndDefaultF1PreserveDraftHistoryAndMedia`
- `MediaUi09HelpRepeatModalPendingAndLauncherErrorsPreserveState`
- `MediaUi09NativeHelpRemainsAvailableWithoutDocument`

The no-document fixture now constructs an independent default empty document
and fresh Workspace, matching real startup. Only the new Help leaf helper and
fixture setup changed (40 additions, 19 removals relative to candidate03).
All five no-document assertions and three native leaf assertions are preserved
apart from their local owner names; the existing Reset and frozen navigation
and editor-menu methods are unchanged. All five empty-workspace launches have
exact URLs, counts 1 through 5 and unchanged zero revision/committed revision.
The original 15-second scene, 120-second runner and 135-second CTest bounds
remain unchanged. Build04 and the changed smoke TU's full clang-tidy both
completed successfully. No new modernize/performance or analyzer diagnostics
were introduced; retained readability and prior analyzer findings do not imply
a warning-clean build. Unchanged unit/other TU checks were not repeated.

All three predeclared native launches are consumed:

| Attempt | Actual result |
| --- | --- |
| 1: complete media candidate03 | Failed with unhandled C0000005 after 11 PASS markers; no-document and later scenarios did not finish. |
| 2: same-binary CDB | Diagnostic capture only, 71.5781 seconds; first-chance read at 0x90, with offline matching-PDB evidence that metrics Reset received a null file. Not an acceptance pass. |
| 3: complete media candidate04 | Passed all 32 markers, including the corrected no-document setup and all later scenarios. |

The first fixture attempted live `Adopt(empty)` on an already loaded workspace.
That published COMMIT_NEW to a grid observer which assumed a non-null AssFile;
`3044645c3a` introduced that metrics call. The production publication contract
has not established this loaded-to-null conversion as a supported operation.
The observed crash is diagnosed but not repaired: this test-only correction
does not change product code, define an unload operation or silently return
from the failing observer. The first failure, CDB log/minidump and original
EXE/PDB remain preserved. Candidate03 and candidate04 are different harnesses;
no unchanged-harness red/green or post-merge acceptance is claimed.

The native scenarios use a recording launcher. They exercise actual Help menus
and native F1 with the real shared default hotkey map, a multilingual document,
multi-row selection, an unapplied timing draft, simultaneous Undo/Redo, and
loaded/drawn media. They also check repeated input, About and Paste Over
modal/pending boundaries, a throwing launcher, and the no-document state.
They do not prove actual `ShellExecuteW` success/failure, default-launcher
restoration, a browser window opening, or remote page loading. wx interactive,
non-Windows, other locale/DPI and post-merge behavior were unverified at this
candidate checkpoint. The later merged-tree run and its unchanged coverage
limits are recorded in the [integration report](gacui-four-task-integration.md).

All build, static-analysis and native attempt records are retained under
`build-ui09/artifacts/ui09`; individual native fixtures remain under their
runner-created artifact directories. The first build failed because the new
Windows launcher included `shellapi.h` without its Win32 prerequisite; the
corrected candidate built all four requested targets. Initial static-analysis
PCH and generated-header setup failures are retained separately from source
findings. They are not reclassified as passing attempts.

## VIDEO-04 shared video options

Historical status: **implemented and focused-native accepted in the then-uncommitted,
unmerged candidate**, based on `e1764a000` plus frozen VIDEO-03/UI-07/UI-09. That
acceptance belongs to the independent guard follow-up below, not the failed
candidate04 run. Current status: committed as `8e326c7ef`, merged in `318324c18`,
and included in the fresh passing post-merge media suite. See the
[four-task integration record](gacui-four-task-integration.md).

The exact `video/opt/autoscroll` and `video/subtitles_provider/cycle` commands
are registered through the existing Gac workspace dispatcher and shared
configurable hotkey route. This increment adds no default menu entry or chord.
`video/focus_seek` remains outside this scope; existing menus, layout, navigation
and close/exit ownership are unchanged.

Autoscroll toggles `Video/Subtitle Sync` directly. Its checked state, the existing
video-panel toggle and configured command surfaces read the same option; the
existing selection-change owner still decides whether to seek to the selected
line start. Toggling the preference itself does not commit a draft or seek.
Both new commands are source-independent global preferences: no document,
failed or pending first open, and pending replacement do not create a new
video-readiness gate. Existing modal/deferred-completion blocking and repeated
input suppression still apply; no parallel command-state owner is introduced.

The shared `provider_catalog::NextProviderName` rule consumes the original
`SubtitlesProviderFactory::GetClasses()` order and the literal current option.
It compares names exactly, including case; advances to the next entry; wraps
the last entry to the first; selects the first entry for an unknown preference;
and returns the only entry for a singleton. The result is an owned string.
An empty inventory returns no target and causes no provider-option mutation.
The cycle does not sort by preference, canonicalize names, filter additional
entries or use the installed renderer as a substitute for the configured
preference. Gac and wx share this rule rather than maintaining separate copies.

Gac writes `Subtitle/Provider`; the existing VideoSession option subscription
and renderer worker retain source/generation, cancellation and publication
ownership. No renderer, worker or lifecycle implementation changes belong to
this increment. A nonempty target updates the existing Gac command-status strip
with localized provider-specific feedback. That strip has no new five-second
timer; the existing wx notification still uses its original 5000 ms timeout.
For an empty inventory the dispatcher may show the generic command caption,
but it does not publish a provider-success notification.

### VIDEO-04 original verification record and exhausted native budget

The six shared-rule unit tests and three native methods were written and frozen
before product implementation. The test-first source patch, candidate snapshots,
builds, static-analysis reports and attempt records remain under
`build-video04/artifacts/video04`. The exact unit tests are:

- `provider_catalog.EmptyProviderCycleHasNoTarget`
- `provider_catalog.SingletonProviderCycleRetainsOnlyProvider`
- `provider_catalog.ProviderCycleAdvancesInOriginalCatalogOrder`
- `provider_catalog.ProviderCycleWrapsLastToFirst`
- `provider_catalog.ProviderCycleUnknownAndCaseMismatchSelectFirst`
- `provider_catalog.ProviderCycleReturnsOwnedName`

The native method result markers are:

- `MediaVideoAutoscrollCommandSynchronizesOptionPanelAndSelection`
- `MediaVideoSubtitleProviderCycleDrawsCurrentRendererAndPreservesState`
- `MediaVideoOptionCommandsRespectRepeatModalPendingAndSourceGuards`

#### Offline validation

Validation used the independent `build-video04` directory, Windows x64
RelWithDebInfo, with wx, GacUI and CSRI enabled. These results do not establish
wx-free or cross-platform acceptance.

| Check | Actual result |
| --- | --- |
| Initial cold build | The original 1800-second timeout is retained as a failed bounded attempt. |
| Single authorized 1200-second continuation, build02 | Four requested targets completed, exit 0, 491.157 seconds. The successful continuation does not erase the initial timeout. |
| Final candidate04 smoke build, build04 | Exit 0, 32.088 seconds. |
| Complete C++ unit suite, one run only | 2,838 cases in 281 suites: 2,809 passed, 29 skipped, zero failed and zero disabled. All six new helper cases and all 17 VSFilter cases passed. |
| Effective full-config clang-tidy coverage | Four translation units, composed of three original completed runs plus tidy06 for the final smoke candidate (115.367 seconds for that TU). Zero new owned modernize/performance findings and zero new owned analyzer diagnostics; 29 readability diagnostics and four pre-existing analyzer occurrences remain. |

The original seven ranges warnings were corrected, but their original reports
are retained. The completed static gate is not a warning-clean claim. The full
unit run was not repeated after the candidate04 fixture-only change; candidate
identities and the effective static-run composition remain explicit in the
retained summaries.

#### Native attempts: 3 of 3 consumed, stopped

The original independent native budget was exhausted at 3 of 3. There was no
automatic retry or further native launch under that protocol; candidate04 did
not complete the full workflow and was **not accepted**. The separate later
authorization and its independent one-launch result are recorded below; they do
not replenish this exhausted budget or rewrite its failures.

| Attempt | Actual result |
| --- | --- |
| 1: candidate03, complete media CTest | Failed; outer time 17.9085 seconds. Eight ordered PASS markers, including the new autoscroll method. The provider fixture reported an unknown exception before producing its TSV evidence. |
| 2: same-binary CDB diagnostic run | 70.1403 seconds. The decorated-symbol `bu` command had a syntax error, `bl` was empty, and no dump or stack was captured. The same eight PASS markers and failure were reproduced. This is not an acceptance pass or dynamic confirmation of the exception's root cause. |
| 3: candidate04, complete media CTest | Failed; test time 16.5714 seconds, outer time 17.1250 seconds. Nine ordered PASS markers: seven existing methods plus the new autoscroll and real-provider methods. The tenth method failed its first no-source operation's combined invariant; the following 25 methods were NotRun. In total 26 expected markers did not pass, including the failed guard method. No timeout or automatic retry occurred. |

The original three-launch budget's final raw result and captures are retained under
`build-video04/artifacts/gacui-media-commands-a39e017b75db4791b58d01088e15cc92`.
The complete expected/actual marker inventory is recorded in
`build-video04/artifacts/video04/gui-03-inventory.json`; a truncated CTest or
JUnit transcript is not used as the complete scenario inventory. The two new
core-method passes below are scoped results, not completion of the composed
candidate or a new acceptance of the frozen VIDEO-03/UI-07/UI-09 batch.

#### Scoped candidate04 observations

Autoscroll completed seven recorded phases, including false/true, command-off,
external option change and command-on states. The shared option, command checked
state and existing panel selection agreed. Disabled autoscroll preserved frame
6 across native selection; enabled autoscroll then drew frame 2 for the selected
line. Content, history, source and audio invariants remained unchanged.

Provider cycling used the actual ordered inventory
`CSRI/pf-xy-vsfilter_textsub` then `libass`. The complete cycle, return to libass
and unknown-preference-to-first transition exercised real renderer replacement,
current-frame upload/draw identity and subtitle pixels. Five retained 317 by 239
RGBA captures had changed-pixel counts, in artifact order, of
`6534, 6535, 6534, 6535, 0`; red-pixel counts were `792` for each of the first four
and `0` for the final capture. Returning to libass reproduced its original
subtitle image byte-for-byte. The frame-0 capture had no glyphs before the
subtitle interval; this is not evidence of forward playback expiry. Document,
draft, history, source and audio ownership checks passed within this method.

#### Fixture corrections and remaining uncertainty

Between candidate03 and candidate04, only the new provider method received nine
insertions: after Load it reused `RefreshAfterVideoAlignment(true)` and added two
exact body assertions. All original assertions, caret operations, the Unicode
`Ω` input and the original deadline were retained. Source inspection established
and corrected the fixture's missing editor refresh. The original exception's
specific type and stack were not captured dynamically; this is not a claim that
a product bug was fixed or that the first failure's dynamic cause was proved.

After attempt 3, read-only review found that the guard fixture registered only
Always-context F12/F5 bindings while Reset set `Audio/Medusa Timing Hotkeys` to
false. The existing resolver then skips Always bindings. This source-level
fixture/configuration mismatch is recorded, but the failed combined assertion
had no separate runtime samples for its predicates. It does not dynamically
establish which individual invariant failed. At that original-budget cutoff,
no guard code had been changed or validated after exhaustion, and no acceptance
was inferred from this read-only diagnosis. The later guard-only work required
the separate authorization recorded below.

At that original-budget cutoff, the guard method and 25 later methods had no
candidate04 passing result. wx interaction, non-Windows platforms, other display
configurations, real A/V synchronization, completion of the same pending-first-open
operation and the all-renderers-unavailable boundary were unverified. Post-merge
acceptance was not performed. That original protocol authorized no further native
run; the independently authorized follow-up below has its own scope and budget.

### VIDEO-04 independently authorized guard follow-up

After the original 3/3 budget was exhausted, the user separately authorized a
guard-only fixture correction and at most one additional complete GUI run.
The new evidence root is `build-video04/artifacts/video04-guard-followup`; its
protocol and **1/1 consumed** launch budget are independent of the old protocol.
The original three attempts, provider exception, unsuccessful CDB breakpoint
capture and unresolved historical exception details remain unchanged above.

The follow-up changed only the guard method: 57 insertions and three deletions,
including four Always-to-GacUI literal replacements. Its original 22 Require
assertions, all timeout values and all scenarios were retained, with six Require
assertions added. Product code, `Audio/Medusa Timing Hotkeys`, default menus and
all other native methods were unchanged. This corrects the fixture's active
hotkey context and adds per-invariant observations; it does not alter the
production resolver to accept disabled Always bindings or retroactively identify
the missing runtime conjunct from the earlier combined assertion.

| Follow-up check | Actual result |
| --- | --- |
| Smoke build | Exit 0, 33.329 seconds. |
| Changed smoke TU full-config clang-tidy | This single smoke TU analysis completed with exit 0 in 119.755 seconds. Across the effective four-TU combination, including three inherited TU runs, there are zero new owned modernize/performance or analyzer diagnostics, 34 owned readability findings (five newly retained in this follow-up), and four unchanged pre-existing analyzer paths. Those finding counts are combined totals, not smoke-only counts; this is not warning-clean. |
| Complete media GUI CTest | One CTest passed, with all 35 exact ordered PASS markers and final `STATUS passed`. Test time 46.9505 seconds; outer time 47.3933 seconds; zero timeouts and zero retries. |
| Guard trace | 37 fields across 36 rows; all nine original guard stages completed. |
| New native budget | One of one authorized launches consumed; no further run is implied. The old 3/3 budget remains exhausted. |

The full C++ unit suite was **not rerun** in this follow-up. Product and unit
source identities, the five other checked source identities and three checked
EXE identities were preserved. The earlier 2,809 passed / 29 skipped / zero
failed / zero disabled result remains historical evidence for the unchanged
code, including the six helper and 17 VSFilter cases, not a new unit-run result.
The smoke executable was rebuilt for the changed guard fixture and is bound to
this new run rather than treated as an unchanged binary.

The complete result, guard trace and captures are retained under
`build-video04/artifacts/gacui-media-commands-5ba1a91386c7488ebc2fc9dfa7428494`.
The new complete expected/actual inventory is recorded in
`build-video04/artifacts/video04-guard-followup/gui-01-inventory.json`. All three
VIDEO-04 methods and all later frozen regression methods passed in this run.
Repeat, modal/deferred completion, failed first open, pending first open with
cancellation, and pending replacement/retained-source stages are now completed
follow-up coverage; they must not be described as NotRun merely because the
older candidate04 stopped earlier. The earlier candidate04 NotRun inventory
remains the correct historical result for that different candidate and budget.

This establishes focused-native acceptance of the declared Windows x64
RelWithDebInfo wx/GacUI/CSRI composed workflow in the uncommitted, unmerged
candidate. It does not establish wx interactive behavior, other operating
systems or display configurations, real A/V synchronization, successful
completion of that same pending-first-open operation instead of cancellation,
or the all-renderers-unavailable boundary. Post-merge acceptance was still due
at this follow-up checkpoint; the later [merged-tree run](gacui-four-task-integration.md)
is separate evidence and does not expand these unsupported variants.
The final passing follow-up does not erase the original failures or dynamically
resolve the earlier provider exception's missing type and stack.
