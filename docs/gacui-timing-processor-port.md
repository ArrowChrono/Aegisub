# GacUI Timing Post-Processor port

The unmerged [UI-07 candidate](gacui-default-tool-menus.md) now adds the default
menu entry through the existing command/owner. Its focused Windows GUI cases pass;
the older entry-scope evidence below is not reused as a candidate pass.

The production `tool/time/postprocess` command and main toolbar button open a
modal Timing Post-Processor. The ez XML resource retains the wx grouping: styles
and All/None on the left; Options, Lead-in/Lead-out, adjacency thresholds and bias,
keyframe thresholds, and the standard OK/Cancel/Help row on the right.
Threshold inputs follow the wx plain integer-text field convention; there are
no spinner buttons or custom Up/Down increments. Standard native textbox arrow
behavior is retained. A window-owned KeyboardShortcuts manager intercepts only
Enter and Escape before the textbox default handler, so Enter accepts and Escape
discards even when a numeric textbox owns focus. The manager is reset before
native window teardown. Invalid, negative,
empty or overflowing input disables OK rather than silently substituting a value.

At source `a69b80fc5` has the real command and toolbar adapter, but no
default Timing-menu leaf for `tool/time/postprocess`. That menu-reachability
gap is separate from the implemented processor and its retained acceptance;
see the [migration ledger](gacui-migration-ledger.md#workspace-commands-and-window-behavior).

## Behavioral boundary

The wx algorithm currently lives in `src/dialog_timing_processor.cpp`, not a
shared core operation. `subtitle_document_timing_processor.cpp` is a Gac-only
adapter which retains that algorithm without altering the wx implementation,
shared AssTime rounding, Framerate START/END conversion, collision predicate,
selection policy, or vendor code.

The adapter excludes comments and unchecked styles, intersects the selected
identities when selection-only is enabled, and sorts by the existing Start
comparison. Before sorting selected-only rows by time it retains wx's pointer
identity enumeration order, including its treatment of equal starts. A selected
eligible line with negative duration aborts before any timing mutation.
Lead-in precedes lead-out; each ignores existing collisions when bounding a new
extension against other eligible lines. Adjacency follows both lead operations,
uses raw milliseconds, distinguishes gap from overlap, and preserves the
truncating `static_cast<int>(dist * bias + 0.5)` conversion even for negative distances.

Keyframe snapping runs last. It preserves nearest-frame tie preference, strict
frame-side conditions, START versus END conversion and the end keyframe minus
one rule. A loaded video's last frame is appended just as in wx. The workspace
supplies the actual VideoSession summary timecodes/keyframes, frame count and
source generation. Without keyframes and loaded timecodes the checkbox is
cleared and disabled, and accepting a different enabled operation does not
overwrite the stored keyframe-enabled preference.

Processing prepares stable dialogue-base copies and writes only Start/End back to the
existing dialogue identities. The existing document history records one
`timing processor` transaction, preserving row selection and text bookmarks.
No effective timing change leaves history and dirty state unchanged. Accepted
settings persist all 14 wx options before processing, as in wx; Cancel, Escape
and native close discard unaccepted settings. The host checks the captured document revision and video source generation in a
typed settings callback before closing the dialog. Success or a no-op closes;
failure leaves the same dialog and input available for correction. Stale guards
retain the original target rather than rebasing onto a changed document/media.
Overflow uses `std::overflow_error` with the same internal diagnostic as wx;
the processor-owned notification shows the verified wx `Invalid timing` title
and lead-range message. Other agi/std exceptions retain their actual messages.

## Repeatable HTTP E2E

With `WITH_SMOKE` and `AEGISUB_GACUI_AUTOMATION_TRIAL` enabled, build
`gacui-timing-processor-http-smoke`. From the repository root:

```powershell
tests/smoke/run-gacui-timing-processor-http-smoke.ps1 `
    -Executable build-gacui/RelWithDebInfo/gacui-timing-processor-http-smoke.exe `
    -ArtifactsRoot build-gacui/artifacts -Port 8901 -CaptureDialogs
```

The runner uses the existing inactive-desktop supervisor and actual
WindowsAutomationService HTTP/native control-tree geometry. It never synthesizes
production Clicked events, writes production controls directly, uses global
input or touches the real clipboard. Fixture setup buttons load the repository
ASS fixture, seed noncontiguous selection through document SelectMouse, and
invoke the production command, Undo and Redo paths. Video metadata is an
explicit 25 fps source fixture, not a decoder integration test.

The independent nine-event ASS literals include three styles, Unicode metadata,
an excluded comment, an existing overlap, gaps, a near-final-keyframe line and
a line beyond the video length. Four literal raw-millisecond arrays cover:

- selection-only and Default style intersection;
- lead-in/out collision limits followed by gap and overlap adjacency, including
  negative-distance truncation to 3876 ms and a 7975 ms sub-centisecond boundary;
- the full lead/adjacency/keyframe pipeline, verifying keyframe snapping runs last;
- keyframe-only snapping, equal-frame no-ops, asymmetric START/END midpoints,
  end keyframe minus one, and appending frame 199 beyond the provided keyframes.

The scenario checks complete events rather than only changed times, one-step
Undo/Redo, preserved noncontiguous selection and caret bookmark, integer
validation, completed native Up/Down gestures proving the threshold is not stepped and the document/history stay unchanged,
textbox Enter/Escape, style All/None, Cancel/Escape, unavailable-keyframe UI,
the final saved ASS and all 14 persisted options. The expected values are
explicit literals; no production timing processor supplies the oracle.

The timer only publishes observed state and cached geometry. Screenshots are
requested through an explicit native F10 key path, and the completion counter
advances after capture succeeds. Each run emits numbered JSON snapshots, an
HTTP request/response trace, final ASS, isolated profile/config, result JSON,
stdout/stderr, fixture result and optional BMP captures. The worker has a
75-second scenario deadline, requests/waits are bounded to five seconds, and
the supervisor has a 90-second total budget.

## Integrated layout and binding boundary

Gap/overlap and bias rows use independent nested layouts inside matching
full-width percentage parent tracks. The SDK merges only single-span column
options across rows; spanning cells do not define those shared tracks.

XML `Enabled-bind` expressions derive threshold and bias availability
from their existing operation checkboxes. The generated Workflow bool properties
`KeyframesAvailable` and `Acceptable` bridge domain availability and validated
acceptance from C++; the host publishes these aggregate states rather than
imperatively enabling individual leaf controls. No additional view-model
framework or duplicated operation state is introduced. Unavailable keyframes
still clear the checkbox, and accepting other operations preserves the stored
keyframe-enabled preference.

These layout and binding changes were regenerated and exercised by the central
acceptance below. Static track checks alone do not establish runtime or visual
success.

The wx UI uses plain wxTextCtrl inputs with wxIntegerValidator, not spinners.
The compact port therefore uses single 80-DIP numeric columns, removes the
spinner wrapper layouts, and leaves arrow-key behavior to native textboxes.
A percentage spacer absorbs extra right-panel height above the footer; the
footer buttons retain 28-DIP minimum height instead of stretching to fill
the style list's height. The root width floor is 700 DIP while content minimum
size continues to protect visibility. The styles list starts at the wx 150-DIP
height convention and its percentage row takes available height; it no longer
forces a large unused right-panel area.

## Exp-first overflow alignment

This source revision follows the verified wx repair in `4a7991cda`:
rounded integer times are widened before lead arithmetic and collision bounds,
and only the final bounded value is range-checked. The shared cause originated
with int lead arithmetic in `a8f7fb667b`, preserved through `f6c3be4776` and
`1c4bb4a0e2`. No shared wx, time/frame, collision, adjacency or vendor source is
modified in this lane. Prepared times publish only after every pass succeeds;
font-preview retirement also remains beyond the failure boundary.

The native scene now reaches a real maximum-int overflow after earlier
collision-bounded candidates have been prepared, checks complete event data,
script/style metadata, existing IDs, selection/bookmark, revision and history,
and corrects the input in the same dialog. A second real overflow after Undo
must preserve the existing redo branch. The SDK FakeDialogService substitutes
only the dialog rendering service and hosts the actual production notification
and OK gesture; this proves hosted automation, not an OS MessageBox rendering.
The local fixture ErrorText extracts real agi/std exception text rather than
changing shared fixture infrastructure or manufacturing failures.

## Valid owner timing draft preparation

The Timing Processor opening boundary rejects incomplete/invalid input first.
A valid pending typed timing or staged batch audio range is then applied through
existing `ApplyDraft(false)` before stopping playback and capturing the revision
and media reference. Its false return means no effective timing change and does
not prevent opening. This is local to Timing Processor; Shift Times, Resample
and Translation Assistant policies are unchanged.

Opening commits a real pending timing edit as its own `edit subtitle timing`
transaction. Cancel and a processor no-op do not undo that already accepted
edit or add a transaction. An effective processor operation adds one separate
`timing processor` transaction, so Undo first restores the prepared range and
then restores the pre-draft model. Completion reloads projection only when the
captured revision changed; Cancel/no-op otherwise refresh state without reloading
the body or timing editors.

The authored native scene types a valid start with the existing five-row
noncontiguous selection, proves no model change while staged, observes the
prepared model upon opening, then checks Cancel, zero-lead no-op, real processing
against independent nine-event literals, and two-step Undo/Redo. The existing
invalid-start branch additionally requires unchanged revision and retained
invalid draft. The staged batch-audio preparation uses the existing ApplyDraft
path but is not directly exercised by this Timing HTTP scene. No new native
scene result is claimed before the root owner's run.

## Pending dialogue identity allocation boundary

The adapter prepares only the filtered original dialogues after applying the
unchanged pointer-order policy and Start comparator. A reserved pending vector
constructs each owned dialogue through `AssDialogueBase const&`, matching the
verified wx repair, rather than cloning an `AssFile`. This constructor does not
allocate a new dialogue ID. Reserve occurs before any pending element exists,
and the vector receives exactly the reserved eligible count, so neither
reallocation copies nor pointer invalidation occur during timing processing.
Final Start/End pairs compare and publish against the matching original index;
metadata and live IDs are not replaced.

The removed whole-file preparation cloned events through the allocating
`AssDialogue` copy constructor. Assigning the original Id to each clone did not
roll back the consumed global next_id values. This is proven through source
constructor/copy-path inspection, not a fabricated native next_id observation.
The existing native scene observes preservation of live IDs, complete events,
metadata and history; it does not claim to observe the private allocator.

## Central integration validation and coverage limits

The production RelWithDebInfo `AegisubGac` and native HTTP fixture were built
against the exp-first overflow repair. The full nine-event native scene passed
on an inactive private desktop with normal exit, including staged valid/invalid
owner timing input, Cancel/no-op, two independent undo transactions, late
maximum-int overflow, processor-owned error acknowledgment, correction in the
same dialog and preservation of an existing redo branch. Fresh native captures
were reviewed for complete grouping, compact numeric inputs, operation-dependent
enablement and Help/OK/Cancel placement.

The ten directly related Timing Processor, Font Collector, Editor, Grid,
Workspace, Timing, Document Operations, Playback and two Translation scenarios
passed together. The complete C++ gate ran 2825 cases: 2789 passed, 36 existing
skips and no failures. Separate-database clang-tidy checked all five changed C++
sources; new owned modernize/performance findings were resolved. The existing
Shift Times exception callback finding is outside the changed lines.

Reproducible evidence lives under the build directory:
`timing-exp-aligned-regressions.log`, `timing-exp-aligned-core-gate.log`,
`timing-exp-aligned-*-tidy.log`, `timing-exp-aligned-final-http.log`, and
`artifacts/gacui-timing-processor-http-*/`. Failed/prior candidate evidence is
retained separately under `timing-evidence/`, not used as this revision's result.

This scene supplies explicit 25 fps timecode/keyframe metadata. It does not
prove real Workspace decoding, external timecode/keyframe-file loading, VFR,
source-generation races, nearest-keyframe tie discrimination, equal-start tie
ordering, bias endpoints, batch audio drafts, native owner destruction, Help or
all DPI/monitor layouts. Negative-duration notification UI is not asserted.
The overflow error uses the SDK-hosted dialog service with actual controls and
OK input, not an OS MessageBox rendering proof. The unavailable-keyframe branch
is exercised through Cancel, not through accepting another operation while
retaining its stored preference. These remain explicit coverage boundaries.
