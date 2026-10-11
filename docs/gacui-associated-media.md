# ASS-associated media restoration

## Behavior and ownership

The workspace restores Audio File, Video File, Timecodes File and Keyframes File
using one stock associated-files question and the existing Never/Always/Ask
policy. Paths resolve against the subtitle directory; genuine dummy media
schemes remain non-filesystem paths. Save As rebases all four references with
rollback if publication fails.

Accepted associated video precedes automatic SceneChange, restored frame/AR/zoom,
explicit timecodes/keyframes and explicit audio. Missing or cancelled candidates
do not publish over retained providers. New document/source intent cancels only
the coordinator's matching owned operation, never a newer user operation.
The source sessions expose a monotonic open-intent revision independently of
accepted-source generation. That distinguishes failed/superseded attempts as
well as successfully accepted sources.

Document association work is scheduled on document publication, not ordinary
edits. An explicit source action after publication consumes unstarted linked
intent; an external source already opening before publication remains eligible
for deferred linked overrides. Ordinary video autoloaded audio is not a manual
action: its internally captured revision advances the pending document baseline
behind a synchronous notification barrier.

Ordinary automatic audio waits for SceneChange settlement before showing a track
question. Its unstarted intent and active candidate are source/document-owned;
later explicit audio/source operations supersede them. A pending external video's
ordinary audio completes before its deferred linked-files question. Associated
video instead applies explicit timelines before choosing its audio source.

Save retains declared media references after Never/No or failed acceptance,
unless a source was actually changed after document publication. True linked
work preserves declared references while pending. Ordinary audio loading permits
accepted-source synchronization without falsely publishing its unaccepted
candidate. Video close clears saved frame and AR while retaining zoom and audio.

## Representative native acceptance

Producer: `tests/smoke/run-gacui-windows-automation-smoke.ps1`, HTTP scenario
`associated-media`, `-CaptureDialogs`, and an explicit representative
`-SceneChangeVideo`. Optional CTest: `gacui_associated_media_http_smoke`.

Accepted artifact:
`build-gacui/artifacts/gacui-automation-associated-media-http-7bd8ac630e6e4b2886a70f2d66638fd1`.

The actual 10000-frame/25fps native source restores requested/displayed/drawn
frame 73, custom AR 1.6 and zoom 0.5. Exact VFR timeline samples and six linked
keys give independently expected audio projections `0,90,390,870,1830,3750`.
Explicit real AAC audio follows video and timeline settlement. Combined Ask
No/Yes, missing video/audio, gated candidate cancellation on document replacement,
four relative Save As references and genuine pseudo-reference preservation are
covered. Close/save omits video path/frame/AR headers, retains the exact
`Video Zoom Percent: 0.500000` header and does not close accepted audio.

A second real, tracked multitrack source uses video ordinal 1. With automatic
audio enabled through an explicit fixture option boundary, the stock Generate
question opens before any audio candidate/choice. No then opens the real audio
track dialog; Cancel retains the previous AAC provider and source generation.
This closes the ordinary-video overlapping-question coverage gap, not merely
the associated-video path. Full owner/events/history/selection/draft oracles
remain unchanged across these actions.

`associated-media-results.json` contains vectors, persistence and ordering facts;
`result.json` and supervisor metadata report pass and normal exit on an inactive
owned desktop. No global input, real clipboard or media copies are used.

## Integration evidence and limits

The current batch builds production/fixture targets in RelWithDebInfo using the
existing caches and shared dependencies. `build-gacui/media-batch-auto-audio-build.log`
and `media-batch-accepted-native-ctest.log` record a successful twelve-target
build and one fresh 11/11 native gate. The full wx/C++ gate reports 2829 cases,
2806 passes, 23 conditional skips and zero failures in
`build-dir/media-batch-final-cpp-test.log` with fresh XML.

Earlier failures remain failures: an internal autoload revision was mistaken for
manual intent; unrelated native fixtures rejected a newly legitimate unload
question; metadata serialization expected noncanonical float text. The final
native fixtures require exactly one stock unload question and explicit No with
unchanged source identities, rather than disabling association handling.

The scene uses actual file dialogs, messages and providers. Fixture gating and
the automatic-audio option hook are runtime boundaries, not ordinary production
menu coverage. All-platform/backend/DPI matrices, owner teardown inside modal
loops, failed Save As publication and every simultaneous manual-operation
combination are not claimed. Tools compatibility-menu removal and unimplemented
main commands remain separate work.

## Timing-display refresh and pending metadata

Changing the edit-box time display or loading/closing timecodes must not reload
pending actor/effect/layer/margin text from committed subtitle metadata. The
refresh chain previously used the default metadata-refreshing `RefreshState()`:
`timecodes_changing` -> `RefreshTimingSource()` -> `RefreshMetadata()`. Display
mode changes had the same boundary mistake. The two timing-only refreshes now
use `RefreshState(false)` after reprojecting their timing fields.

The timecode path was introduced by `fd4588cd48` (timecode/keyframe commands);
the display-mode path by `2259c0049a` (edit-box display modes). This correction
is Gac-only: it changes neither shared time arithmetic nor document publication,
save, history or subtitle-grid committed timing.

`WorkspaceTimecodesDraftPreservation` exercises native Unicode body editing and
UTF-16 selection, pending Unicode metadata and invalid integer text, native
ASS/Frame switching and actual irregular VFR timecode load/close. Display-only
switches retain the exact pending `1370..2430` ms range: CFR displays `35/60/26`,
VFR displays `34/59/26`, and returning to ASS displays `1.37/2.43/1.06`. They do
not reinterpret displayed frame numbers as new input. The committed second row
remains `1000..2800` ms (`25/69` CFR, `24/68` VFR). Source bytes, entries, IDs,
active/anchor/selection, independent events, history and video pixels are checked;
explicit discard plus native Undo restores the initial document body.

Fresh native acceptance: `build-gacui/artifacts/gacui-workspace-87d28cba7b424e5ba2fa981f874b6afe`,
26 exact PASS groups including `WorkspaceTimecodesDraftPreservation`, normal
exit in 10.196 seconds under the unchanged 120-second supervisor. Its seven
`timecodes-draft-*.bmp` phases and preservation/actual/events TSVs were produced
on an inactive owned desktop without global input. Production and workspace
RelWithDebInfo targets build successfully; full-rule analysis introduces no
owned modernize/performance warnings.

Limits: two separate Preferences HTTP runs (with and without extra dialog
captures) reached their unchanged 110-second worker deadline; they are failures,
not acceptance. This native scene does not establish full Preferences coverage.
Visual review also exposed an existing, separate grid defect: after an in-place
VFR timeline replacement, provider cells project `24/68` but realized native
labels still show `25/69`, even after bounded render synchronization. This does
not alter or invalidate the metadata-draft preservation result. Its independent
native-label correction and acceptance are described below.

## Native frame labels after timeline replacement

`2259c0049a` introduced the grid display-options identity comparison. The later
`fd4588cd48` timecode load/close path can replace the contents of the existing
`Framerate` object without replacing its address. The provider then formats new
CFR/VFR values, but the unchanged-pointer fast path prevents realized native
labels from re-reading those values. The settled screenshot/provider mismatch
above confirms the complete consumer-visible failure chain.

The timing-source callback now explicitly tells the grid that timecodes changed.
Only Frame mode bypasses the unchanged-options fast path for this notification.
Existing realized native cells re-read their properties without replacing the
arranger, reloading the document, changing selection or resetting scroll. Ordinary
seek/play notifications retain the fast path; no timecode copy, hash or extra
persisted revision is needed. Shared timing math and exact pending ranges remain
unchanged.

`WorkspaceTimecodesDraftPreservation` now reads actual visible solid-label
text from the realized row composition, positioned by the native Start/End header
bounds. It requires unique visible cells and literal committed ASS `1.00/2.80`,
CFR `25/69` and VFR `24/68`, never falling back to provider values. The independent
metadata, exact-range, document, event, Unicode selection and video-pixel checks
remain in place. `timecodes-draft-realized-cells.tsv` records the actual labels.

Fresh corrected native acceptance:
`build-gacui/artifacts/gacui-workspace-4dfa6816fbe84681b8c6314ec6da4681`.
The 26-group workspace gate exits normally in 9.505 seconds under its unchanged
120-second supervisor. Actual realized-cell TSV and the settled VFR screenshot
both show `24/68`; close restores `25/69`, and ASS restores `1.00/2.80`.
All seven exact pending ranges remain `1370..2430` ms. Source/history/events,
Unicode caret selection, metadata drafts and real video pixels remain unchanged.
The production/workspace RelWithDebInfo targets build; full-rule clang-tidy on
Editor, Grid and the workspace fixture reports no new owned modernize/performance
warnings. This closes the realized-label defect, not the separate Preferences
HTTP deadline failures or the still-pending frame-highlighting acceptance.

## Preferences-to-provider acceptance

The associated-media HTTP scene now changes linked-file policy and automatic
video audio through the real View/Options menu and Preferences controls. Associated
mode no longer exposes the direct policy/audio mutation shortcuts. The fixture only
observes selected values, actual labels and visible control geometry; it does not
set control or option state on behalf of the scene.

Native cases now cover:

- `PreferencesNativeCancelPreservesMedia`: pending Never/true is canceled before
  the original Ask No/Yes scene; store bytes, source generations and complete
  document/history/selection remain unchanged. Native Never/Always/Ask labels and
  displayed selection are compared against independent literal values.
- `PreferencesAlwaysConsumesExplicitAudio`: Apply persists Always/true, then
  a real associated ASS loads `primary.mkv` video and the changed explicit
  `replacement.mkv` audio without the combined question. Both sources contain
  audio; explicit replacement wins over automatic primary audio. The source has
  50 frames and the real audio has 96000 decoded samples at 48000 Hz. The original
  independent VFR/keyframe vectors remain required.
- `PreferencesDisabledAutoAudioRetainsSource`: Apply Never/false, reopen actual
  primary video and retain replacement audio and its exact accepted generation.
- `ManualAudioIgnoresAutomaticPreference`: the real Audio/Open from Video command
  opens primary audio while the automatic flag remains false; source identity,
  generation, 96000 samples and the unchanged video/document are required.
- `PreferencesEnabledAutoAudioConsumesNewVideo`: close audio, Apply Never/true
  without retroactively loading current video audio, then open replacement video.
  Its real single-track audio loads with a generation newer than the last accepted
  manual audio, 96000 samples, 48000 Hz and source CFR25. The original multitrack
  automatic audio chooser/Cancel scene remains intact.

The associated ASS imports the independent 64-position timeline ending at 3750 ms.
Its active VFR rate is therefore `63 * 1000 / 3750 = 16.8`, despite the underlying
video source being CFR25. The scene distinguishes the active timeline from source
rate instead of asserting 25 after timecode import. Ordinary video-open waits
require a new source generation and matching automatic SceneChange generation;
old completed state cannot satisfy a new same-path operation. Existing five-second
request waits, 200-second scene bound and outer process bounds are unchanged.

Fresh final acceptance, with normal exit in 34.644 seconds:
`build-gacui/artifacts/gac-linked-media-consumers/gacui-automation-associated-media-http-2512abb134474eeaa426cb3f798223f6`.
`preferences-media-results.json` records the five cases and independent source,
generation/rate/sample facts; `associated-media-results.json` retains the original
restoration/persistence facts. Original General/Video settings and settled media
captures received primary review; remaining confirmation/chooser captures received
focused visual screening. Main controls and dialog footers are contained. The
legacy verbose loaded status observed in this checkpoint is addressed by the
separate concise-status presentation follow-up below.

The shared export fixture's complete built-in Export scene also passes normally:
`build-gacui/artifacts/gac-linked-media-consumers/gacui-automation-export-http-675aea83c02e4949a6d5e8caf892e025`.
The changed C++ target builds in RelWithDebInfo and full-rule clang-tidy reports
zero owned modernize/performance findings. Existing other warning classes remain.
No production consumer, shared arithmetic, SDK or wx behavior changed in this
verification increment. Applying preferences during an already active media
operation and audible playback remain outside this acceptance.
### Concise loaded status follow-up

The successful document-load caption is now `Loaded.`. Only the activity string
changed; adoption, raw editor input, timing math, immediate body edits and error
paths are unchanged. Fresh actual media/provider acceptance after that source
change passes with normal exit in
`build-gacui/artifacts/gac-linked-media-consumers/gacui-automation-associated-media-http-014e38eb89724cba859e8db248504c39`.
Primary review of `export-capture-14.bmp` confirms the complete short caption,
visible last-command field and no footer text clipping. The complete 28-case
Workspace smoke also passes in
`build-gacui/artifacts/gac-linked-media-consumers/gacui-workspace-bcc3473209ed4b9394d9798928cd254b`.