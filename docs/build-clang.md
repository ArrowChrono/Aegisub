# Building with Clang

Run all commands from the repository root. Use separate build directories for
MSVC, clang-cl and Linux clang; CMake cannot switch compiler or generator safely
in an existing cache. The Clang workflows require CMake 3.25 or later. Use
`CMAKE_BUILD_PARALLEL_LEVEL` to limit Ninja parallelism. Both workflows build
Aegisub and the two C++ test executables, then run the `gtest` label. CTest
stops on failure, fails on empty selection, applies a 60-second per-test
timeout and writes `clang-unit-tests.xml` in the build directory. Set a job
timeout in the invoking shell or CI for a total time limit.

Install the .NET 11 SDK and put `dotnet` on PATH for GUI and Google Test builds.
The first publish restores NativeAOT packs for the target architecture from NuGet.
For offline builds, populate the build account's NuGet cache first. CMake stages
`Aegisub.Runtime.dll` on Windows or `libAegisub.Runtime.so` on Linux beside the
executable even with SceneChange disabled.

The [spelling and thesaurus retirement](spelling-retirement.md) removes the Hunspell build option and dependency.

Remove obsolete `WITH_AVISYNTH`, `AviSynth_INCLUDE_DIR` and `-AviSynthIncludeDir`
arguments from external build scripts. After upgrading an existing build tree,
use the regenerated solution. CMake may leave unreferenced projects from the
previous build on disk. See [media migration](avisynth-retirement.md).

## Windows: clang-cl, Ninja and vcpkg

This is an MSVC-ABI build, not a MinGW build. It still needs MSVC headers,
libraries, the Windows SDK resource tools and MASM. Both the application and
vcpkg ports use clang-cl. The `x64-windows-clang-cl` triplet preserves the
static/dynamic library choices and release-only dependencies of
`x64-windows-release`, but enables compiler tracking for the clang dependency
cache. Do not share its installed directory with the MSVC triplet.

### Prerequisites

- Visual Studio 2022/2026 or Build Tools with Desktop development with C++,
  C++ Clang tools for Windows, CMake/Ninja tools, and Windows SDK 10.0.26100.0.
- PowerShell 7, Git, Python 3 and gettext tools (`msgfmt` for translations).
- vcpkg with the baseline from `vcpkg.json`. Bootstrap it before configuring.
  Set `VCPKG_ROOT` after initializing the developer shell, which can select
  Visual Studio’s bundled vcpkg.
- The external headers/runtime assets used by the Windows build. The existing
  dependency preparation entry point accepts a Kasane Windows x64 release ZIP
  as an absolute local path or HTTPS URL in `KASANE_SDK_URL`. Set it before
  preparing dependencies and keep it set for packaging.

  ```powershell
  $env:KASANE_SDK_URL = (Resolve-Path ./Kasane-windows-x64-release.zip).Path
  dotnet build/package-win-portable.cs -- --mode prepare-dependency --cache-dir .cache/package-win-portable
  ```

  This file-based script requires SDK 10 or later. The vcpkg
  manifest alone does not supply libass or FFMS2 headers. Prepared
  files belong under the repository's `include` and runtime staging directories;
  do not put machine-local paths into checked-in scripts.
- RagBag's public plugin ABI header at `include/ragbag/subtitle_plugin_api.h`.
  This header is required by the core secondary-subtitle decoder even without
  a RagBag runtime installed; the dependency preparation above supplies it from
  the RagBag release listed in `build/package-win-portable.thirdparty.json`.
  Alternatively set `Ragbag_INCLUDE_DIR` to an include root
  containing `ragbag/subtitle_plugin_api.h` during configuration.

### Commands

Open an x64 Visual Studio Developer PowerShell with the 10.0.26100.0 SDK.
The preset uses `VSINSTALLDIR` to locate clang-cl. The same SDK environment
is passed to vcpkg. SDK 28000 can fail the OpenGL port's SDK version check.

```powershell
$env:CMAKE_BUILD_PARALLEL_LEVEL = '8'
cmake --workflow --preset windows-clang

# Or run individual stages
cmake --preset windows-clang
cmake --build --preset windows-clang
ctest --preset windows-clang
```

Ninja selects the configuration at configure time. The default is Release.
For RelWithDebInfo use a separate directory and build it by path. Both use
release-only dependencies. Debug needs a different triplet.

```powershell
cmake --preset windows-clang -B build-dir-clang-rwdi -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build-dir-clang-rwdi --target Aegisub gtest-run font-collector-state-test
ctest --test-dir build-dir-clang-rwdi -L gtest --no-tests=error --timeout 60 --stop-on-failure --output-on-failure
```

### Settings carried over from build-dir-clang

- `Ninja`, `Release`, `x64-windows-clang-cl` for both target and host triplets.
- Shared bundled LuaJIT, LuaSocket, FFMS2, LsmasNative, SceneChange,
  libplacebo, FFTW3/PFFFT and Matroska parsing enabled.
- Skia audio disabled by default. To opt in, configure with both
  `-DVCPKG_MANIFEST_FEATURES=skia` and `-DWITH_SKIA_AUDIO_DISPLAY=ON`.
- Release IPO/LTO disabled. CMake checks Release IPO even when configuring
  another build type; it must not become an accidental toolchain prerequisite.
- `CMAKE_CXX_CLANG_TIDY` is set to an empty value to disable automatic linting.
  Use a separate build directory for static analysis.
- No `/MP`; Ninja owns compilation parallelism. `CMAKE_EXPORT_COMPILE_COMMANDS`
  is now enabled for inspection and separate clang-tidy runs.
- `CMAKE_NINJA_CMCLDEPS_RC=0` and the direct `rc.exe` rule are applied to both
  application and port builds. CMake's `cmcldeps` can otherwise feed the RC-only
  `/c65001` switch to clang-cl's preprocessing step and fail. This bypasses the
  dependency-scanning wrapper, not resource compilation: `rc.exe` still produces
  resources for icons, version metadata and manifests. The tradeoff is reduced
  automatic tracking of files included by `.rc`; after changing an included
  header/icon, make sure the resource object is rebuilt (or use a clean build).

Use the same PowerShell executable/version when reusing a Windows dependency
cache. vcpkg's ABI inputs include PowerShell, not only the compiler; changing
the selected PowerShell can invalidate packages and their dependent helper
ports even if the CMake version, triplet and port sources are unchanged.
`VCPKG_DISABLE_COMPILER_TRACKING` does not disable these other tool inputs.
Check the actual shell and the resolved `pwsh.exe`, rather than assuming that
an app-bundled PowerShell and the WindowsApps entry point are interchangeable.

### Existing compatibility commits

The build procedure assumes the compatibility changes already on this branch:

- `18d66e031`: cross-platform compiler/header compatibility, including wxWidgets
  3.2 header handling and platform-specific APIs.
- `f7520c8ac`: dependency target corrections and LsmasNative provider smoke
  coverage, including optional static-dependency target handling.
- `25763a607`: clang-cl incompatibilities exposed by the Windows build, including
  Boost stable_vector destructor handling and bundled LuaJIT intrinsic/header
  handling.

These were unpushed relative to `origin/exp` when this procedure was consolidated.
They are prerequisites already in the source, not extra patches to apply during
every build. Do not replace clang-cl with `clang++` while retaining these Windows
MSVC flags/triplets.

## Linux: clang/clang++ and distro dependencies

Use the native clang drivers, not clang-cl, and do not inherit the Windows
presets/triplets. The `linux-clang` preset uses distro packages, Ninja and
`RelWithDebInfo`; it does not invoke vcpkg. Bundled LuaJIT is built from source;
system Lua/LuaJIT is not a replacement for it.

The distro baseline disables libplacebo: Ubuntu 24.04's libplacebo 6 headers
do not provide `PL_ALPHA_NONE`, which the current renderer uses. With compatible
newer headers and runtime, pass `-DWITH_LIBPLACEBO=ON` explicitly. A successful
baseline build does not validate this optional renderer.

Aegisub requires wxWidgets 3.2 or later with SVG support (NanoSVG on 3.2).
If the distribution disables SVG support, use a build with SVG enabled and point
CMake at its `wx-config`. On Debian/Ubuntu, start with these packages.

```sh
sudo apt-get update
sudo apt-get install clang g++ cmake ninja-build git pkg-config gettext python3 \
    libwxgtk3.2-dev libass-dev libboost-container-dev libboost-regex-dev \
    libicu-dev zlib1g-dev libfontconfig1-dev \
    libgl1-mesa-dev libhwy-dev libcli11-dev libpugixml-dev \
    libebml-dev libmatroska-dev libgtest-dev \
    libuchardet-dev libffms2-dev libfftw3-dev libplacebo-dev
```

Package availability/names vary by release. In particular CMake needs Boost
container/regex config packages, Highway, CLI11, pugixml and the wxWidgets
`adv base core gl propgrid stc` components. Fontconfig is required on Linux.
Windows builds require the wxWidgets `gl` component only for Skia audio.
Frame export uses Highway to convert BGRX/BGRA rows to RGB24. Dummy video and
colour swatches use native fills. None of these paths requires Boost.GIL.
Keep the default libstdc++ toolchain; selecting libc++ is a separate dependency
ABI decision. PFFFT can be supplied separately; missing optional packages do not
prove those features were built.

Numeric parsing requires [fast_float](https://github.com/fastfloat/fast_float/releases/tag/v9.0.2).
The vcpkg manifest supplies version 9.0.2. For native or container builds,
copy the release's `include/fast_float` directory into `include/`. Native builds can
also set `FAST_FLOAT_INCLUDE_DIR` to the parent directory of `fast_float/`.

For GUI playback, place [miniaudio 0.11.25](https://github.com/mackron/miniaudio/releases/tag/0.11.25)'s
single header at `include/miniaudio.h` or pass `-DMINIAUDIO_INCLUDE_DIR=<directory>`.
The Windows vcpkg manifest supplies the same header. Linux playback uses the
system PulseAudio or ALSA runtime libraries.

For the default `AEGISUB_USE_STRINGZILLA=ON` feature/test profile, provide the
StringZilla 5.1.2 headers matching the vcpkg baseline. CMake recognizes
headers in `include/stringzilla`, or you can pass `STRINGZILLA_INCLUDE_DIRS`
explicitly. With `AEGISUB_USE_STRINGZILLA=OFF`, libaegisub uses its Unicode
case-folding fallback. Both configurations run the same search tests.

For a checkout with Windows vcpkg dependencies already installed, copy the
`stringzilla` include directory from the selected triplet into `include`.
For a native Linux checkout, the matching headers are under `include/stringzilla`
in the [StringZilla v5.1.2 source archive](https://github.com/ashvardanian/StringZilla/archive/refs/tags/v5.1.2.tar.gz).
Only the headers are needed by this project.

Also prepare RagBag's public plugin ABI header in
`include/ragbag/subtitle_plugin_api.h`, or configure `Ragbag_INCLUDE_DIR` to
another include root containing that file. It is not a distro/vcpkg package.
The core always compiles the RagBag decoder interface. Linux needs only
the platform-neutral header. CMake now discovers this dependency explicitly rather than finding
it accidentally through Windows' libass include root.

The Windows dependency preparation already downloads that header. For a native
Linux checkout, extract only `subtitle_plugin_api.h` from the
[RagBag v0.2.0 release archive](https://github.com/MIRIMIRIM/RagbagSubtitle/releases/download/v0.2.0/ragbag-subtitle-ffmpeg-windows-x64-v0.2.0.zip)
listed in `build/package-win-portable.thirdparty.json`. The header itself is a
cross-platform C ABI; do not use the archive's Windows DLL on Linux. For example:

```sh
python3 - <<'PY'
from pathlib import Path
from urllib.request import urlretrieve
from zipfile import ZipFile

archive = Path('build-dir-linux-clang/downloads/ragbag-v0.2.0.zip')
archive.parent.mkdir(parents=True, exist_ok=True)
urlretrieve('https://github.com/MIRIMIRIM/RagbagSubtitle/releases/download/v0.2.0/ragbag-subtitle-ffmpeg-windows-x64-v0.2.0.zip', archive)
header = Path('include/ragbag/subtitle_plugin_api.h')
header.parent.mkdir(parents=True, exist_ok=True)
with ZipFile(archive) as package:
    header.write_bytes(package.read('subtitle_plugin_api.h'))
PY
```

```sh
export LANG=C.UTF-8 LC_ALL=C.UTF-8
git submodule update --init --recursive
cmake --workflow --preset linux-clang

# Or run individual stages with a total CTest timeout
cmake --preset linux-clang
cmake --build --preset linux-clang
timeout --kill-after=5s 900s ctest --preset linux-clang
```

To change compilers or build type, pass `-B` and `-D` overrides to the configure
preset and use the new directory for build and test as in the Windows example.
Lua automation tests (`test-automation`) additionally need LuaRocks/Busted/MoonScript.

The preset disables LsmasNative and SceneChange for a distro-only baseline.
Enable those providers only with their Linux runtime dependencies available;
Windows NativeAOT DLLs are not Linux binaries. For optional Skia audio,
supply a Linux Skia package and set `-DWITH_SKIA_AUDIO_DISPLAY=ON`.
Use `AEGISUB_PREFER_STATIC_DEPS=ON` only when the intended static libraries
exist, including ICU dependencies.

Do not infer Linux build success from a Windows clang-cl build. Validate on the
target distro, and retain the actual configure/build logs and JUnit output.

### Linux containers with WSLC (no Docker installation)

WSL 3's `wslc` CLI can build Dockerfile-format images and run containers natively;
it does not require Docker Engine or Docker Desktop. Confirm that `wslc version`
works before starting. `build/Dockerfile.linux-clang` supplies the .NET 11 SDK and distro
dependencies inside the image. The container needs NuGet access for the initial
NativeAOT publish.
The image sets `LANG` and `LC_ALL` to `C.UTF-8` for reproducible file and
process encoding. Unicode text operations use ICU directly.

From the repository root in Windows PowerShell:

```powershell
New-Item -ItemType Directory -Force build-dir-linux-clang-wslc | Out-Null
wslc build -t aegisub-linux-clang:ubuntu24.04 -f build/Dockerfile.linux-clang --iidfile build-dir-linux-clang-wslc/image-id.txt build
if ($LASTEXITCODE -ne 0) { throw 'WSLC image build failed' }
wslc run --rm -e JOBS=8 `
    --mount "type=bind,source=$($PWD.Path),target=/source,readonly" `
    --mount "type=bind,source=$($PWD.Path)/build-dir-linux-clang-wslc,target=/artifacts" `
    aegisub-linux-clang:ubuntu24.04
if ($LASTEXITCODE -ne 0) { throw 'Linux clang build/tests failed' }
```

The container runner clones Git history into its Linux filesystem, overlays
tracked working-tree files, and runs the `linux-clang` workflow. Other
untracked/ignored source inputs are not copied except the required RagBag public
ABI header at `include/ragbag/subtitle_plugin_api.h`, `include/miniaudio.h`
and prepared `include/fast_float` and `include/stringzilla` directories if present. Source is mounted read-only;
existing Windows products and private `CMakeLists.user.txt` are not imported.
Tracked files stored as LF in Git have Windows CRLF converted back to LF only
in the container copy, including resource manifests. Shell files are also
normalized, and `.gitattributes` keeps shell entry points LF on new checkouts. Builds and tests
run as a non-root user, which matters for permission-related unit tests.
`environment.txt` (including effective locale), `build.log`, the compiled `aegisub` with checksum/linkage
information and `libAegisub.Runtime.so` (if built), `clang-unit-tests.xml` (if tests ran) and `Testing`
are exported to a fresh `run-XXXXXXXX` subdirectory in the host artifact directory,
with `exit-code.txt` recording this run's final status. Old successful outputs
are never mixed with a newer failed run. The runner preserves failure status
through `tee` and limits the build/test stage to 30 minutes plus a five-second
forced-termination grace period.
The `gtest-run` executable is also exported when built, for focused reruns in
the same validation image without recompiling.

Each run starts a fresh build tree inside the container; artifacts survive
`--rm`, but object files do not. This container baseline validates compilation
and headless C++ tests, not GUI launch, GPU rendering or audio-device behavior.
Those need a separate display/device-enabled E2E environment.

If the session cannot reach Docker Hub, `wslc import <rootfs-tarball>
aegisub-ubuntu-base:24.04` can import a verified Ubuntu official rootfs. Supply
`--build-arg BASE_IMAGE=aegisub-ubuntu-base:24.04` to `wslc build`. Verify the
download against Ubuntu's published SHA256SUMS before importing. This avoids
the registry fetch, but apt still needs network access. If a local proxy is
required, pass its container-reachable address using the standard `http_proxy`
and `https_proxy` build arguments; host loopback is exposed by WSLC as
`host.wslc.internal`, not the container's `127.0.0.1`. Do not check personal proxy
addresses or credentials into the Dockerfile.

The Dockerfile fixes the distro release, not every apt package version or image
digest. Record the built image ID and compiler versions with validation results;
strict bit-for-bit reproducibility requires additionally pinning the base digest
and package repository snapshot. Do not claim a container run succeeded merely
because the Dockerfile exists.
