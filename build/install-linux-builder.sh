#!/usr/bin/env bash
set -euo pipefail

bash build/prepare-linux-xclang.sh
export PATH="$AEGISUB_XCLANG_ROOT/toolchain/bin:$PATH"
triplet=x64-linux-xclang
"$VCPKG_ROOT/vcpkg" install --triplet="$triplet" --host-triplet="$triplet" \
    --overlay-triplets="$PWD/cmake" --overlay-ports="$AEGISUB_XCLANG_ROOT/ports" \
    --overlay-ports="$PWD/cmake/vcpkg-ports" --x-install-root=/work/vcpkg_installed \
    --binarysource=clear --clean-buildtrees-after-build --clean-packages-after-build

dotnet restore build/packages.cs -r linux-x64
cd managed
dotnet restore Aegisub.Runtime/Aegisub.Runtime.csproj -r linux-x64 \
    -p:NativeLib=Static -p:WithSceneChange=ON
