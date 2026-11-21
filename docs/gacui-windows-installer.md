# GacUI Windows x64 installer

This installer has its own product ID, `Aegisub GacUI` directory in Program Files and Start menu entry. The two Windows installers can coexist. The application uses its existing `Aegisub` directories under Roaming and Local AppData, which can also be used by a wx installation.

## Build a candidate

Use an x64 MSVC developer shell with PowerShell 7, .NET SDK 10, the repository's vcpkg dependencies and the Inno Setup 6.7 compiler. Prepare the headers and the libass build input using the [Windows dependency workflow](../README.md#development-and-building). Configure a fresh GacUI build directory with `msvc`, the `x64-windows-release` triplet and the `skia` vcpkg feature. The installer requires a `Release` or `RelWithDebInfo` `AegisubGac` build with the wx host and the automation trial disabled. Use the matching VC++ redistributable from Visual Studio's redist directory or a newer compatible Microsoft x64 package. [GacUI configuration](gacui-host-probe.md#gacui-without-wxwidgets) · [Required installer settings](../packages/win_installer/build-gacui-installer.ps1)

Run the following commands from the repository root in a Visual Studio developer shell with `VCPKG_ROOT`, `VCToolsRedistDir` and `ISCC.exe` available.

```powershell
cmake --preset release-x64 -B build-gacui-package -DAEGISUB_BUILD_GACUI_HOST=ON `
  -DAEGISUB_BUILD_WX_HOST=OFF -DAEGISUB_GACUI_AUTOMATION_TRIAL=OFF `
  -DWITH_GACUI_SKIA_AUDIO=ON -DWITH_SKIA_AUDIO_DISPLAY=OFF -DWITH_SKIA_SUBTITLE_GRID=OFF `
  -DWITH_DRAWING_SKIA=OFF -DWITH_XAUDIO2=ON -DXAUDIO2_REDIST=OFF `
  -DWITH_PFFFT=ON -DWITH_TRANSLATION=ON -DWITH_PLUGIN_BRIDGE=OFF -DWITH_TEST=OFF -DWITH_SMOKE=OFF
cmake --build build-gacui-package --config RelWithDebInfo --target AegisubGac --parallel
pwsh -File packages/win_installer/build-gacui-installer.ps1 `
  -BuildDirectory build-gacui-package -Configuration RelWithDebInfo -Version 3.4.0.4 `
  -InnoCompiler (Get-Command ISCC.exe).Source `
  -VcRedist (Join-Path $env:VCToolsRedistDir 'vc_redist.x64.exe')
```

Use a unique increasing package version for each candidate. The build script writes the installer, `payload.sha256` and `installer.json` to `gacui-installer/<version>` within the build directory. Staging and dependency checks finish before that version directory becomes available. The manifest and receipts identify the packaged bytes. The Inno executable itself includes build metadata.

## Payload and servicing

| Installed location | Contents |
| --- | --- |
| Program directory | `AegisubGac.exe` with linked GacUI skin, layouts and app resources. App-local DLLs from the build provide Skia, LuaJIT, Boost.Locale, ICU, Hunspell, Matroska and uchardet. Windows supplies XAudio2 2.9 and the Universal CRT. |
| `runtimes/` | FFMS2 5.0 for FFmpegSource, LsmasNative 202608 and libass 0.17.5 for decoding and subtitle rendering. The manifest specifies their upstream release URLs. |
| `locale/`, `automation/`, `dictionaries/` | All generated `po/LINGUAS` catalogs, the shipped Lua includes, autoload scripts and demos, and the `en_US` dictionary. |
| `licenses/` | Aegisub and vendored library notices, GacUI's pinned license terms and Apache text, notices available from the media and dictionary sources, and copyright files from the vcpkg triplet used by the build. |

The offline installer embeds the Microsoft-signed x64 VC++ v14 Redistributable. Setup checks the installed x64 version and runs the embedded prerequisite only if needed. A failure to install a sufficient runtime stops Setup. Success requiring a reboot uses Inno Setup's restart handling. Silent automation can use `/NORESTART /RESTARTEXITCODE=3010`. Windows services the shared runtime. Uninstall leaves it available to other applications. [Microsoft deployment guidance](https://learn.microsoft.com/en-us/cpp/windows/deployment-in-visual-cpp) · [Setup code](../packages/win_installer/aegisub-gacui-x64.iss)

An upgrade uses the same product ID, installation directory, Start menu entry and uninstall registration. Windows Restart Manager can request that the application close so Setup can replace its files. Keep explicit Inno retirement entries for any files dropped by a future installer version. Uninstall removes the files recorded by Setup and preserves user documents and the Aegisub profile. The installer leaves Windows file associations under user control.

This candidate targets native x64 Windows 10 or 11 with a Direct2D 1.1 and `WGL_NV_DX_interop2` capable hardware adapter. The bundled media baseline is FFmpegSource, LsmasNative, libass and system XAudio2. External plug-ins and provider add-ons such as AviSynth, CSRI filters, libplacebo, FFTW3 and Ragbag have their own deployment requirements. Public distribution still needs review of the corresponding-source obligations for the media binaries and their static dependencies, GacUI's additional terms, and the release signing process. [Payload manifest](../build/package-win-gacui.thirdparty.json) · [GacUI terms](https://github.com/vczh-libraries/License/blob/0ba77c7764bafb36d80dd1ab51096f048e90a19d/README.md)

## Offline acceptance

Candidate `3.4.0.4` passed fresh install, Start menu launch, Skia waveform and spectrum, playback, in-place upgrade from `3.4.0.2`, and uninstall on Windows 11 x64 build 26100 in an offline vGPU Sandbox. On the clean guest, Setup installed VC++ `14.51.36247.0` and all 114 installed payload files matched the package manifest. The upgrade replaced the executable and preserved the subtitle and profile hashes. Uninstall removed the application, shortcut and registration and retained the shared VC++ runtime and user data.

Earlier candidates exposed a hardware D3D11 startup failure on the AMD vGPU. The installed build retries hardware device creation with a temporary current WGL context when the first attempt returns `E_OUTOFMEMORY`. Acceptance covers the vGPU environment and observed playback behavior. The upgrade guest recorded a `RADAR_PRE_LEAK_64` diagnostic. A separate clean guest completed three audio reopen cycles and did not record the diagnostic during that run. Sustained resource use and physical audio output are outside this verification.

Use a fresh Windows guest with a supported rendering adapter and networking disabled. Before Setup, record that both the x64 runtime registration and `VCRUNTIME140_1.dll` are absent. Verify the installed file hashes and shortcut target. Run the installed program, open a real audio file, and observe current waveform and spectrum pixels and playback. Upgrade in place with a distinct package and application build. Verify the updated binary, reused runtime and user files, then launch again. Run the registered uninstaller and check the directory, shortcut, registration, profile and shared runtime. To capture the Setup transitions, pass `/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /RESTARTEXITCODE=3010 /LOG=<logfile>`.
