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
