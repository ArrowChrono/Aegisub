# Align subtitle to video by key point

## Port boundary and interaction

The existing `time/align` toolbar route now opens an XML/`ez:Layout` modal form.
It reuses NumericSpinner, ColorSwatchButton and the custom ColorPicker (RGB only).
The preview is a frozen raw decoded frame at the requested anchor, without subtitle
rendering. It is aspect-fitted with black letterboxing; clicks in the borders do
not sample pixels. Click/drag updates coordinates and RGB; double-click accepts.
Coordinates start at zero and color starts white, matching wx without implicitly
sampling the initial point. Invalid numeric text is retained and disables OK.

Tolerance, fade detection and tag-rounding options persist on Cancel/close too.
The existing maximized preference is read but not rewritten, as in wx. No extra
provider or scanning controls are introduced. The existing progress view supports
both its unchanged cancelable SceneChange mode and a passive noncancelable Align
mode. The latter displays Working rather than invented numerical progress; its
Escape/caption close cannot dismiss a physical scan still in progress.

## Timing and document publication

The port uses the shared key-point scanner with wx scan step 1, bounds tolerance 5
and a two-second fade search window bounded to 1..240 frames. START/END determine
the subtitle range; EXACT boundaries determine fades. Rounding to 10 ms affects
fade tags only, not event boundaries. Frame-zero negative START is clamped by the
existing ASS time representation only at event publication, not prematurely in
fade computation. The withdrawn Exact-duration and grid-rounding changes are not
restored.

A scan freezes source generation, timing revision, document revision, active-line
identity and original text. Late results cannot apply to a changed source or
subtitle. Physical scanner ownership lasts until it returns; internal cancellation
invalidates publication but is not a newly invented per-frame cancellation API.
Provider reads and timecode/keyframe mutations cannot overlap the physical scan.

Only the active line changes even when several rows are selected. Timing/audio
drafts block entry, including valid drafts, rather than silently discarding them.
Pending actor/effect/layer/margin text survives refresh. Text storage is prepared
before mutation; exact millisecond equality, not centisecond-projected time
comparison, determines a no-op. A change creates one history entry; a no-op creates
none. Undo/Redo retain row identity, order and unrelated fields.

## Shared repair, separately reviewed

Overflow repair was implemented in the exp main checkout as
`2222202c16a5d7897bf39a1433fe21ab8e95dc51`, then cherry-picked as `4990f5676`.
It remains independent of this Gac port. It rejects unrepresentable event/fade
results before mutation and uses checked frame/time APIs plus wide intermediate
arithmetic. A representable final END remains supported even if the next EXACT
boundary is not representable. Valid rounding and tag behavior remain unchanged.
The original unchecked alignment chain was introduced by
`3cf3993e77c3e114642ab5073e5a17a35d932e6b`.

## Reproducible verification

Build `gacui-workspace-smoke` with the current resource graph and run the existing
`tests/smoke/run-gacui-runtime-smoke.ps1` with Suite workspace and a 120-second
bound. The native scene uses an owned inactive desktop and targeted native input,
not global keyboard/mouse input or the user's clipboard. It writes original BMPs,
result text, supervisor metadata and timing/fade TSVs under the requested artifacts
root. Production automation is restored OFF after fixture verification.

The scene covers real CFR and irregular VFR decoding, frozen preview sampling,
letterbox rejection, spinner validation, options on Cancel, ColorPicker Cancel and
Accept, noncancelable physical progress, actual stock mismatch acknowledgement,
active-only publication, no-op/history and Undo/Redo. Pixel inputs target pixel
interiors so fractional-DPI quantization does not turn a boundary into its neighbor.
The stock-message capture waits for the SDK's layout-fulfilled signal rather than
capturing the constructor-sized first swapchain. It does not resize the dialog.

The real gradient fixture has 90 frames at 24000/1001 fps. Its independently
specified oracle is event range 230..2690 ms, raw `\fad(813,813)` and rounded
`\fad(810,810)`, with unchanged event boundaries. The plateau oracle is CFR
140..340 ms; irregular VFR is 153..353 ms (grid projection 150..350); the first
frame event begins at zero. Existing snapshots verify IDs and all unrelated fields.

Full C++ integration results are in
`build-dir/tests-runtime/align-integrated-full-results.xml`: 2861 cases, zero
failures/errors, 23 conditional skips. The associated inactive-desktop supervisor
is `build-dir/align-integrated-full-desktop.json` (180-second bound).

Media regressions include 17 Video Session cases with SceneChange and 11 Video
surface cases. The real 10000-frame SceneChange HTTP scene is
`build-gacui/artifacts/gacui-automation-scenechange-http-7ece24784e6b4b6fad8c014dfea8f815`.
It verifies successful generation, actual nonzero-progress cancellation by button,
Escape and caption, locked publication failure and successful recovery. Primary
review of all six originals confirms complete messages/buttons and the unchanged
full-width determinate bar and compact Cancel.

An initial SceneChange run under an extra nested artifact directory failed because
the 252-character staging path plus `agi::io::Save`'s 13-character temporary suffix exceeded the legacy path limit (`libaegisub/common/io.cpp`). It remains a failure; the
accepted invocation uses the existing runner's ordinary artifacts root without
changing production behavior or assertions. This pre-existing shared path boundary
is not repaired as part of a Gac-only UI port.

## Coverage limits

Modal command guards and generation/revision checks are reviewed, but this UI
scene does not dynamically destroy the owner or replace the source inside the
nested error loop. No all-DPI/monitor, active lock/unlock, every decoder/backend,
or other-platform matrix is claimed. Earlier failed or first-frame clipped
captures are not accepted visual evidence. Final accepted workspace artifacts and
static-analysis results are recorded below.

## Final acceptance

The accepted workspace run is
`build-gacui/artifacts/align-observer-lifecycle-fixed/gacui-workspace-e9784d05fa8c4911ad0c90e93fee42cc`:
28 PASS entries, normal exit, approximately 11.1 seconds within 120 seconds.
Primary review inspected current options, passive progress, settled stock mismatch,
gradient preview and both actual fade-result originals. The mismatch message and
OK are complete in the settled 560x180 capture. Earlier clipped captures and the
fixture lifecycle failure are not accepted runs.

CDB with matching PDBs identified the fixture lifecycle failure as detaching a
WindowClosed handler from inside its own linked-list dispatch. The observer now
only clears the window pointer during that callback and releases timers/tokens
after the SDK modal call returns. The stock production dialog remains unchanged.
Debug evidence is retained under
`build-gacui/artifacts/align-observer-cdb-5e6311c27be54207bd15daef54a69307`.

The final Video Session rerun is
`build-gacui/artifacts/align-final-media/gacui-video-session-9ee29dc7c8c341d99fec48d2e7d9d6b3`.
Full-rule clang-tidy covered nine changed translation units and rechecked affected
units after corrections. Logs are in
`build-gacui/artifacts/align-to-video-static`; no owned new modernize/performance
warning remains. Existing/vendor warnings are not represented as a warning-free
repository. Normal production configuration/build logs are
`build-gacui/align-production-configure.log` and
`build-gacui/align-production-build.log`.
