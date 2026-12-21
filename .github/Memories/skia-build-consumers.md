# Skia build consumers

Follow [DESIGN.md §3](../../DESIGN.md) for retirement and replacement gates.

- Keep the shared geometry in `src/visual_guide_overlay.cpp`. Its comments
  describe rendering behavior. The source belongs to `aegisub_core` and
  does not require a Skia visual tools backend.
- Audio Display is the remaining GUI Skia consumer. Keep its GL and platform
  font dependencies behind `WITH_SKIA_AUDIO_DISPLAY`. The subtitle grid uses
  wx or, on Windows, DirectWrite. Build `test-native-grid-raster` with
  `WITH_SKIA_AUDIO_DISPLAY=OFF` to check that boundary.
- Keep Skia out of `libaegisub` and the static Core SDK export even when
  the GUI uses Skia audio. Lua drawing modules are external.
