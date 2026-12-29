# Linux runtime distribution contract

This contract describes the target for Linux x86-64 releases. See the
[release build notes](build-clang.md#linux-release-build-with-vcpkg) for
the builder and [portable packaging instructions](build-clang.md#linux-portable-package).

A provider maintainer should be able to replace one file in `runtimes/`
without installing packages, changing the library search path or relinking
Aegisub. This applies to ABI-compatible updates with the same capabilities.

## What each repository ships

The application uses the [vcpkg manifest](../vcpkg.json) and prefers static
archives for its own linked dependencies. Keep glibc dynamic. Record remaining
shared dependencies of the executable separately, including desktop and GPU
interfaces. Both Linux x64 vcpkg Release presets link the application's
[NativeAOT service](../cmake/DirectoryWatch.cmake) into the executable. Omit
`libAegisub.Runtime.so` from that package. The C++ host uses vcpkg ICU.
The static linux-x64 service uses invariant globalization for its private APIs
and does not need a system ICU library. Dynamic builds keep the matching
shared library next to the executable.

Each media project builds its own shared library. Link private dependencies
into that library as position-independent static code. The Aegisub build
consumes matching public headers and copies the finished library unchanged.
Keep the provider's internal dependency graph in its own repository.

For a CMake producer, build dependency archives with
`CMAKE_POSITION_INDEPENDENT_CODE=ON` and declare the exported target explicitly
as `SHARED`. A static vcpkg triplet controls the archives it supplies.
For a GCC-compatible C++ driver, try `-static-libstdc++ -static-libgcc` on
the provider link and `-Wl,-z,defs` to diagnose unresolved references.
Use an ELF version script to export only the documented entry points.
Inspect the final binary even when all dependencies were requested as static.

| File relative to the executable | Producer and consumer agreement |
| --- | --- |
| `runtimes/libass.so` | Ship `ass/ass.h` and `ass/ass_types.h` with the SDK. Check the [libass symbols](../vendor/libass/libass_functions.inc) and render text with a known font. |
| `runtimes/libffms2.so` | Use matching FFMS2 headers and [FFMS functions](../vendor/ffms2/ffms2_functions.inc). Include FFmpeg privately. Decode both audio and video. |
| `runtimes/liblsmasnative.so` | Match the [API version rules](../src/lsmas_native_api.h) and [required exports](../vendor/lsmasnative/lsmas_native_api.functions.inc). Exercise native frame acquisition and release. |
| `runtimes/libplacebo.so` | Ship matching generated headers including `libplacebo/config.h`. The [Linux renderer](../src/video_renderer_placebo_runtime.cpp) requires the versioned `pl_log_create_<PL_API_VER>` and OpenGL entry points. |
| `runtimes/libscenechange_wwxd.so` | Export `scenechange_provider_get_api` for WWXD with padded 8-bit grayscale input. |
| `runtimes/libscenechange_xvid.so` | Export the same [provider API](../src/scenechange_provider_api.h) for SCXvid with YUV420P8 input. Verify both tables with the [host checks](../src/scenechange_native_runtime.cpp). |
| `runtimes/libfftw3.so` (optional) | Supply the [double-precision FFT entry points](../src/audio_spectrum_fftw3.cpp) when shipping FFTW3. Check redistribution terms separately. |

These are canonical filenames for the supported providers. A release lists
which features it enables. Ship a regular file at each selected path, even
when the upstream install uses a chain of SONAME symlinks. Install only one
candidate per provider into a fresh tree. The [libass loader](../src/libass_runtime.cpp)
probes `libass.so.9` before `libass.so` and can fall back to a system copy.
Verify the loaded path during tests. CSRI plugins, LuaLS and the private
NativeAOT service have separate layouts and are outside this table.

## Binary compatibility

- Target little-endian ELF64 x86-64 shared objects (`ET_DYN`). The initial
  reference environment for `linux-vcpkg` is Ubuntu 26.04. Require at most
  `GLIBC_2.43` in each artifact. For a [linux-xclang](build-clang.md#linux-xclang)
  package targeting glibc 2.28, enforce `GLIBC_2.28` on every included provider
  as well as the executable. Record its actual highest GLIBC requirement and CPU baseline.
  Avoid build-machine-specific ISA flags such as `-march=native`.
- For these providers, allow only glibc components in `DT_NEEDED`. The initial
  x86-64 list is `libc.so.6`, `libm.so.6`, `libmvec.so.1`, `libpthread.so.0`,
  `libdl.so.2`, `librt.so.1` and `ld-linux-x86-64.so.2`. Reject other entries,
  private glibc interfaces and dependencies on host C++ runtimes. Omit
  `RPATH` and `RUNPATH`. A container containing the missing libraries can mask
  a packaging failure.
- Export the public C ABI. Hide symbols from private static archives,
  especially FFmpeg. Keep allocation, destruction and C++ exception handling
  inside the owning module. Respect borrowed buffer lifetimes and use the
  matching release function for owned handles. The [loader](../libaegisub/common/native_library.cpp)
  uses `RTLD_LOCAL`, which alone cannot guarantee symbol isolation.
- [LsmasNative](../src/video_provider_lsmasnative.cpp) can pass a borrowed
  `AVFrame` to [libplacebo](../src/video_renderer_placebo_gl.cpp). For this
  path, pin compatible FFmpeg headers, library ABIs and build options across
  both producers. Record them together. Test map, draw, unmap and release
  on the exact pair, including seeking and shutdown. Independent library
  loading alone cannot establish compatibility.
- Document any runtime access to drivers, font files, configuration or other
  host services. Exercise those paths in isolation. A provider that requires
  another third-party shared library, even via `dlopen`, fails this contract.

## Release handoff and verification

1. Publish the standalone file, corresponding public headers where required,
   version, source revision, target, build options, dependency versions and
   SHA-256 checksums. Preserve notices, corresponding source and relink
   materials as required by the selected licenses, including static inputs.
2. Pin each selected artifact and its checksum in the consuming release.
   Inspect the final extracted file before loading it. For example, from
   the staged application directory on Linux, run the following on FFMS2.

   ```sh
   set -eu
   so=runtimes/libffms2.so
   test -f "$so"
   test ! -L "$so"
   readelf -hW "$so"
   readelf -dW "$so"
   readelf -VW "$so"
   nm -D --defined-only "$so"
   sha256sum "$so"
   ```

3. Compare the ELF header, dependency list, version needs, exports and digest
   with the producer's contract. Check version components numerically.
   Load each verified file alone with immediate symbol resolution in a clean
   baseline environment without development packages or library path overrides.
4. Run the application from a different working directory with the selected
   features compiled in. Confirm the actual paths and capabilities, then run
   the operations in the table. Repeat with one compatible provider replaced.
   Check a missing or incompatible provider too. A system fallback or a
   disabled feature cannot count as a successful test of the packaged file.
