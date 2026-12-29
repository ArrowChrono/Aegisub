# Windows x64 static package verification

GitHub Actions builds Release with the [static-aot-x64 preset](directory-watch-recovery.md#experimental-windows-static-build). The local `release-x64` preset keeps the dynamic runtime. Compatibility and redistribution checks remain open. This build targets the ICU interface in `icu.h` and requires Windows 10 1709 (RS3) or later. Check the [supported Windows versions](https://learn.microsoft.com/dotnet/core/install/windows#supported-versions) for .NET 11 separately. Check the [x86-64-v2 baseline](https://learn.microsoft.com/dotnet/core/compatibility/jit/11/minimum-hardware-requirements) on older machines. Test 1709, 1809 LTSC, newer Windows 10 and Windows 11 separately.

The workflow uses the existing NuGet binary cache. Target packages use vcpkg’s community triplet `x64-windows-static-release` with compiler tracking. Host tools keep `x64-windows-release`. A new target triplet or a compiler update can cause a cold cache for target packages.

## Stage a static package

Run [dependency preparation](build-clang.md) before configuring CMake. Both
portable variants consume the same Kasane ZIP. Set the GitHub Actions repository
variable `KASANE_SDK_URL` to an immutable HTTPS archive URL for CI. The ZIP must
contain `include/kasane/kasane_c.h`, `bin/kasane.dll`, `LICENSE` and
`THIRD_PARTY_NOTICES.md` at the indicated paths. Keep the matching GPL source
available alongside any redistribution. Check that the package contains one
`csri/kasane.dll` and no Ragbag runtime. The Ragbag header is still a build input.

Use a fresh prefix for each configuration. After building the full `static-aot-x64` preset, run these commands from the repository root.

```powershell
$build = 'build-dir/static-aot'
$stage = 'build-dir/stage-static-release'
cmake --build --preset static-aot-x64 --parallel
cmake --install $build --config Release --component WindowsStaticApp --prefix $stage
cmake --install $build --config Release --component WindowsNotices --prefix $stage
dotnet build/package-win-portable.cs -- --mode package --static-aot --build-dir $stage --output-dir build-dir/portable-static-release
```

The static application file list includes only Aegisub.exe and lua51.dll. Both Windows variants require [config.json](../packages/win_portable/config.json) at the ZIP root so the application stores settings beside the executable. The packager adds notices, Automation, translations, CSRI and optional media backends from the common manifest. Test an incremental staging directory containing stale Runtime, ICU, wxWidgets, Boost.Locale, SDK and XAudio2 Redist DLLs as well. Check the actual ZIP root and run the extracted application. Install the [SDK](../tests/smoke/installed_core_api/README.md) separately. The complete language server release belongs in `runtimes/LuaLS/`, matching the Lua Workspace default. Keep its private VC++ DLLs in `runtimes/LuaLS/bin/`.

For the dynamic Windows build, install WindowsNotices into the configuration output directory and run the packager against that directory without `--static-aot`. The packager checks the Runtime DLL version. Other platforms retain their shared NativeAOT libraries.

## Optional video renderer

The [portable manifest](../build/package-win-portable.thirdparty.json) selects libplacebo 7.387.0. Its x64 DLL directly imports `vkGetInstanceProcAddr` from `vulkan-1.dll`. Windows needs the Vulkan loader to load this DLL even for D3D11 and libplacebo OpenGL. Neither backend requires a Vulkan-capable device. When changing the archive, check `dumpbin /dependents runtimes/libplacebo.dll` and `dumpbin /imports:vulkan-1.dll runtimes/libplacebo.dll` on the extracted package.

On a clean Windows system without the loader, leave the packaged DLL in place, select `libplacebo` and open a video. Test [default D3D11 and the OpenGL override](video-renderer-d3d11.md#choosing-a-backend) in separate launches. Check the log for the load failure and fallback to built-in OpenGL, verify that the video displays and confirm the saved preference remains unchanged.

## License sources

Install WindowsNotices before packaging either variant. It stages the selected vcpkg and NativeAOT texts in `portable-notices/`. The packager combines them with repository notices and files from the selected media archives in a single `licenses/` directory. [README.txt](../build/windows-notices.txt) maps shared texts to components. The 2021 archive supplies translations, VSFilter and AssDraw help only.

When updating an archive or port, compare its notices with the shared texts and preserve any distinct attributions. Keep upstream combined notices intact. Verify both ZIPs have no duplicate standalone texts after normalizing line endings.

## Before distribution

- Compare the final link inputs with the staged notices. Optional Skia builds include DNG SDK, piex and Wuffs notices. Retain the codec notices separately. `Unicode-3.0.txt` covers Unicode 17.0 data even when the package uses system ICU. Check the Boost.Regex overlay and wxWidgets changes against the pinned ports. Include the NativeAOT runtime pack notices. Review the licenses and corresponding sources of uchardet and each optional media archive separately.
- Preserve the exact Matroska and EBML source archives, port files, patches, triplet and build instructions. Check archive SHA512 against each installed vcpkg SPDX record and patch hashes against vcpkg_abi_info.txt. Matroska 1.7.1 and EBML 1.4.5 use unpatched upstream sources.
- Keep a separate relink kit with application objects, resources, manifest, static archives, Lua import library and permitted NativeAOT inputs from the same build. Preserve the link order and options in a relative response file. Use compiler and Windows SDK libraries from the recipient's toolchain. Document the matching MSVC version for LTCG. Replace matroska.lib and ebml.lib as needed and verify `link.exe @link.rsp` from the kit in an x64 developer prompt. Run the relinked application with the staged resources.
- Review the kit for embedded local paths, redistribution permissions and completeness. Keep the source and relink materials available with the corresponding binary. Packaging alone does not establish compliance.
