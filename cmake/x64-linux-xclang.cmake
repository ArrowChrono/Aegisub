set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_CMAKE_SYSTEM_NAME Linux)
set(VCPKG_BUILD_TYPE release)
set(VCPKG_ENV_PASSTHROUGH AEGISUB_XCLANG_ROOT)
set(VCPKG_CHAINLOAD_TOOLCHAIN_FILE "${CMAKE_CURRENT_LIST_DIR}/linux-xclang-toolchain.cmake")
set(ENV{CC} "$ENV{AEGISUB_XCLANG_ROOT}/toolchain/bin/clang")
set(ENV{CXX} "$ENV{AEGISUB_XCLANG_ROOT}/toolchain/bin/clang++")

# FindPkgConfig searches GTK's explicit -L paths before CMAKE_LIBRARY_PATH.
# Re-root those searches so wxWidgets and NanoSVG export target libc paths.
if(PORT STREQUAL "wxwidgets" OR PORT STREQUAL "nanosvg")
    list(APPEND VCPKG_CMAKE_CONFIGURE_OPTIONS
        "-DCMAKE_SYSROOT=$ENV{AEGISUB_XCLANG_ROOT}/sysroot")
endif()
