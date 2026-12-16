# Installed CoreAPI smoke test

Build `aegisub_core_c_api`, `aegisub_core_c_api_static`, `aegisub_fontcollector` and `aegisub_fontcollector_api` in the producer build first. Run the following from the repository root with a fresh prefix and consumer directory.

```powershell
cmake --install build-dir --config Release --component CoreAPI --prefix build-dir/sdk-release
cmake -S tests/smoke/installed_core_api -B build-dir/client-release -DSDK_COMPONENT=Shared "-DAegisubCoreCAPI_DIR=$PWD/build-dir/sdk-release/lib/cmake/AegisubCoreCAPI"
cmake --build build-dir/client-release --config Release
ctest --test-dir build-dir/client-release -C Release -V
```

Use `Shared` without the producer's dependency toolchain. Repeat with `-DSDK_COMPONENT=Static` and with the option omitted, supplying the native dependency toolchain and triplet for both. Keep vcpkg app-local deployment enabled on Windows or make the native dependency DLLs available to static consumers. The installed `bin` directory covers the shared libraries and may omit dependencies used only by a static link. Both cases exercise shared and static exports. Each links a C version probe and the existing FontCollector smoke test against installed headers and libraries.

On Windows, match the CRT for static links. For `static-aot-x64`, supply `-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded` and the producer’s `x64-windows-static-release` installation tree. The consumer resolves ICU import libraries from its own Windows SDK. An explicit `Shared` consumer can keep `/MD` and omit the toolchain. Keep allocations and releases paired through the public C API.

Use a separate prefix for each SDK configuration. Reinstalling the same configuration is supported. Installing a different configuration would overwrite files in `bin` and `lib`, so the installer rejects it. For an older prefix containing both sets of exports, install into a fresh directory.

After building both configurations in a multi-config producer, run the following with a fresh test directory. It verifies both installation orders and compares all installed paths and hashes before and after each rejection.

```powershell
cmake -DBUILD_DIR=build-dir -DTEST_ROOT=build-dir/sdk-check -P tests/smoke/installed_core_api/check_install.cmake
```

Run the consumers above against both `sdk-check/Release` and `sdk-check/RelWithDebInfo`. Build and test each consumer in Release and RelWithDebInfo to exercise the matching configuration and the fallback. The generated `<test>-<configuration>.txt` files record link and runtime paths.
