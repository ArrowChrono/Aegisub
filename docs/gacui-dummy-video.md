# GacUI Dummy Video

The Video menu's **Use Dummy Video...** command opens an XML / `ez:Layout`
parameter form and passes its accepted filename to the existing `VideoSession`.
The shared Dummy provider and asynchronous media-open path remain unchanged.

The form includes the eleven wx resolution presets, width and height
(`1..10000`), FPS (`0.1..1000`), frame count (`2..INT_MAX`), an RGB swatch,
checkerboard pattern, resulting duration, and OK / Cancel / Help. Numeric inputs
reuse the common spinner, including tight mouse-operated up/down buttons.
Duration uses the existing ASS millisecond formatting and integer duration cap.

FPS is explicitly limited to six decimal places, matching the existing Dummy
filename serialization. Higher-precision input and existing option text are
retained verbatim but invalid until edited; they are not silently rounded.
Supporting more precision requires an exp-first change to the shared filename
format. The RGB-only child reuses the accepted custom color editor with alpha
disabled. Child Cancel leaves the parent's draft color unchanged.

Only a valid OK writes the six existing Dummy options and starts a video open.
Cancel, Escape, and closing the form do not replace a video or persist drafts.
Dialog completion is queued after modal teardown; the owner stays blocked until
that completion and the source-open dispatch have finished.

## Representative native verification

`gacui_dummy_video_http_smoke` uses `test-gacui-export-http`, the real XML controls,
actual resolution-popup rows, native mouse spinner clicks and the real Dummy
provider. It verifies cancellation, invalid input and Enter rejection, six-place
FPS and decimal stepping, color child acceptance/cancellation, parent rollback,
and a rendered `640x360 / 23.976 FPS / 128 frames / RGB(18,52,86)` checkerboard.
Reopening uses the accepted options; another Cancel keeps the source generation,
subtitle history and selection unchanged.

Artifacts include complete form and color-child captures, the owner displaying
the video, and `dummy-video-critical-results.json`. No file hash or whole-file
comparison is used. The owner fixture retains its normal specified zoom; when
the pane cannot fit, the existing scroll container remains available rather than
silently reducing zoom.

Other DPI, extremely large provider allocations, Help/browser launching, and
destroying the owner while a color child is open are not independently covered
by this scene. It does not prove the shared Dummy provider supports more than
six fractional FPS digits.
