# Owned-window GPU capture readback

## Scope and root cause

This is Gac smoke-test infrastructure, not subtitle editing or production
renderer policy. `tests/smoke/gacui_window_capture.h` captures the actual owned
window composition on an inactive desktop, not the input desktop or a
post-Present DISCARD backbuffer.

`feb9b3ae5` introduced blocking CPU `Map` inside the render observer. CDB with
matching local symbols found the UI thread waiting in the NVIDIA driver beneath
that `Map` at the original helper line 71. F10 had entered capture but no bitmap
was produced before the existing deadline. Async queue reentry was investigated
but was not the observed blocking location.

Moving Map outside the observer was insufficient: a second live capture found
the same driver wait after the render callback returned. That candidate failed
font/style process deadlines and was not integrated as a complete repair.
Evidence is retained in
`build-gacui/artifacts/capture-cdb-6341b30fc1f646a3ac08fa7c7473e33a` and
`build-gacui/artifacts/capture-picker-cdb-0763cb125e1c40758e2f2f0a54a3a6a7`.
CDB used actual process identity, `.dump /m`, thread stacks and detach.
Debugger attachment changed scheduling; its successful run is diagnostic, not
normal E2E acceptance. The stacks establish readback waiting, not the driver's
private dependency mechanism.

## Final contract

1. Settle the owned layout/tasks using the existing mechanism.
2. In the pre-Present observer, flush D2D and copy the actual target once into an
   independently owned staging texture.
3. Let rendering and the synchronous GlobalTimer invocation return.
4. Establish a five-second steady-clock budget, then flush the D3D immediate
   context to submit the queued copy.
5. Map staging with `READ` and `DO_NOT_WAIT`. Only
   `DXGI_ERROR_WAS_STILL_DRAWING` is pending: sleep one millisecond and recheck
   within the same budget. Other errors propagate immediately.
6. Successful Map writes the existing BMP and is always Unmapped on exit.
   Timeout fails, without rerunning the scene or substituting another image.

COM ownership spans callback return and readback; observer detach remains RAII.
No-copy, render, Map and write errors remain failures. This is bounded GPU
readiness waiting, not assertion retry. The deadline cannot preempt a broken
external API or OS scheduling; process-level watchdogs remain mandatory.

## Actual acceptance

Existing RelWithDebInfo caches built `gacui-font-windows-automation-smoke`,
`gacui-font-picker-smoke`, `gacui-style-editor-smoke`,
`gacui-color-picker-smoke` and `gacui-editor-smoke`.

Without CDB, the four representative CTest scenes passed in 18.67 seconds:
style-editor 5.22, font-picker 4.61, color-picker 5.17 and editor 3.66 seconds.
The original broad font HTTP scenario passed with normal exit and independent
events/history/clipboard/capture checks in
`build-gacui/artifacts/gacui-automation-font-http-502f3af987b948959efb390d78afa6f0`.
The tag-interior production font scenario passed in
`build-gacui/artifacts/gacui-automation-font-tag-interior-http-bb4cc61cb10840da88b1b398be686375`.
Neither runner assertions nor its original deadlines were relaxed.

Full C++ ran after fixture setup with a 180-second isolated-desktop deadline:
2,830 passed, 23 conditional skips, zero failures, recorded in
`build-dir/tests-runtime/capture-readback-bounded-full-results.xml`.
Full-rule clang-tidy inspected the helper through the font fixture translation
unit and separate database, without new modernize/performance diagnostics.

Primary visual review inspected actual font, resized style and independent
ASS-RGB/alpha captures. Batch screening also checked long-information scrolling,
owner/font preview and hidden-field layouts; no blank/black/partial-window image
was observed in that coverage. This does not prove every renderer, driver or
glyph, or alter Skia maintenance scope or subtitle algorithms.
