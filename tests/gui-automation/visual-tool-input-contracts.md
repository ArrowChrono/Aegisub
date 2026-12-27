# Visual-tool native input contracts

Run from the repository root with a Windows .NET 10 SDK and a built Aegisub GUI-test host. These drivers are standalone executable E2E programs, not `dotnet test` projects. They use an isolated profile and generated ASS fixture; pass a repository-relative video path. Output must be a new artifact directory. Do not run multiple native-input drivers concurrently.

```powershell
dotnet build tests/gui-automation/visual-tool-drag-uia.cs -o build-dir/artifacts/input-contract-driver --nologo
& build-dir/artifacts/input-contract-driver/visual-tool-drag-uia.exe `
  --exe build-dir/RelWithDebInfo/Aegisub.exe `
  --video build-dir/artifacts/visual-tool-drag/baseline-640x480-square.mp4 `
  --artifacts build-dir/artifacts/input-contract-drag-pos-libass `
  --input-contract drag-pos --subtitle-provider libass --timeout-seconds 20
```

The video in this example is an existing generated fixture, not a checked-in asset. Supply another repository-relative 4:3 video if absent. The contract requires a 4:3 canvas of at least 320 by 240 pixels. The chosen executable must have its runtime dependencies available; CSRI additionally requires the user's existing compatible renderer, which the test does not install, rebuild, or replace.

## Embedded canvas after the linked-files prompt (manual)

Use a fresh profile with linked-file loading set to Ask and detached video off. Open an ASS file and a video together on the command line. The ASS file must have no linked video. Use a 640 by 480 script and video with a visible event containing `\clip(m 20 20 l 320 20 320 320 20 320)`.

1. Decline the prompt to unload video. Keep the video embedded and leave the window at its startup size.
2. Select Vector Clip in the left toolbar and drag the first node. Check that the node and the first coordinate pair in the edit box move together. Undo once and verify the original clip.
3. With the canvas focused and IME composition inactive, press `H` and `J`. Check the selected toolbar button and verify that neither letter enters the event text.
4. Repeat with a fresh process and accept unloading. Verify that the canvas stays hidden. Open the video alone and check that the toolbar and canvas respond.

## Vector snapping (manual)

Use a 640 by 480 script with `\clip(m 100 100 l 300 300 m 100 300 l 300 100 m 400 100 l 500 160)` on a visible event. Save a baseline before enabling snapping.

1. Press H and J on the canvas. Verify that switching tools and toggling snapping leave the text unchanged. Vector Clip starts with snapping off. Enable it, then drag the point at (400, 100) to within five display pixels of the crossing at (200, 200). Check the intersection marker while held, immediate clip update and marker removal on release. Undo once. Repeat with Escape during the drag.
2. Copy the clip to a drawing draft. Enable Snapping and open Snap targets. Check that nodes, canvas, grid, extrema and intersections are enabled, with tangents and inflections off. Disable the grid and repeat the drag. Check local Undo and Redo. Hover the pen near the crossing and click. The new endpoint should match the guide without splitting either crossed segment.
3. Repeat at another zoom. Shift constraints and multi-point translations must preserve the shape. Cancel the draft and compare the saved event with the baseline. Repeat and Apply to check explicit writeback.

## Toolbar width after a tool change or resize (manual)

Use a 640 by 480 video with DPI scaling of the video disabled. Set the zoom after opening the video to avoid startup auto-fit. Check each step before causing another layout. In both attached and detached windows, the main tools start at the top and the subtools end immediately above the seek bar, whether stacked or in two columns.

1. At 100% in a 1280 by 900 window, switch from Cross to Vector Clip and back. Repeat with Rotate Z. When the subtools disappear, verify that the edit box regains its original width and no gap remains to the right of the canvas.
2. At 150% with Vector Clip selected, resize from 1600 by 1050 to 1600 by 680 and back. Verify that the subtools move to a second column and back. The canvas must stay 960 pixels wide at both heights, with its right edge flush against the video panel.
3. With the default edit pane height and Vector Clip active in a 1600 by 1050 window, zoom from 100% to 150%, back to 100%, then to 50%. Check that the pane returns to its original height at 100% and shrinks further at 50%. Switching to Cross and back must leave the same height.
4. At 100%, drag the splitter down until both toolbars stack, switch to Cross and back to Vector Clip, then drag the splitter above the bottom of the canvas. The pane should stop at the original 100% height with two toolbar columns.
5. Detach the video, shrink the window to 400 by 300 DIP and switch between Vector Clip and Rectangular Clip using the main toolbar. Verify that both buttons remain reachable. Reattach and drag a vector node.
6. In Vector Drawing, create a rectangle and drag the middle of its top edge diagonally in both directions. Capture frames during motion and while holding still before releasing. The shaded fill and outline should travel together and settle at the pointer without another mouse event. Repeat at a different zoom, with rendered preview and on the no-video canvas. Check wireframe feedback, Escape during the drag and one Undo after release.

   With **Pen** on an empty draft, drag from (130, 240) to (190, 180). Check that the first outgoing handle follows the drag and remains visible on release. Add an anchor at (300, 240) and drag to (300, 130). The highlighted square should follow the pointer while the incoming control sits at (300, 350). Move the pointer away after release. The outgoing guide should stay at (300, 130) until the next segment uses it. Start that segment, press Escape and check that the previous guide returns. Check draft Undo and Redo, then switch to Drag and verify the guide disappears without moving the curve. Repeat with Shift to check that the guide follows the constrained direction.

7. Use the star and disk from `PathLayout.LiveDifferenceKeepsPreviewAcrossSubpixelIntersections` at 100% zoom. In a Live difference group targeting a new drawing, move the disk by (10, 0), (10, 1), (11, 0), (48, 0), (48, 1) and (49, 0) script pixels from its original position. Check that the shaded area stays visible throughout. Release at (10, 1) and check the short-edge warning and disabled Apply. Move to (11, 0) and check that Apply becomes available. The document must remain unchanged until Apply.
8. With the drawing workbench active, verify that none of the main visual modes is checked. Hold the pointer still and check that idle events do not repeatedly resize the canvas. Switch to Standard, Drag, Vector Clip and Rectangular Clip. Only the current mode should be checked, including after clicking it again.

9. Repeat the Live drag with the 400-edge star, disk and nine rectangular holes from `drawing_document.live_difference_with_disjoint_cutters_keeps_all_holes`. Start the disk at its untranslated position and drag through offsets (8, 0), (8, 1) and (9, 0). Verify the nine holes, the disk cutout and the surrounding fill. Test Escape and focus loss with motion pending. Send a button-up at a different position without a final move. One draft Undo and Redo should restore the original and final shapes.

10. With video paused, drag a Live operand through several new subtitle versions. Verify that the frame number and both time fields stay unchanged and that repeated presentations of this frame do not trigger synchronous time-field repaints. Change the active line without seeking and check the relative times. Edit its timing and check them again. Step forward and back with the frame input focused. An unedited input should follow the video, a pending jump target should survive a presentation, and leaving the field should restore the presented frame.

For paired drag measurements use the same GPU, backend, zoom and viewport. Use the 100-edge star and disk from step 7 on a 640 by 480 canvas at 100% zoom. After creating the Live group, select **Drag** on the drawing subtoolbar. Before each press, verify that Drag is checked, Pen is unchecked and the start point hits the canvas. A Live group status message alone does not establish the active tool. On Windows, a synthetic menu command can leave Pen active. Read back both buttons with `TB_ISBUTTONCHECKED` and reject the run if either state is wrong.

At 60 Hz, start on the disk arc at (266, 176) and drag to (326, 176) over two seconds. Reverse from that endpoint over another two seconds. Repeat the round trip at 120 Hz. Alternate the vertical offset between one and zero pixels. Verify that the whole disk translates and the star stays fixed. The disk's rightmost anchor should move from (420, 240) to (480, 240) and back. In a diagnostic run, check all 13 selected disk handles and compare the anchor with the latest processed pointer displacement, including button-up. A single added node followed by a curve once movement exceeds three pixels indicates a Pen gesture. Exclude it from operand timings.

Record the input timestamps, release time, submitted content versions and matching presentations. Report P95 and P99 intervals for completed renders and new content separately, count intervals over 25 ms and check the final version. Only associate input and submission timestamps by index on one-to-one runs. Report coalesced inputs and unmatched versions separately. Include the time from button-up to final presentation. Application trace timestamps exclude physical scanout.

For a cross-thread stall, repeat the same trajectory with tracing on, off, off and on. Keep an independent in-memory record of input times, successful new-frame presentations and content versions in every run. On Windows use QPC, record thread IDs and cycle counts around trace lock acquisition, batch writes and stream flushes, and sample thread states from another process. Save the buffer before closing the test host. Check trace coverage against this record, including any unwritten tail. Keep all long intervals and report interrupted runs separately.

Trace timestamps can precede lock acquisition. File order alone cannot distinguish slow I/O from a descheduled lock owner. For a diagnostic build, compare a one-time worker delay inside a full batch with the same delay immediately after unlocking. Compare UI lock waits and submissions during the delay as well as presentation gaps. Keep induced delays separate from natural samples.

## Cases and independent oracles

| Cases | Behavior checked |
|---|---|
| `rect-fractional-edge`, `vector-zero-level` | At the same handles as `rect-corner` and `vector-node`, reject the press without capturing the mouse, dirtying the document or changing saved ASS |
| `drag-pos`, `drag-move-start`, `drag-move-end`, `drag-org`, `rotate-z-origin`, `rotate-xy-origin`, `rect-corner`, `vector-node` | Release with a unique final coordinate equals a reference containing that terminal motion; return to start; Shift constraint; no-motion feature click; exact one-Undo restoration |
| `hold-rotate-z`, `hold-rotate-xy`, `hold-scale`, `hold-rect` | Existing hold release semantics equal explicit terminal motion and restore with one Undo |
| `freehand`, `freehand-smooth` | A short release tail below the normal sampling distance still ends at the release coordinate, within one script unit of native pixel quantization; exact Undo |
| `rapid-` plus a paired feature case (all feature cases above except `vector-node`) | A displayed old handle selects the live semantic feature; a new relative delta accumulates on the latest model; two independent Undo boundaries |

The endpoint and Shift gestures require a modified frame before saving both the explicit-motion reference and the release-only result. Save and Undo read the frame selected at startup. `save-evidence.ndjson` records the selected frame and refreshed process window, both titles and modified flags, toolbar command invocation and return, file size and UTC write time. A skipped save is explicit. An invoked save requires a clean frame and a newer write time before rereading the ASS. Match `t_monotonic_ns` against `visual_tool.commit` in the profile’s `trace.ndjson` on Windows. A commit scope alone cannot establish persistence. Compare the saved style/event document and its one-Undo snapshot even when file sizes match.

Each ordinary case generates 48 ASS events, preserves unrelated tags, styles and dialogue bytes, and compares the saved style/event document. The edited tag may move within the override block, but it may not be removed or duplicated; reference-versus-gap and Undo comparisons remain exact. The fixture contains one active edited line, not a multi-selection stress test. It uses explicit tags; it does not directly establish implicit-position materialization behavior.

Rapid cases require an exact trace witness: startup and restored baseline displayed, the sequential reference Final displayed before its next press, and no packet from the first rapid gesture displayed before the next press. If the renderer finishes before that press, the result is `prerequisite-inconclusive`, **not pass and not a proven product failure**. Do not repeat until a lucky run passes. The initial top-level window PNG is setup diagnostics only, not a pixel-coherence oracle. Trace presents are application-side successful Swap markers, not physical screen latency.

Run both `libass` and `CSRI/pf-xy-vsfilter_textsub` explicitly. Saved provider selection must equal the requested provider. The shared driver has a total watchdog of `max(120, 6 * timeout-seconds)` seconds. A supervising process should add a small bounded cleanup allowance. A failed capture may indicate an unsolicited native motion; preserve and inspect trace rather than assume the intended feature was never captured. Raw window-message input does not suppress real system mouse messages.

## Draft history

Use the MotionTrack ROI command below with `--draft-history` for the main window and `--draft-detached` for detached video. Use a fresh artifacts directory for each run. Before testing history, the `plane-rows` probe mounts each perspective mode twice, checks the canvas and sizer after switching tools, and exercises the wx DPI event with an oversized label. Attached video also zooms to 150% and back to 100%. The private desktop history probe creates a document Redo, checks empty and populated drawing and measured perspective histories, invokes the Edit commands and a custom F8 binding, then returns to subtitle editing and replays the original document change. Both canvas cases cancel a drag with Escape, finish a drag, and verify that one document Undo restores each Apply. The drawing inspector checks native text Undo. A vector clip drag checks direct publication. The measured perspective probe checks Escape recovery from a rejected outline and keeps Redraw empty across file and coordinate refreshes. The tracking run reverses and replays Undo repair with focus on the timeline.

Modeless inspectors can implement `DraftHistoryTarget` from `src/draft_history_target.h` on their window. Commands resolve the focused window or visual tool on every call. Editable text keeps native Undo and Redo. Store values in `aegisub::editing::DraftHistory<T>` from `src/editing/draft_history.h`. Record the previous value after a successful edit, use `Undo(current)` and `Redo(current)` to obtain the optional replacement, and call `Clear()` when changing sources or installing a commit. See `drawing_document.draft_history_bounds_branch_and_handoff` for capacity and branching. Seeking within a static line preserves the outline. Replacing a track clears its history and unbinding a line removes only that line's edits. Standalone perspective and vector clipping still commit directly.

## MotionTrack ROI

```powershell
dotnet run --file tests/gui-automation/motion-track-roi-input.cs -- `
  build-dir/RelWithDebInfo/Aegisub.exe `
  build-dir/artifacts/visual-tool-drag/baseline-640x480-square.mp4 `
  build-dir/artifacts/input-contract-roi-libass libass
```

Use a fresh directory under `build-dir/artifacts` for each private desktop run. Add `--toolbar-native` after the provider for the private toolbar check (`PrivateDesktopMouse`). Only `--toolbar-only` uses the interactive desktop to test UIA Invoke independently. Each toolbar run opens the plane editor, checks the selected Static perspective subtool, selects Motion Track and toggles Defocus and Template refresh on the toolbar. Defocus starts off. Similarity keeps Defocus available for a rectangle and hides Template refresh. Perspective hides both controls. Returning to Position only restores both values. Check that the Template refresh preference persists and the sampling and output dialogs are absent. The gesture run sends native mouse messages to the center of the same UIA button on the application's toolbar.

The `toolbar` array in `result.json` records the button, process, parent, enabled and offscreen states, input method and whether the button center hit the toolbar on the desktop. `InputReturned` records completion of the input call. The visible Start tracking button supplies `TrackingButtonHandle`. A separate Motion Track window fails the check. A timeout after Invoke alone cannot establish that the application received the command.

Use `--track` with a stationary, nonrepeating textured 640×480 clip lasting at least one second and a separate output folder. Encode the first second as a single GOP. An intermediate keyframe is a scene boundary that prevents interval repair. Both `--track` and `--layout-first` send `WM_KILLFOCUS` mid-drag and require capture to be released before the late button-up. The `--track` run records row, canvas and timeline sizes, visible controls and selections in `toolbar.ndjson`. It folds Defocus and Model into More, changes both, switches modes at the same width and restores the row. It then repeats the timeline transition, changes smoothing while the Lock menu item is highlighted and checks that the old action cannot lock the new plan. With a rejected outline, Apply must stay disabled in More.

The `--track` OpenGL run tracks the region, checks automatic selection of All frames and tests precision and deviation in Output settings. It cancels and saves toolbar debug exports and checks that the saved data uses the accepted precision and ROI. A test menu exercises the configurable plane commands. The driver cancels numeric range selection and timeline drags with Escape and focus loss, then drags backwards between two tracked frames without a final motion event. The wx boundary dispatches the configured F9 shortcut and checks that arrows and Shift+arrows move the start and end independently. It moves the outline inside the range, undoes the repair without changing the document, returns to the whole track, toggles Lock target view and inverts the bottom edge. It checks that the tool explains the rejection, keeps Lock target view available and disables Apply. Dragging the rejected edge back without a terminal mouse move must restore Apply before the driver resets the layout. It then changes the translation in the native text editor, waits for Apply without a manual layout update, changes the pending direction and model, checks that Apply and layout edits remain available, resets the choices and undoes the text edit. The stale track must block Apply and allow End tracking without a document change. The profile records video timings under `user/perf-sessions`.

Use `--unbind` with the same stationary clip and both lines selected. Cancel the configurable removal command and verify Apply remains available. Open More in layout, highlight Remove current line from group and confirm removal. Each confirmed removal must return to sampling in Motion Track. The Sample toggle appears only while a track remains. Check that the remaining line can still be applied after the first removal and that the coverage timeline disappears after the last. Track both lines again, cancel End tracking in layout and confirm it in sampling. The document must remain unchanged.

Use `--autohide` with an 816×480 stationary textured clip of at least one second to keep Reduce jitter and Export visible. The driver selects Similarity and Compact output, toggles Reduce jitter on and off outside the canvas, then dispatches a leave and twelve successive moves at the wx boundary per visit. This avoids extra native leave events from the private desktop. `reentry.json` records the time windows and trace counts. Each return must request feedback once and draw the live overlay. With a different model queued, the driver checks the independent Follow scale and Follow rotation controls, cancellation and the exported settings.

Use `--layout-first` with the same stationary clip to move the text 30 pixels right before tracking. The driver drags a temporary static outline twice, checks the bound line remains unchanged and switches back without writing, checks that the inactive sampling rectangle cannot capture a drag, selects Sample region, moves the rectangle, checks the written position and verifies that Apply stays disabled for the installed plan even after cancelling End tracking. The driver focuses the subtitle editor before each document Undo and restores the tracked layout and the original static drag separately.

The ROI driver sends native input and reads the origin and dimensions from the sampling toolbar. It checks Band, Move, crossing Resize, no-motion resize near a grip, return to start, release-capture and capture cancellation against independent exact rectangles. It verifies that the ASS document is unchanged; ROI edits are not subtitle Undo operations. It writes `result.json`, per-case window PNGs and UIA evidence, and has a 180-second total watchdog (30 seconds in `--inspect` mode).

## Scope

These tests establish model and input semantics, not smoothness. They do not replace paired performance measurement, real pointer-to-screen measurement, or all-tools manual acceptance. Custom Cross/Measure/Perspective handlers and cross-active-line multi-selection regrab are not directly exercised by these new cases. Existing C++ lifecycle tests and WGL smoke remain necessary for queued Final, invalidation and overlay pixel behavior.