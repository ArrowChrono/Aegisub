# GacUI Windows x64 portable package

Extract the ZIP into a writable folder and open `AegisubGac.exe`. Keep `portable.txt` beside the executable. It selects `profile/` in that folder for settings, recent files, hotkeys, backups, logs and caches. The archive contains the app-local Microsoft VC++ DLLs, so launching and updating the portable app require only access to the extracted folder.

Close AegisubGac before moving or updating it. Move the whole folder to carry the profile with it. To update, extract the new ZIP into a fresh folder and move `profile/` from the previous folder. When updating the same payload layout, extracting over the existing folder also preserves `profile/`. To remove the app, delete its folder after saving any profile and documents you want to keep.

## Build a candidate

Use the x64 Visual Studio developer shell, PowerShell 7, .NET SDK 10 and the repository's vcpkg dependencies. Prepare the external headers and libass build input. The portable packager expects a Windows x64 MSVC `Release` or `RelWithDebInfo` GacUI build using the `x64-windows-release` triplet, the `skia` feature, and the settings below. [Windows dependency workflow](../README.md#development-and-building) · [GacUI configuration](gacui-host-probe.md#gacui-without-wxwidgets)

Run from the repository root with `VCPKG_ROOT` and `VCToolsRedistDir` set by the build environment.

```powershell
cmake --preset release-x64 -B build-gacui-package -DAEGISUB_BUILD_GACUI_HOST=ON `
  -DAEGISUB_BUILD_WX_HOST=OFF -DAEGISUB_GACUI_AUTOMATION_TRIAL=OFF `
  -DWITH_GACUI_SKIA_AUDIO=ON -DWITH_SKIA_AUDIO_DISPLAY=OFF -DWITH_SKIA_SUBTITLE_GRID=OFF `
  -DWITH_DRAWING_SKIA=OFF -DWITH_XAUDIO2=ON -DXAUDIO2_REDIST=OFF `
  -DWITH_PFFFT=ON -DWITH_TRANSLATION=ON -DWITH_PLUGIN_BRIDGE=OFF -DWITH_TEST=OFF -DWITH_SMOKE=OFF
cmake --build build-gacui-package --config RelWithDebInfo --target AegisubGac --parallel
pwsh -File build/package-win-gacui.ps1 -BuildDirectory build-gacui-package `
  -Configuration RelWithDebInfo -Version 3.4.0.5 -VcRedistDirectory $env:VCToolsRedistDir
```

Use a unique version for each candidate. The script produces a ZIP, a staged `payload/`, `payload.sha256` and `package.json` under `gacui-portable/<version>/` in the build directory. The import check covers the executable and its shipped DLLs, including providers loaded at runtime. [Packager](../build/package-win-gacui.ps1) · [Import audit](../cmake/CheckGacuiPortableImports.cmake)

## Payload

| Location | Contents |
| --- | --- |
| Archive root | `AegisubGac.exe` with linked GacUI resources, the `portable.txt` marker, and app-local DLLs for VC++, Skia, LuaJIT, Boost.Locale, ICU, Hunspell, Matroska and uchardet. |
| `runtimes/` | FFMS2 5.0 for FFmpegSource, LsmasNative 202611 (AkarinVS) and libass 0.17.5 for decoding and subtitle rendering. |
| `locale/`, `automation/`, `dictionaries/` | Generated `po/LINGUAS` catalogs, shipped Lua includes, autoload scripts and demos, and the `en_US` dictionary. |
| `licenses/` | Aegisub and vendored library notices, pinned GacUI terms and Apache text, media and dictionary notices, and vcpkg copyright files. `LsmasNative/` contains the AkarinVS build manifest and the licenses for LsmasNative and libdovi. |

The packager uses the signed Microsoft DLLs from the matching Visual Studio `x64/Microsoft.VC*.CRT` directory. Refresh the package when the VC++ DLLs need servicing. Windows supplies the Universal CRT and system XAudio2 2.9. The app targets native x64 Windows 10 or 11 with Direct2D 1.1 and hardware support for `WGL_NV_DX_interop2`. External provider add-ons have their own deployment requirements. [Microsoft app-local deployment guidance](https://learn.microsoft.com/en-us/cpp/windows/deployment-in-visual-cpp) · [Payload manifest](../build/package-win-gacui.thirdparty.json)

Public distribution requires review of the corresponding-source obligations for the media binaries and their static dependencies, and GacUI's additional terms. [GacUI terms](https://github.com/vczh-libraries/License/blob/0ba77c7764bafb36d80dd1ab51096f048e90a19d/README.md)

## Offline acceptance

Candidate `3.4.0.5` passed in a clean Windows 11 x64 build 26100 Sandbox with networking disabled and vGPU enabled. All 125 files matched the archive manifest. The app loaded VC++ from the extracted directory, played a six-channel source through the Skia audio workspace, and exited normally. Overlay extraction and directory relocation preserved all profile files by hash. The moved app restarted in waveform mode and reopened the audio from Recent. System VC++ registration and Aegisub AppData directories stayed absent.

Use a fresh offline Windows guest with hardware interop available. Verify the ZIP and extracted payload against their hashes. Launch `AegisubGac.exe` and check that it loads VC++ from the extracted folder. Open a real audio file and observe Skia spectrum, waveform and playback. Close the app and check that the profile was saved under the extracted folder. Extract again over that folder and check that the profile bytes were preserved. Move the folder and verify that the app reads and writes the moved profile on restart. Check that the shared VC++ runtime and Aegisub's AppData directories stay absent throughout.
