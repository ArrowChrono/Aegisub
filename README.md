# Aegisub

For binaries and general information see [the homepage](https://arrowchrono.github.io/aegisite/).

Changelogs: [Stable](https://arrowchrono.github.io/aegisite/changelog/), [Beta](https://arrowchrono.github.io/aegisite/changelog/beta/)

See [Color themes](docs/color-themes.md) for theme files, preferences and SVG icon maintenance.

## Local Automation scripts

Opening or reloading a subtitle clears manually added scripts. To use a trusted
script, open **Automation → Automation… → Add** and select its file. Global
scripts in the configured autoload folders still load at startup.

Aegisub keeps existing `Automation Scripts` entries as project metadata only.
Saving in another directory adjusts document-relative paths to keep their
targets. Adding or removing scripts in the manager leaves these entries alone.

## Development and building

Aegisub uses C++20 and CMake, with bundled LuaJIT. Run commands from the
repository root and initialize submodules with `git submodule update --init --recursive`.
Use separate build directories for different compilers/generators; keep an
existing directory's configuration when rebuilding.

### Dependencies and configuration

- [vcpkg.json](vcpkg.json): vcpkg dependencies, optional features and pinned baseline.
- [CMakeLists.txt](CMakeLists.txt): dependency discovery and `WITH_*` / `AEGISUB_*` options.
- [CMakePresets.json](CMakePresets.json) and [cmake](cmake): build presets and Windows vcpkg triplets.
- [The portable packager](build/package-portable.cs) stages shared resources and
  creates Windows ZIP or [Linux tar.xz](docs/build-clang.md#linux-portable-package)
  archives with SHA-256 checksums. The [Windows manifest](build/package-win-portable.thirdparty.json)
  also supplies external headers and runtimes. On Windows,
  `prepare-dependency` populates `runtimes/`. Building a consumer stages its
  enabled DLLs in the output's `runtimes/` directory. Missing DLLs are skipped
  and existing output copies are preserved. With CMake 3.19 or newer, rebuilding
  also syncs changed DLLs without relinking. Use `ass_RUNTIME_LIBRARY` or
  `LibPlacebo_RUNTIME_LIBRARY` to select a custom DLL.
- [CI workflow](.github/workflows/gha-ci.yml): toolchain setup, build, test and packaging commands.

Building the GUI or `gtest-run` requires the .NET 11 SDK and the
[NativeAOT prerequisites](https://learn.microsoft.com/dotnet/core/deploying/native-aot/)
for a single x64 or arm64 target. CMake publishes the [directory watch service](docs/directory-watch-recovery.md)
next to the executable for shared builds. Deploy that library with the application.
The Windows [GitHub Actions package](docs/windows-static-package.md) links the service into the executable.
The service needs no installed .NET runtime. Building the core and public SDK targets
alone does not publish the service.

### Windows (MSVC)

The MSVC presets use Visual Studio 2026, CMake 3.25+, PowerShell 7 and
vcpkg. Install the C++ workload and Windows SDK, bootstrap vcpkg at the manifest
baseline, and set `VCPKG_ROOT`. Use a developer shell with CMake available
(Visual Studio includes it). The dependency preparation script runs on SDK 10 or 11.

```powershell
dotnet build/package-win-portable.cs -- --mode prepare-dependency --cache-dir .cache/package-win-portable
pwsh -File build/version.ps1 .
cmake --preset release-x64
cmake --build --preset relwithdebinfo-x64
```

Dependency preparation stages the external headers and `runtimes/ass.dll` for the application and tests.
The local `release-x64` preset uses `build-dir` and the dynamic CRT.
Windows presets use [Windows SDK ICU](cmake/vcpkg-ports/README.md) and omit Skia by default.
Use a fresh build and install tree when switching from bundled ICU. To select
bundled ICU, pass `-DAEGISUB_SYSTEM_ICU=OFF -DVCPKG_MANIFEST_NO_DEFAULT_FEATURES=OFF`.
The build preset `relwithdebinfo-x64` selects `RelWithDebInfo`.
For the GitHub Actions configuration, use `cmake --preset static-aot-x64` and
`cmake --build --preset static-aot-x64 --parallel`. Append `--target test-aegisub-all`
to the build command to run the test targets.

### Clang, Linux

[Building with Clang](docs/build-clang.md) covers prerequisites, dependency setup,
Windows clang-cl and Linux clang presets, tests, and WSLC containers.
Use [linux-xclang](docs/build-clang.md#linux-xclang) for an x86-64 executable
requiring at most glibc 2.28, [linux-vcpkg](docs/build-clang.md#run-the-linux-vcpkg-workflow) for the
Ubuntu 26.04 Release builder or `linux-clang` for distribution dependencies.
The [Linux runtime contract](docs/linux-runtime.md) defines the release layout,
provider ABI requirements and checks for independently built shared libraries.
For macOS, see the [platform notes](https://github.com/wangqr/Aegisub/wiki/Special-notice-for-macOS).

### macOS

TODO. Need tests.

### Tests

Test targets and CTest registration are defined in
[CMakeLists.test.txt](CMakeLists.test.txt) and
[CMakeLists.smoke.txt](CMakeLists.smoke.txt). The Clang scripts' `test` mode builds
and runs C++ unit tests with bounded timeouts and JUnit output; see
[the build guide](docs/build-clang.md) for commands and artifacts.
GUI/provider E2E automation is documented in
[GUI automation protocol](docs/gui-automation-protocol.md).

## License

All files in this repository are licensed under various GPL-compatible BSD-style licenses; see LICENCE and the individual source files for more information.
~~The official Windows build is GPLv2 due to including fftw3.~~
