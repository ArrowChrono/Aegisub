# vcpkg overlays

## GTK3 on Linux

[gtk3](gtk3/) tracks [vcpkg GTK 3.24.52](https://github.com/microsoft/vcpkg/tree/0b14ddd0667ab8d95dc47ecc7d175ae066a7faff/ports/gtk3) under the [MIT license](LICENSE.txt). The static Linux build uses Adwaita’s bundled symbolic PNGs for checks, radio buttons and indeterminate states. Its built-in GdkPixbuf loaders cannot decode the SVG alternatives. Keep the light and dark CSS in sync with the Sass input.

Without libXcursor, GDK returns null for every named cursor. GtkLabel assumes it owns a text cursor when creating a selectable label. [The X11 patch](gtk3/x11-text-cursor.patch) supplies the standard X font cursor in that configuration. When updating the port, check the upstream fallbacks and remove each change once covered. Run the GUI under `G_DEBUG=fatal-criticals`, inspect checked menu entries and open an ASS file and an unlinked video together to exercise the linked-file prompt.

## Boost.Regex and Windows ICU

[boost-regex](boost-regex/) tracks [vcpkg Boost.Regex 1.92.0](https://github.com/microsoft/vcpkg/tree/0b14ddd0667ab8d95dc47ecc7d175ae066a7faff/ports/boost-regex) under the [MIT license](LICENSE.txt). The port adds [windows-icu.patch](boost-regex/windows-icu.patch) to the upstream patch list. The Boost Software License applies to the modified headers.

The Windows presets define `AEGISUB_SYSTEM_ICU`. With that definition, the patch uses the Windows 10 1709 (RS3) SDK interface in `icu.h`, `char16_t` and the C collation API. Link the SDK's `icuuc.lib` and `icuin.lib` to support systems before [Windows 10 1903](https://learn.microsoft.com/windows/win32/intl/international-components-for-unicode--icu-#history-of-changes-to-the-icu-library-in-windows), which introduced `icu.dll`. It omits ICU C++ UnicodeString overloads while keeping UTF-8 match, token iterator and replacement support. Other configurations retain the upstream ICU C++ interface.

When updating the vcpkg baseline, compare the overlay with the new registry port, rebase the patch against all three headers and update the Boost version check in CMake. Use a clean install tree. Build the application and run `test-aegisub-all` including Lua and Automation. Check the executable and the loaded modules for versioned ICU libraries. The system ICU presets omit the manifest’s default `bundled-icu` feature and request Boost.Regex core headers. A full Skia build still requests ICU through its HarfBuzz feature. Check actual link inputs and imports separately from the vcpkg installation tree.

## wxWidgets

The Windows CMake preset and the MSVC and clang-cl build scripts pass this directory as `VCPKG_OVERLAY_PORTS`. The overlay keeps the wxWidgets version and features selected by the [manifest](../../vcpkg.json) and the dynamic linkage from the [Windows triplet](../x64-windows-release.cmake). For a manual Windows manifest install, use `--x-no-default-features --overlay-ports=cmake/vcpkg-ports --overlay-triplets=cmake` for system ICU. Reconfigure after changing a patch. With `VCPKG_MANIFEST_INSTALL=OFF`, rebuild the dependency separately or the existing installation will keep its original DLLs.

[wxwidgets/](wxwidgets/) is a copy of [microsoft/vcpkg's wxwidgets 3.4.0 port](https://github.com/microsoft/vcpkg/tree/0b14ddd0667ab8d95dc47ecc7d175ae066a7faff/ports/wxwidgets) under the [MIT license](LICENSE.txt). The overlay patches Windows UI behavior and makes OpenGL support an optional `glcanvas` feature. A [separate Lexilla patch](wxwidgets/lexilla-stdlib.patch) includes the declaration of `atoi` required by libc++. Retire it when the pinned Lexilla source includes the header directly. Aegisub keeps debug support, disables wxSound and requests wxGLCanvas on non-Windows platforms and with the `skia` manifest feature. The Windows video host uses WGL directly and needs the OpenGL registry headers even without wxGLCanvas. The [CI check](../../tests/smoke/wxwidgets_overlay.py) compares the files against the Git tree at the manifest baseline, including the original line endings. It needs a vcpkg checkout containing that commit.

### Property grid color previews

On Windows, constructing a wxGCDC from a device context applies a default font. The first GDI+ font family lookup can stall the first translucent color preview. The [wxPropertyGrid patch](wxwidgets/msw-propgrid-skip-preview-font.patch) passes an owned graphics context and restores the default black outline in wxSystemColourProperty::OnCustomPaint. Opaque colors use the original path. See the [Colors page measurements](../../docs/subtitle-grid-editor-performance.md#a-separate-gdi-font-user-in-the-colors-page).

wxWidgets 3.4.0 already [adopts the graphics context for STC rectangles](https://github.com/wxWidgets/wxWidgets/blob/v3.4.0/src/stc/PlatWX.cpp#L457), so the former rectangle patch was retired. Other GDI+ font users may still pay the first lookup cost.

### STC call tips

The [call tip patch](wxwidgets/msw-stc-skip-calltip-animation.patch) uses the same non-activating show path as other wxSTC popups on Windows. The synchronous fade blocked the editor thread each time a tip appeared. This affects all STC call tips, including hover and signature tips. See the [main window measurements](../../docs/ass-archive.md#stc-call-tips-in-the-main-window). Retire this patch when upstream shows tips without blocking input and recheck focus, dismissal and repeated typing.

### Alt shortcuts with an active IME

The [keyboard patch](wxwidgets/msw-ime-alt-shortcuts.patch) extends wxMSW's existing check for a key handled by `wxEVT_CHAR_HOOK` to include `WM_SYSKEYDOWN`. See the [Windows keyboard checks](../../.github/Memories/windows-keyboard-input.md) before retiring it.

### Updating or retiring the wxWidgets overlay

1. Run `python tests/smoke/wxwidgets_overlay.py "$env:VCPKG_ROOT"` from the repository root after changing `builtin-baseline`. An overlay takes precedence over the registry even if the registry has a newer version.
2. If the port changed, compare the new upstream files and wxWidgets sources. Export `<baseline>:ports/wxwidgets` to a temporary directory with `git -C "$env:VCPKG_ROOT" -c core.autocrlf=false archive`. Replace the snapshot, delete files dropped upstream and refresh the license and source link. Reapply the `glcanvas` feature. Keep only the local patches still needed and append their names to the first `PATCHES` list. Keep `PATCHES` in the CI check in sync with the local patch list. Run the check again.
3. Configure a clean Windows build. Confirm the install log names this port and the expected patches or confirm their hashes in `share/wxwidgets/vcpkg_abi_info.txt` on a cache hit. Build Aegisub, run `test-aegisub` and the `subs_edit_stc_smoke` CTest. Compare a dense ASS line and translucent and opaque Play cursor previews with stock wxWidgets. Check the black outline as well as the fill.
4. Verify the installed wxSTC and wxPropertyGrid DLLs match the app-local files and the [portable package](../../build/package-win-portable.thirdparty.json), which collects DLLs from the build output. Use a separate build and install directory with `-DVCPKG_OVERLAY_PORTS=` for a stock comparison.

When upstream covers all remaining patches and the optional `glcanvas` feature, remove the wxWidgets overlay, its Git attributes and CI check, and its Windows build settings together. Keep the overlay path while Boost.Regex still uses it.
