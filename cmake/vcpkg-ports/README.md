# Windows vcpkg overlays

## Boost.Regex and Windows ICU

[boost-regex](boost-regex/) tracks [vcpkg Boost.Regex 1.90.0#1](https://github.com/microsoft/vcpkg/tree/58950f88544e4637524dbd6a01d0317cf4cb77fc/ports/boost-regex) under the [MIT license](LICENSE.txt). The port adds [windows-icu.patch](boost-regex/windows-icu.patch) to the upstream patch list. The Boost Software License applies to the modified headers.

The `static-aot-x64` preset defines `AEGISUB_SYSTEM_ICU`. With that definition, the patch uses the Windows 10 1709 (RS3) SDK interface in `icu.h`, `char16_t` and the C collation API. Link the SDK's `icuuc.lib` and `icuin.lib` to support systems before [Windows 10 1903](https://learn.microsoft.com/windows/win32/intl/international-components-for-unicode--icu-#history-of-changes-to-the-icu-library-in-windows), which introduced `icu.dll`. It omits ICU C++ UnicodeString overloads while keeping UTF-8 match, token iterator and replacement support. Other configurations retain the upstream ICU C++ interface.

When updating the vcpkg baseline, compare the overlay with the new registry port, rebase the patch against all three headers and update the Boost version check in CMake. Use a clean install tree. Build the application and run `test-aegisub-all` including Lua and Automation. Check the executable and the loaded modules for versioned ICU libraries. The system ICU presets omit the manifest’s default `bundled-icu` feature and request Boost.Regex core headers. A full Skia build still requests ICU through its HarfBuzz feature. Check actual link inputs and imports separately from the vcpkg installation tree.

## wxWidgets

The Windows CMake preset and the MSVC and clang-cl build scripts pass this directory as `VCPKG_OVERLAY_PORTS`. The overlay keeps the wxWidgets version and features selected by the [manifest](../../vcpkg.json) and the dynamic linkage from the [Windows triplet](../x64-windows-release.cmake). For a manual Windows manifest install, add `--overlay-ports=cmake/vcpkg-ports` alongside `--overlay-triplets=cmake`. Reconfigure after changing a patch. With `VCPKG_MANIFEST_INSTALL=OFF`, rebuild the dependency separately or the existing installation will keep its original DLLs.

[wxwidgets/](wxwidgets/) is a copy of [microsoft/vcpkg's wxwidgets 3.3.1#1 port](https://github.com/microsoft/vcpkg/tree/58950f88544e4637524dbd6a01d0317cf4cb77fc/ports/wxwidgets) under the [MIT license](LICENSE.txt). The only edits to upstream files are three entries in [portfile.cmake](wxwidgets/portfile.cmake). The [CI check](../../tests/smoke/wxwidgets_overlay.py) compares the files against the Git tree at the manifest baseline, including the original line endings. It needs a vcpkg checkout containing that commit.

### Shape drawing without font lookup

On Windows, constructing a `wxGCDC` from a device context applies a default font. The first GDI+ font family lookup can stall a paint that draws only shapes. Both patches pass an owned graphics context to `wxGCDC` and explicitly set the drawing attributes they need.

- [wxSTC](wxwidgets/msw-stc-skip-rectangle-font.patch) keeps the pen, brush and rounded rectangle in `SurfaceImpl::AlphaRectangle`. This affects GDI editor indicators such as ASS color swatches.
- [wxPropertyGrid](wxwidgets/msw-propgrid-skip-preview-font.patch) restores the default black outline around translucent color samples in `wxSystemColourProperty::OnCustomPaint`. Opaque colors keep their original drawing path.

Both changes are guarded by `__WXMSW__`. They leave text rendering, renderer preferences and general `wxGCDC` behavior unchanged. Other GDI+ font users may still pay the first lookup cost. See the [editor](../../docs/subtitle-grid-editor-performance.md#a-wxstc-only-first-paint-experiment) and [Colors page](../../docs/subtitle-grid-editor-performance.md#a-separate-gdi-font-user-in-the-colors-page) experiments for the original measurements and the [overlay verification](../../docs/subtitle-grid-editor-performance.md#windows-overlay-verification) for the combined build.

### STC call tips

The [call tip patch](wxwidgets/msw-stc-skip-calltip-animation.patch) uses the same non-activating show path as other wxSTC popups on Windows. The synchronous fade blocked the editor thread each time a tip appeared. This affects all STC call tips, including hover and signature tips. See the [main window measurements](../../docs/ass-archive.md#stc-call-tips-in-the-main-window). Retire this patch when upstream shows tips without blocking input and recheck focus, dismissal and repeated typing.

### Updating or retiring the wxWidgets overlay

1. Run `python tests/smoke/wxwidgets_overlay.py "$env:VCPKG_ROOT"` from the repository root after changing `builtin-baseline`. An overlay takes precedence over the registry even if the registry has a newer version.
2. If the port changed, compare the new upstream files and wxWidgets sources. Export `<baseline>:ports/wxwidgets` to a temporary directory with `git -C "$env:VCPKG_ROOT" -c core.autocrlf=false archive`. Replace the snapshot, delete files dropped upstream and refresh the license and source link. Keep only the local patches still needed and append their names to the first `PATCHES` list. Update `PATCHES` in the CI check when removing a patch. Run the check again.
3. Configure a clean Windows build. Confirm the install log names this port and the expected patches or confirm their hashes in `share/wxwidgets/vcpkg_abi_info.txt` on a cache hit. Build Aegisub, run `test-aegisub` and the `subs_edit_stc_smoke` CTest. Compare a dense ASS line and translucent and opaque Play cursor previews with stock wxWidgets. Check the black outline as well as the fill.
4. Verify the installed wxSTC and wxPropertyGrid DLLs match the app-local files and the [portable package](../../build/package-win-portable.thirdparty.json), which collects DLLs from the build output. Use a separate build and install directory with `-DVCPKG_OVERLAY_PORTS=` for a stock comparison.

When upstream covers all three cases, remove the overlay, its Git attributes and CI check, and the three Windows build settings together.
