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

## MotionTrack ROI

```powershell
dotnet run --file tests/gui-automation/motion-track-roi-input.cs -- `
  build-dir/RelWithDebInfo/Aegisub.exe `
  build-dir/artifacts/visual-tool-drag/baseline-640x480-square.mp4 `
  build-dir/artifacts/input-contract-roi-libass libass
```

Use a fresh directory under `build-dir/artifacts` for each private desktop run. Add `--toolbar-native` after the provider for the private toolbar check (`PrivateDesktopMouse`). Only `--toolbar-only` uses the interactive desktop to test UIA Invoke independently. Each toolbar run opens the plane editor, checks the selected Static perspective subtool, selects Motion Track and toggles Defocus and Template refresh on the toolbar. Defocus starts off. Switching away from Position only hides both controls and switching back restores both values. Check that the Template refresh preference persists and the sampling and output dialogs are absent. The gesture run sends native mouse messages to the center of the same UIA button on the application's toolbar.

The `toolbar` array in `result.json` records the button, process, parent, enabled and offscreen states, input method and whether the button center hit the toolbar on the desktop. `InputReturned` records completion of the input call. The visible Start tracking button supplies `TrackingButtonHandle`. A separate Motion Track window fails the check. A timeout after Invoke alone cannot establish that the application received the command.

Use `--track` with a stationary, nonrepeating textured 640×480 clip lasting at least one second and a separate output folder. Both `--track` and `--layout-first` send `WM_KILLFOCUS` mid-drag and require capture to be released before the late button-up. The `--track` OpenGL run tracks the region, checks automatic selection of All frames and tests precision and deviation in Output settings. It cancels and saves toolbar debug exports and checks that the saved data uses the accepted precision and ROI. A test menu exercises the configurable plane commands. The driver cancels numeric range selection and timeline drags with Escape and focus loss, then drags backwards between two tracked frames without a final motion event. The wx boundary dispatches the configured F9 shortcut and checks that arrows and Shift+arrows move the start and end independently. It moves the outline inside the range, undoes the repair without changing the document, returns to the whole track, toggles Stabilize view and inverts the bottom edge. It checks that the tool explains the rejection, keeps Stabilize view available and disables Apply. Dragging the rejected edge back without a terminal mouse move must restore Apply before the driver resets the layout. It then changes the translation in the native text editor, waits for Apply without a manual layout update, checks that changing the tracking model disables Apply, restores the last track and undoes the text edit. The profile records video timings under `user/perf-sessions`.

Use `--unbind` with the same stationary clip and both lines selected. Cancel removal and verify Apply remains available. Use the Unbind command when the button is under More. Each confirmed removal must return to sampling in Motion Track. The Sample toggle appears only while a track remains. Check that the remaining line can still be applied after the first removal and that the coverage timeline disappears after the last. The document must remain unchanged.

Use `--layout-first` with the same stationary clip to move the text 30 pixels right before tracking. The driver drags a temporary static outline twice, checks the bound line remains unchanged and switches back without writing, checks that the inactive sampling rectangle cannot capture a drag, selects Sample region, moves the rectangle, checks the written position and undoes the tracked layout and the original static drag separately.

The ROI driver sends native input and reads the origin and dimensions from the sampling toolbar. It checks Band, Move, crossing Resize, no-motion resize near a grip, return to start, release-capture and capture cancellation against independent exact rectangles. It verifies that the ASS document is unchanged; ROI edits are not subtitle Undo operations. It writes `result.json`, per-case window PNGs and UIA evidence, and has a 180-second total watchdog (30 seconds in `--inspect` mode).

## Scope

These tests establish model and input semantics, not smoothness. They do not replace paired performance measurement, real pointer-to-screen measurement, or all-tools manual acceptance. Custom Cross/Measure/Perspective handlers and cross-active-line multi-selection regrab are not directly exercised by these new cases. Existing C++ lifecycle tests and WGL smoke remain necessary for queued Final, invalidation and overlay pixel behavior.