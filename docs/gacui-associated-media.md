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
not alter or invalidate the metadata-draft preservation result; the native grid
label refresh needs its own correction and actual-label acceptance before the
frame-highlighting batch can be completed.
