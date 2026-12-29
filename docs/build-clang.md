# Building with Clang

Run all commands from the repository root. Use separate build directories for
MSVC, clang-cl and Linux clang; CMake cannot switch compiler or generator safely
in an existing cache. The Clang workflows require CMake 3.25 or later. Use
`CMAKE_BUILD_PARALLEL_LEVEL` to limit Ninja parallelism. The workflows build
Aegisub and the two C++ test executables, then run the `gtest` label. CTest
stops on failure, fails on empty selection, applies a 60-second per-test
timeout and writes `clang-unit-tests.xml` in the build directory. Set a job
timeout in the invoking shell or CI for a total time limit.

Install the .NET 11 SDK and put `dotnet` on PATH for GUI and Google Test builds.
The first publish restores NativeAOT packs for the target architecture from NuGet.
For offline builds, populate the build account's NuGet cache first. Dynamic builds
stage `Aegisub.Runtime.dll` on Windows or `libAegisub.Runtime.so` on Linux beside
the executable even with SceneChange disabled. The `linux-vcpkg` and `linux-xclang` Release
presets embed this runtime in the application and both test executables.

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

## Linux xclang

Use `linux-xclang` for a Linux x86-64 Release executable with a glibc 2.28
ceiling. Start from a full Git clone with recursive submodules. The public
Builder includes xclang, its sysroot, the .NET 11 NativeAOT SDK and restored
packages, and the installed vcpkg manifest. The unprivileged runner clones
`/source`, applies tracked edits, prepares [media inputs](../build/package-portable.linux.json),
builds, runs CTest and creates the portable archive. Stage new files before
running. Use a standalone checkout so Git metadata is inside the mount.

On Linux with Docker, run from the repository root.

```sh
set -eu
image=$(python3 build/linux-builder.py)
docker pull "$image" || python3 build/linux-builder.py --build docker
name=aegisub-linux-$$
docker run --name "$name" --mount "type=bind,source=$PWD,target=/source,readonly" "$image"
mkdir -p artifacts/linux
docker cp "$name:/work/aegisub/artifacts/release/." artifacts/linux/
docker rm "$name"
```

On Windows with WSLC and Python 3, use PowerShell.

```powershell
$image = python build/linux-builder.py
if ($LASTEXITCODE) { throw 'Cannot resolve Builder' }
wslc pull $image
if ($LASTEXITCODE) {
    python build/linux-builder.py --build wslc
    if ($LASTEXITCODE) { throw 'Builder image failed' }
}
$name = "aegisub-linux-$(New-Guid)"
wslc run --name $name --mount "type=bind,source=$($PWD.Path),target=/source,readonly" $image
if ($LASTEXITCODE) { throw "Inspect failed build in $name" }
$out = (New-Item -ItemType Directory -Force artifacts/linux).FullName
wslc cp "$($name):/work/aegisub/artifacts/release/." $out
if ($LASTEXITCODE) { throw "Inspect output in $name" }
wslc rm $name
```

Copying from the stopped container avoids host UID and mount permission
requirements for output. The [system Clang image](#run-the-linux-vcpkg-workflow)
still defaults to `linux-vcpkg`.

### Maintaining the public Builder

[Linux Builder](../.github/workflows/linux-builder.yml) publishes only from
`ArrowChrono/Aegisub` on `exp`. It checks the tag on each push or manual run
and skips existing versions. On first publication an organization owner may
need to open **Packages → aegisub-linux-builder → Package settings → Change
visibility → Public**. Public visibility is permanent. Rerun the workflow to
verify anonymous access. No GHCR login or host vcpkg cache is needed to use it.

[The helper](../build/linux-builder.py) derives the tag under
`ghcr.io/arrowchrono/aegisub-linux-builder` from the same files it stages for
building, including the Dockerfile, runner, SDK setup, vcpkg manifest, triplet,
port overlays and managed restore inputs. Keep this list in sync with new
dependency inputs. Application sources, test data and media stay outside the
context. To refresh system packages, update the base digest in the Dockerfile.
CI resolves the fingerprint tag to a registry digest before running. Branches
and PRs can build missing versions locally. Publish and verify the matching
image before pushing a release tag.

### Direct xclang builds

For a direct build in the same Ubuntu x86-64 environment with `VCPKG_ROOT`
set to the bootstrapped manifest baseline, prepare a fresh SDK directory once.

```sh
export AEGISUB_XCLANG_ROOT="$PWD/build-xclang-sdk"
bash build/prepare-linux-xclang.sh
cmake --workflow --preset linux-xclang
```

The [setup script](../build/prepare-linux-xclang.sh) verifies the SHA-256
of xclang 23.1.6.1 and three Ubuntu archives before extracting them without
root privileges. Set `XCLANG_DOWNLOADS` to an absolute cache directory to
reuse those files by their original names. Recreate the SDK and build directory
and use a fresh vcpkg binary cache when changing the pins.

Both host and target use the [same triplet](../cmake/x64-linux-xclang.cmake).
The driver configuration covers Meson and Autotools too. The SDK combines
static libc++, compiler-rt and libunwind with glibc 2.27 development files.
NativeAOT references getrandom and getentropy from glibc 2.25, which are
absent from xclang's bundled 2.17 sysroot. LLD needs `-z nostart-stop-gc`
to retain NativeAOT module registration with section garbage collection.
The private D-Bus overlay omits the daemon's systemd feature, which requires
newer development headers. Desktop and GL libraries still come from the host.

The build preset runs [check-linux-xclang](../build/check-linux-xclang.sh)
on the unstripped executable. It checks glibc symbol versions, runtime search
paths, shared C++ dependencies and linked NativeAOT entry points. Both Linux
vcpkg presets link ICU statically for C++ text processing. The static linux-x64
NativeAOT service uses invariant globalization so ZIP entry timestamps do not
trigger a separate system ICU lookup. ZIP entry names use explicit UTF-8.
The [media providers](linux-runtime.md) load separately. Verify each before
advertising a glibc baseline for the whole package.

### Linux portable package

Run the [shared packager](../build/package-portable.cs) from the same checkout
and Linux SDK environment used for the build. Keep `AEGISUB_XCLANG_ROOT` set.
For `lsmasnative`, `ass` and `placebo` the packager fetches the pinned Linux archives,
checks SHA-256 even on a cache hit, and stages the libraries and notices
directly from those archives. Use `--refresh` to replace a damaged download.
For other selected providers put each library in `build-dir-linux-xclang/runtimes/lib<name>.so`
and its notices in `build-dir-linux-xclang/provider-info/lib<name>/`.
Include the producer's `build-manifest.json` when available. A top-level
`sha256` in that file must match the staged library.

```sh
dotnet build/package-portable.cs -- --mode package --platform linux-x64 \
    --build-dir build-dir-linux-xclang --output-dir artifacts/release \
    --providers lsmasnative,ass,placebo
```

When distributing libass, also publish the matching
`libass-0.17.5-linux-x64-sources.tar.gz` alongside the binary package as
required by its `NOTICE.txt`. Obtain this relink kit separately from the producer.

Without `--providers` every provider in the [Linux manifest](../build/package-portable.linux.json)
is required. WWXD is embedded in NativeAOT. For a smaller package explicitly
select a subset, e.g. `--providers lsmasnative` for playback without a bundled
subtitle renderer. The [Linux contract](linux-runtime.md) applies to every
selected library. The tool rejects undeclared ELF files and glibc requirements
above 2.28. It collects the build's vcpkg notices, NativeAOT notices, Automation
scripts and translations. Catalogs retain their original gettext identifiers,
including `sr_RS@latin`.

The default name is `Aegisub-<git describe>-linux-x64`. Override it with
`--package-name`. Check the adjacent `.tar.xz.sha256` with `sha256sum -c`,
extract the archive and verify `SHA256SUMS` inside. Launch `./aegisub` from
the extracted directory. Run `bash tests/smoke/package_linux_portable.sh build-dir-linux-xclang`
to exercise the LsmasNative package in a temporary directory.

The public Builder selects `lsmasnative,ass,placebo` by default. Override
`AEGISUB_PACKAGE_PROVIDERS` to select other providers and supply their
`runtimes/` and `provider-info/` files at the checkout root.

[Linux CI](../.github/workflows/gha-ci.yml) runs this configuration and uploads
`aegisub-linux-x64-portable` and the `linux-ctest` JUnit report. Before uploading
the archive it runs the [portable smoke test](../tests/smoke/linux_portable_runtime.sh)
as an unprivileged user in a separate offline Ubuntu 24.04 image without shared
ICU. The test extracts into a path containing spaces, launches from outside the
package and checks the archive, dynamic dependencies, a font ZIP, audio/video
playback and seeking, and first-run GUI startup under Xvfb.

## Linux release build with vcpkg

The [Linux runtime contract](linux-runtime.md) defines the files supplied by
other repositories. The [builder](../build/Dockerfile.linux-vcpkg) uses
the [Linux vcpkg workflow](#run-the-linux-vcpkg-workflow) for Release builds.
The Ubuntu 24.04 distribution build below remains a separate check.

### Builder and NativeAOT

Use a GitHub Actions [Ubuntu 26.04 runner](https://github.com/actions/runner-images#available-images)
to run a container derived from Microsoft's [NativeAOT SDK image](https://github.com/dotnet/dotnet-docker/blob/main/src/sdk/11.0/resolute-aot/amd64/Dockerfile),
`mcr.microsoft.com/dotnet/sdk:11.0-resolute-aot`.
The runner label `ubuntu-26.04` selects the VM. The container controls the
compiler and glibc used for linking. Pin the image digest for each release.
Only copy staged application files into a runtime image.

The image includes GCC, binutils and the development files for libc and zlib.
To reproduce the standalone publish in Windows PowerShell, run the following
from the repository root with WSLC and NuGet access. The source mount is
read-only and works with linked worktrees. The image digest selects the
build tested below.

```powershell
$image = 'mcr.microsoft.com/dotnet/sdk@sha256:a0a791b4c4c8256cd3dcb83006c110222cfdd806fbce556604ccf8da02b24bff'
$out = (New-Item -ItemType Directory -Force build-dir/linux-aot).FullName
$publish = @'
set -eu
mkdir /tmp/managed
cp -r /source/Aegisub.Runtime /source/global.json /tmp/managed/
cd /tmp/managed
dotnet publish Aegisub.Runtime -c Release -r linux-x64 \
    --artifacts-path /tmp/artifacts -o /tmp/publish
so=/tmp/publish/libAegisub.Runtime.so
readelf -dW "$so"
readelf -VW "$so"
nm -D --defined-only "$so"
cp "$so" /out/
'@
wslc run --rm --mount "type=bind,source=$($PWD.Path)/managed,target=/source,readonly" `
    --mount "type=bind,source=$out,target=/out" `
    --entrypoint /bin/bash $image -c $publish.Replace("`r", '')
if ($LASTEXITCODE -ne 0) { throw 'NativeAOT publish failed' }
```

Starting in `managed` applies [global.json](../managed/global.json). The standalone
publish above checks the shared library used by the `linux-clang` configuration.
Both Linux vcpkg presets set `AEGISUB_STATIC_RUNTIME=ON`. [CMake](../cmake/DirectoryWatch.cmake)
publishes `libAegisub.Runtime.a` with the host's feature flags. The [MSBuild target](../cmake/NativeAotHost.targets)
writes the SDK's bootstrap object, runtime archives and system libraries to
`watch/linux-x64/Release/host.rsp`. The C++ driver supplies a single copy of
libstdc++. No separate Runtime library is needed in the release directory.

[Static NativeAOT hosting](https://learn.microsoft.com/dotnet/core/deploying/native-aot/libraries)
depends on SDK implementation details. Use a fresh build directory after SDK or
linkage changes. Check the response file and verify the watch, ZIP, DAP and
optional Discord entry points before stripping the executable.

On x86-64, the official `11.0-aot` image with SDK 11.0.101 and glibc 2.43
produced a Release library requiring at most `GLIBC_2.34`. It imported
`libc.so.6`, `libm.so.6` and `ld-linux-x86-64.so.2`. A small consumer of
[WatchApi](../src/file_watch/watch_api.h) exercised ABI negotiation, creation,
invalid UTF-8 rejection and close on the SDK image and a minimal Ubuntu 24.04
image. This result covers one build of the watch interface. Check the full
application and each provider separately before claiming distro support.

### Run the Linux vcpkg workflow

Use a full checkout with recursive submodules. The version target uses Git
history to generate `build/git_version.h`. For a GitHub Actions checkout
set `fetch-depth: 0` and `submodules: recursive`. Mount a standalone clone
with LF line endings. A Windows linked worktree's `.git` file points outside
its mount. For that case create the clone with
`git -c core.autocrlf=false clone --no-hardlinks --recurse-submodules . <destination>`
and run the following steps from its root. The clone starts at the current
commit. The xclang packaging runner prepares its own SDK headers.

Prepare the external SDK inputs before configuring. The builder deliberately
omits the distribution media development packages. On Windows or Linux,
run the following from the Linux build checkout to populate `include/ass`,
`include/libplacebo`, the FFMS2 and RagBag headers, and the three pinned `.so`
files under `runtimes/`. Only public headers are extracted for use from the
Windows FFMS2 and RagBag archives. Windows builds share these include paths.

```sh
dotnet build/package-portable.cs -- --mode prepare-dependency --platform linux-x64
```

- `include/ass/ass.h` and `include/ass/ass_types.h`
- `include/ffms2/ffms.h` and the corresponding FFMS2 headers
- `include/libplacebo/` including the generated `config.h` and OpenGL headers
- [`include/ragbag/subtitle_plugin_api.h`](#linux-clangclang-and-distro-dependencies)

LsmasNative and SceneChange use the checked-in ABI headers. The
[`linux-vcpkg` preset](../CMakePresets.json) enables all six providers,
LuaSocket, PFFFT and translations. It leaves FFTW3 disabled. Place any
[verified media libraries](linux-runtime.md) under
`runtimes/` in the source mount. The container copies the six canonical
filenames when present. A successful compile with headers alone leaves
provider behavior unverified. For libass rendering tests, keep DejaVu Sans and
DejaVu Sans Mono available so the font override has a distinct reference face.
The Linux StyleMatch sample requests DejaVu Sans for an exact family match.

Build the image from the small `build/` context. Pass the exact manifest
baseline. The image fetches its history because vcpkg resolves older port
trees during version selection. Rebuild when updating that baseline.

```sh
set -eu
ref=$(python3 -c 'import json; print(json.load(open("vcpkg.json"))["builtin-baseline"])')
docker build -f build/Dockerfile.linux-vcpkg --build-arg "VCPKG_REF=$ref" \
    -t aegisub-linux-vcpkg:resolute build
```

The [container runner](../build/build-linux-vcpkg-container.sh) reads the
checkout at `/source` and builds under `/work/aegisub` as the SDK's `app`
user. It includes tracked edits and the pinned LuaSocket commit. Stage new
source files in Git before testing them. Use a fresh container name per run
and copy out the files you need before removing the container.

```sh
set -eu
name=aegisub-build-$$
docker run --name "$name" -e CMAKE_BUILD_PARALLEL_LEVEL=8 -e VCPKG_MAX_CONCURRENCY=8 \
    --mount "type=bind,source=$PWD,target=/source,readonly" aegisub-linux-vcpkg:resolute
out=/work/aegisub/build-dir-linux-vcpkg
mkdir -p artifacts/linux
for file in aegisub clang-unit-tests.xml; do
    docker cp "$name:$out/$file" artifacts/linux/
done
docker rm "$name"
```

For Windows PowerShell, build the same image with WSLC.

```powershell
$ref = (Get-Content -Raw vcpkg.json | ConvertFrom-Json).'builtin-baseline'
wslc build -f build/Dockerfile.linux-vcpkg --build-arg "VCPKG_REF=$ref" `
    -t aegisub-linux-vcpkg:resolute build
if ($LASTEXITCODE -ne 0) { throw 'Builder image failed' }
$name = "aegisub-build-$(New-Guid)"
wslc run --name $name -e CMAKE_BUILD_PARALLEL_LEVEL=8 -e VCPKG_MAX_CONCURRENCY=8 `
    --mount "type=bind,source=$($PWD.Path),target=/source,readonly" aegisub-linux-vcpkg:resolute
if ($LASTEXITCODE -ne 0) { throw "Inspect failed build in $name" }
$out = (New-Item -ItemType Directory -Force artifacts/linux).FullName
foreach ($file in 'aegisub', 'clang-unit-tests.xml') {
    wslc cp "$($name):/work/aegisub/build-dir-linux-vcpkg/$file" $out
    if ($LASTEXITCODE -ne 0) { throw "Copy failed for $file in $name" }
}
wslc remove $name
```

For faster repeated builds, mount a vcpkg binary cache writable by `app` and
set `VCPKG_DEFAULT_BINARY_CACHE` to its absolute container path. If a proxy
is required, use the [container-reachable address](#linux-containers-with-wslc-no-docker-installation)
for both the image build (`--build-arg`) and the build container (`-e`).

The runner uses `cmake --workflow --preset linux-vcpkg`. To run on
an existing Linux host with Clang and the same prerequisites, set `VCPKG_ROOT`
to a bootstrapped checkout of the manifest baseline. Run the workflow or
these separate steps at the source root.

```sh
cmake --preset linux-vcpkg
cmake --build --preset linux-vcpkg
ctest --preset linux-vcpkg
```

Host tools and target libraries use `x64-linux-release`. The manifest keeps
its default `bundled-icu` feature and uses the [wxWidgets overlay](../cmake/vcpkg-ports/wxwidgets)
for `glcanvas`. The preset links libstdc++ and libgcc statically, drops unused
shared libraries with `--as-needed` and disables build-tree RPATHs. See
`build-dir-linux-vcpkg/vcpkg-manifest-install.log` for the resolved ports.

The D-Bus port only builds a shared library. During configuration the preset
puts the vcpkg lib directory on `LD_LIBRARY_PATH` so AT-SPI can run its
alignment probes against that library. Builds and tests omit this override.
The runtime loader uses the system `libdbus-1.so.3` (`libdbus-1-3` on Ubuntu).
The GTK3 build enables X11 and requires XWayland on a Wayland desktop.
The [GTK3 overlay](../cmake/vcpkg-ports/README.md#gtk3-on-linux) uses the
bundled Adwaita PNGs and the X11 text cursor without external loader modules.

With `linux-vcpkg` on the pinned Ubuntu 26.04 builder, `aegisub` requires `GLIBC_2.43`. Its
other direct shared dependencies are GL, EGL, D-Bus, X11, Xext, Xfixes, Xi,
Xrandr, Xrender and SM. wxWidgets, GTK3, ICU, the C++ runtime and
`Aegisub.Runtime` are linked statically. The separately loaded media files have their own
[dependency checks](linux-runtime.md#binary-compatibility).

Check direct imports, symbol versions and loader resolution again after
copying the application out of the build tree.

```sh
test ! -e artifacts/linux/libAegisub.Runtime.so
file=artifacts/linux/aegisub
nm --defined-only "$file" | grep -E ' aegisub_(watch|zip|dap|discord)_get_api$'
readelf -dW "$file" | grep -E 'NEEDED|RPATH|RUNPATH'
readelf -VW "$file" | grep -oE 'GLIBC_[0-9.]+' | sort -Vu | tail -1
ldd -r "$file"
```

Confirm `gtest-run` and `font-collector-state-test` ran and inspect
`build-dir-linux-vcpkg/clang-unit-tests.xml` for skipped tests. With SDK
headers alone, cases requiring libass, FFMS2 or LsmasNative skip. A release
still needs the external library manifest, notices, translations, Automation
and data files, plus desktop validation. For a relocatable package, set
[`AEGISUB_DATA_DIR`](../libaegisub/unix/path.cpp) to the staged data root
and launch the application from a different working directory.

In a clean Linux image without system libass, run
`python3 tests/smoke/linux_playback.py artifacts/linux/aegisub artifacts/linux/runtimes/libass.so`.
The check opens a synthetic Y4M clip twice with isolated profiles. Video
must play with a warning when no renderer is installed. The second process
must activate the staged libass and deliver frames without that warning.

For a GTK3 layout check, open an ASS file beside a 640×480 video at 100%
zoom in a 1000×700 window. Pause playback, focus the subtitle text and
toggle **Comment** on and off on both a dialogue and a line with the effect
`code once`. Check that typing still edits the active line, undo restores it
and the saved ASS has the expected event type. Resize the window with and
without video. The controls should wrap above a usable text editor without
GTK size warnings. Drag the grid divider down and verify that widening the
window preserves the extra space.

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
$gitMount = @()
if (Test-Path .git -PathType Leaf) {
    $common = git rev-parse --path-format=absolute --git-common-dir
    if ($LASTEXITCODE -ne 0) { throw 'Cannot resolve the Git common directory' }
    $gitMount = @('--mount', "type=bind,source=$common,target=/git-common,readonly")
}
wslc run --rm -e JOBS=8 @gitMount `
    --mount "type=bind,source=$($PWD.Path),target=/source,readonly" `
    --mount "type=bind,source=$($PWD.Path)/build-dir-linux-clang-wslc,target=/artifacts" `
    aegisub-linux-clang:ubuntu24.04
if ($LASTEXITCODE -ne 0) { throw 'Linux clang build/tests failed' }
```

For a Windows linked worktree, the extra read-only mount lets Git resolve the
worktree HEAD and index without following a Windows path inside Linux. Ordinary
checkouts use their own `.git` directory. The runner clones Git history into the
Linux filesystem, copies tracked working files and runs the `linux-clang` workflow. Other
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
