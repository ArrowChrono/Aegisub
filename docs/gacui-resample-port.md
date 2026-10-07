# GacUI Resample Resolution port

## Status and validation boundary

The generated XML/ez form and guarded document adapter are integrated through
normal RelWithDebInfo App and affected native/HTTP targets. The registered
representative HTTP scenario passes with normal exit and real SDK file/message
decisions. Final default, populated-manual and reopened form pixels were reviewed.
EditorWindow/VideoResolution class layout changed; all affected target producers
were rebuilt rather than linking old host libraries with selected new objects.
The LayoutRes warning's actual Yes/No path is implemented but not exercised by
this representative scenario, whose sensitive tag belongs to an intentionally skipped
template comment. Nonempty attachments and post-publication failure rollback are
not claimed as E2E coverage.

## wx semantics and service boundaries

The actual `tool/resampleres` command and existing main-toolbar position are bound
to the new modal form. The command stops actual workspace video playback before
asking for settings. Non-comment `\frx`, `\fry`, or `\be` tags produce the same
LayoutRes-dependent warning and real Yes/No decision before the form. Cancel and
stale document/video references publish no resample.

The form uses the existing resample dialog policy and resolution resampler.
Source dimensions/matrix come from the script. Destination defaults come from the
current loaded video, or from the script when no video exists. Dimensions have
range 1 through INT_MAX; margin offsets retain AssStyle's -10000 through 10000
range. Stretch is initially selected; margins are zero; Symmetrical is initially
selected. From Script and From Video restore both dimensions and their matrix.
Their enabling uses dimension differences only, exactly as the shared wx policy:
a matrix-only difference does not enable either button.

Aspect-ratio choices are enabled only beyond the existing one-percent threshold.
Margin fields and Symmetrical are enabled only for Manual plus an aspect-ratio
change. Symmetry disables right/bottom, mirrors left/top edits, and copies those
values immediately when selected again. All four radio choices are mutually
exclusive; pressing the selected choice cannot leave the group empty. The XML
uses the established ez layout and ordinary GacUI controls, with integer text
validation and increment/decrement buttons. Help, OK, Cancel, Enter and Escape
complete the form; no wx controls are hosted in it. The four margin spinners keep
the wx 3x3 cross around Symmetrical, without added directional labels. The root
preferred width is 440 DIP; dimension/margin fields and footer use compact minima.
The final physical form is fitted without clipped fields or stretched footer buttons;
the dimension separator is centered in XML rather than by C++ positioning.

The read-only video seam forwards VideoSession::Details by value. The extended
VideoResolution carries actual GetRealColorSpace semantics, not the script's
render override. Missing details yield no video reference rather than an invented
matrix. Existing Script Properties reference equality now also includes that
source matrix, so its existing E2E must be rerun during central validation.

## Atomic document adapter

The adapter checks the expected revision and rejects invalid enum selections,
nonpositive dimensions, unsupported manual margins, and nonpositive/overflowing
margin-adjusted dimensions before shared arithmetic. It does not clamp or change
the shared resampling algorithm. Existing font preview is retired before preparing
a detached committed-data copy. AssFile copying generates new dialogue IDs, so
the copy's IDs and Row values are explicitly restored before the shared operation.
The shared operation and its own Commit run only on that detached file.

A complete Info/styles/events comparison suppresses identical-result history.
Before publication the current bookmark is captured. Prepared Info and style
lists are swapped into the live file; each prepared AssDialogueBase is swapped
into its existing live dialogue object, guarded by a compile-time no-throw trait.
This keeps live dialogue addresses, IDs/order, noncontiguous selection, UTF-16 caret
bookmark and folding cached pointers intact. It does not swap the whole AssFile:
Properties, attachments, extradata and folding ownership remain live. The one
existing RecordChange call carries SCRIPTINFO, STYLES and DIAG_FULL, with no
amendment, so dependent Manager/editor views receive the actual transaction.
There is no const_cast mutation of a borrowed document and no new history framework.
This is one prepared publication and one normal history transaction, not a strong
rollback guarantee for allocation or listener exceptions after publication begins.
RecordChange retains its existing failure semantics. Shared resampler extreme
scaled-value narrowing remains an existing limitation; this port does not change
that algorithm or claim INT_MAX inputs make every style/tag multiplication safe.

## Prepared representative HTTP E2E

Build `gacui-resample-windows-automation-smoke` in the normal opt-in automation
configuration. From the repository root run:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-windows-automation-smoke.ps1 `
  -Executable build-dir/RelWithDebInfo/gacui-resample-windows-automation-smoke.exe `
  -ArtifactsRoot build-dir/artifacts -Scenario resample -Transport http
```

The fixture loads the repository-relative complex Unicode ASS and writes a finite
YUV4MPEG video into its isolated artifact directory. It uses the actual Workspace
video provider/open/playback route and actual bound Resample toolbar control,
not a fabricated video reference. The fixture uses the production
CreateFileDialogService with its owned lifetime. Actual Video menu and Open item
input opens the stock SDK file picker through the mandatory FakeDialogService;
the native-boundary observer delegates CreateOpenFileDialog/ShowFileDialog without
supplying paths or acceptance results. After runtime initialization, the isolated
profile's normal Path/Last/Video option is seeded with the dynamically computed
artifact directory. The actual SDK selected folder is observed and checked
against that directory. HTTP types the bare filename resample.y4m and clicks
actual Open; the returned accepted full path must equal the generated asset.
There is no view-model folder setter or canned path/acceptance result. This is SDK-native
service substitution, not Win32 shell-file-picker acceptance. Only actually
hosted/open/visible controls are published. Actual native IDs and
exact target bounds are cross-checked against Controls before IO, including the
Video popup host; blank popup captions are not used as an identity substitute, and every IO must return Queued followed by its
observed effect. Requests/observations have five-second deadlines inside the
ninety-second supervisor budget. No readiness sleeps, tolerance widening, or
mutating retries are added.

The scenario covers no-video defaults, invalid/overflow text, From Script matrix
reset, Cancel, identical-result OK, actual loaded-video defaults, From Video matrix
reset, playback-to-command Stop, all AR choices, asymmetric/symmetric margins and
Cancel. A dedicated actual HTTP F9 key-up fixture hook creates one ordinary
committed Title edit while the modal form is open, modelling an external document
change. Actual OK must then reject the stale revision without partial resampling;
actual owner Undo returns the complete baseline. A separate actual HTTP F8 hook
closes the real loaded provider while the modal form is open. Actual OK must
reject that stale video reference without changing script/history; actual owner
video Open reloads the real file afterward. F8 and F9 exist only in the fixture,
not production, and does not fake the rejection or its history.

The applied oracle is independent: source 300x200 plus margins 10,10,20,20 gives
320x240; destination 640x480 yields a uniform factor two. TV.601 to PC.601 neutral
RGB conversion uses the standard limited-range identity 16 + 219*c/255, rounding
to the nearest byte (128 becomes 126, black becomes 16, white becomes 235). Complete
literal expected styles, pos/move/rectangular and vector clips, drawing text,
fontsize, margins, colors and all script headers are specified without calling
the tested resampler. Original dialogue times, move times, actor/effect/style
names, template-comment data, IDs, Row values, active/anchor rows, selection and
a UTF-16 bookmark spanning CJK and an emoji are compared in full. A collapsed
fold boundary pair and referenced custom extradata are part of the ASS seed;
complete entries and per-event extradata IDs must survive Apply/Undo/Redo. Apply
also must retain the actual live dialogue addresses used by the folding cache.
The GacUI grid has no public fold-view projection, so temporary fold expansion/
view state is not directly observed. A nonempty attachment scenario is not covered. Actual Apply must be one transaction; actual owner registered Ctrl+Z/Ctrl+Y
native key gestures (not hidden menu-item clicks or direct document methods)
restore the entire baseline/result. Identical-result OK must retain pending Redo
at a clean checkpoint and dirty/history/revision at the committed checkpoint.
Reopen must load the committed script and
unchanged real-video reference. Dirty owner Exit requires real SDK discard No,
returned synchronous request and actual normal process exit.

A pure-read GlobalTimer publishes immutable strict-JSON snapshots and complete
final data. Only dedicated actual HTTP F10 key-up hooks call CaptureWindow; the
driver waits for capture completion before any next mutation. Prepared captures
cover no-video defaults, the populated manual form and reopened state. The final bitmaps were inspected; source-only generation was not used as
acceptance. Failed XML generation/runtime and input-contract artifacts remain
separately preserved with their exact source/binary identities.


## Validation and limits

The final native-input scene uses only hosted production menu/toolbar controls,
stock SDK file/message decisions and owner Ctrl+Z/Ctrl+Y. File-request acceptance
is reset at each entry and normal-return counters do not count exception unwind.
SDK exceptions retain their real messages rather than an unknown fallback.
Observation stays read-only; captures are explicit completed F10 actions.

The registered Resample HTTP scene and directly related Script Properties,
Document Ops, Playback, Media Commands, Workspace, Editor and Styles Manager
suites pass under the normal configuration. A rebuilt full C++ producer and fresh
180-second inactive-desktop gate report 2825 cases, 2789 passes, 36 existing
skips and no failures/errors. Six changed CPP files ran separate-database tidy;
new modernize/performance findings were corrected rather than suppressed.
The shared resampler, parser/time arithmetic and existing framework contracts
were not changed. The detached-pane lifetime defect exposed by Playback was
repaired in a separate commit and is documented independently.

Final reproducible scene evidence is retained under
build-gacui/artifacts/gacui-automation-resample-http-c44130d1fe574ece8929143b2586cf6c.
