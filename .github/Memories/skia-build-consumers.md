# Skia build consumers

Follow [DESIGN.md §3](../../DESIGN.md) for retirement and replacement gates.

- Keep the shared geometry in `src/visual_guide_overlay.cpp`. Its comments
  describe rendering behavior. The source belongs to `aegisub_core` and
  does not require a Skia visual tools backend.
- Audio Display and Subtitle Grid have separate build options. Keep their
  smoke and test coverage while those renderers are supported. Removing a
  video option does not remove either renderer's Skia dependency.
  The opt-in Windows native Grid and its `test-native-grid-raster` target
  share DirectWrite with the Skia Grid and build with Grid Skia disabled.
  Check all three consumers before attributing a loaded Skia DLL to Grid.
- Lua Drawing can enable Skia independently of both GUI options. Its
  `libaegisub` dependency must reach static SDK consumers through
  `AEGISUB_CORE_API_NEEDS_SKIA` in `cmake/AegisubCoreCAPIConfig.cmake.in`.
  GUI options alone must not impose it on SDK consumers.
