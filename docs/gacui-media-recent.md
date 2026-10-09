# GacUI Audio and Video Recent

Audio and Video use the existing XML `RecentMenuItem` observable template,
shared `config::mru` lists and normal media-open transactions. Audio Recent has
the wx position after Close (and the existing Gac Cancel Open), without adding
other operations. Empty remains one disabled item. Native open-time refresh
uses numbered basenames, retaining complete `?` pseudo filenames. The menu
shows the owner's MRU list without an extra 16-item UI ceiling; pruning remains
owned by the shared MRU implementation.

A Recent click does not reopen the picker. Video follows the same accepted-open
callback as normal and Dummy video, including the existing auto-audio plan.
Both controllers record MRU only on an accepted opening completion, not on each
frame or waveform notification. Reopening promotes an entry without duplication.
Close and cancellation retain history. Failure uses the attempted opening path,
not the retained accepted-source path:

- Video removes FileNotFound and FileSystemError entries.
- Audio removes FileNotFound, NoMedia, NotSupported, FileSystemError and Error.
- Neither removes Cancelled or NotStarted entries.

The menu callbacks recheck actual source-opening, editor/dialog and track-choice
guards. Teardown clears all four dynamic lists and releases captured callbacks.
Timecodes and Keyframes retain their existing routes through the generalized
category interface.

## Media access boundary

The default Gac factories originally passed filesystem paths straight to decoder
selection, unlike wx's `Project::DoLoadAudio/DoLoadVideo`. A missing path could
become a generic decode/codec error instead of FileNotFound. This breaks the
Video failure/MRU contract and gives misleading Audio failure classification.
The original boundaries were introduced by `476a425ea4` (video) and
`a2284cf34c` (audio).

Default factories now reuse `IsNonFilesystemMediaPath` and `acs::CheckFileRead`
on their owned worker before decoder selection. Dummy media bypasses the
filesystem check. Custom factories retain their own source/access contract.
This is a metadata and permission check, not a hash or whole-file read. Shared
access, provider and error-classification algorithms are unchanged.

## Native verification

Reproduce `gacui_media_recent_http_smoke` using the existing RelWithDebInfo
private-desktop HTTP runner. Accepted artifacts:
`build-gacui/artifacts/gacui-automation-media-recent-http-54a74d53a377408796f2e298e0884c20`.

The scene passes with normal exit, actual native Empty/Recent popups, two real
Dummy providers (640x360 and 800x450), two generated PCM WAV files, picker-free
Recent reopening, promotion and deduplication, Dummy Cancel, missing-file
failure and Close. A missing Video entry is explicitly seeded as fixture data;
its open action still comes from the real menu. Audio failure deletes a formerly
accepted WAV and invokes the real Recent action. Both failures retain the
current accepted source but remove the missing entry. Subtitle owner revision
three and the uncommitted 4250..5000 timing draft remain intact.

The primary reviewer inspected all six original menu captures. Disabled Empty,
complete pseudo labels, numbered basenames and post-failure order are visible
without text clipping. The captures show the actual popup compositions, not a
whole-desktop image; screen-wide placement is not inferred from them.

The final native aggregate passes all 15 targets, recorded in
`build-gacui/media-recent-accepted-native-gates.log`: color picker, playback,
audio, media commands, workspace, video session, editor, export, timeline files,
timeline links, Dummy Video, aspect, Overscan, content pan and media Recent.
The full C++ run reports 2825 cases, 2789 passes and 36 conditional skips in
`build-dir/media-recent-final-unit.log`. Production `AegisubGac` builds with
`AEGISUB_GACUI_AUTOMATION_TRIAL=OFF`, recorded in
`build-gacui/media-recent-production-final-build.log`. These results precede
the separately planned exp SceneChange prerequisite imports.

## Coverage limits

The representative scene does not cover every failure status, busy/track-choice
interleaving, Unicode or duplicate basenames, very long configured lists,
10-plus mnemonic numbering, cross-process MRU reload, or every DPI. Existing
Timeline gates validate the retained Timecodes/Keyframes routes separately.
The own-desktop query reports receives_input=false; no desktop switch, global
input or real clipboard publishing is used, and no lock/unlock run is claimed.
