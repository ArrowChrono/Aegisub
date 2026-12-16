# Installed CoreAPI smoke test

Build `aegisub_core_c_api`, `aegisub_core_c_api_static`, `aegisub_fontcollector` and `aegisub_fontcollector_api` in the producer build first. Run the following from the repository root with a fresh prefix and consumer directory.

```powershell
cmake --install build-dir --config Release --component CoreAPI --prefix build-dir/sdk-release
cmake -S tests/smoke/installed_core_api -B build-dir/client-release -DSDK_COMPONENT=Shared -DAegisubCoreCAPI_DIR=build-dir/sdk-release/lib/cmake/AegisubCoreCAPI
cmake --build build-dir/client-release --config Release
ctest --test-dir build-dir/client-release -C Release -V
```

Use `Shared` without the producer's dependency toolchain. Repeat with `-DSDK_COMPONENT=Static` and with the option omitted, supplying the native dependency toolchain and triplet for both. Keep vcpkg app-local deployment enabled on Windows or make the native dependency DLLs available to static consumers. The installed `bin` directory covers the shared libraries and may omit dependencies used only by a static link. Both cases exercise shared and static exports. Each links a C version probe and the existing FontCollector smoke test against installed headers and libraries.

Run Release and RelWithDebInfo consumers against each of three prefixes, installing Release alone, RelWithDebInfo alone and then both in order. Each consumer should prefer its own configuration and fall back to the other when missing. Configuration logs show the import order and available configurations. The generated `<test>-<configuration>.txt` files record link and runtime paths.

The two installs share `bin` and `lib`. Save the CoreAPI install manifest and compare binary hashes after each install before interpreting the dual-prefix result. Use separate prefixes when the exact binary configuration matters.
