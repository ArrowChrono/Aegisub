# Skia build consumers

Follow [DESIGN.md §3](../../DESIGN.md) for retirement and replacement gates.

- Keep the shared geometry in `src/visual_guide_overlay.cpp`. Its comments
  describe rendering behavior. The source belongs to `aegisub_core` and
  does not require a Skia visual tools backend.
- Audio Display is the remaining GUI Skia consumer. Keep its GL and platform
  font dependencies behind `WITH_SKIA_AUDIO_DISPLAY`. The subtitle grid uses
  wx or, on Windows, DirectWrite. Build `test-native-grid-raster` with the
  two remaining Skia options off to check that boundary.
- Lua Drawing can enable Skia independently of Audio Display. Its
  `libaegisub` dependency must reach static SDK consumers through
  `AEGISUB_CORE_API_NEEDS_SKIA` in `cmake/AegisubCoreCAPIConfig.cmake.in`.
  GUI options alone must not impose it on SDK consumers.
