#!/usr/bin/env bash
set -euo pipefail

# Use a private Linux checkout so version generation and permission tests never
# write through the source mount. Overlay tracked edits without importing host
# build caches or CMakeLists.user.txt.
cd /work
preset=${AEGISUB_LINUX_PRESET:-linux-vcpkg}
case "$preset" in
    linux-vcpkg|linux-xclang) ;;
    *) echo "Unsupported build preset: $preset" >&2; exit 2 ;;
esac

git -c safe.directory=/source/.git clone --quiet --no-hardlinks /source aegisub
cd aegisub
git -C /source -c safe.directory=/source -c core.filemode=false -c core.autocrlf=input \
    diff --binary --no-ext-diff --ignore-submodules=all HEAD |
    git apply --allow-empty

baseline=$(python3 -c 'import json; print(json.load(open("vcpkg.json"))["builtin-baseline"])')
if [[ $(git -C "$VCPKG_ROOT" rev-parse HEAD) != "$baseline" ]]; then
    echo "Rebuild the builder with VCPKG_REF=$baseline" >&2
    exit 2
fi

if [[ $preset == linux-xclang && -n ${AEGISUB_BUILDER_IMAGE:-} ]]; then
    expected=$(python3 build/linux-builder.py)
    if [[ $expected != "$AEGISUB_BUILDER_IMAGE" ]]; then
        echo "Builder inputs have changed. Use $expected" >&2
        exit 2
    fi
fi

luasocket=$(git rev-parse HEAD:vendor/luasocket)
git -C /source/vendor/luasocket -c safe.directory=/source/vendor/luasocket archive "$luasocket" |
    tar -xf - -C vendor/luasocket
if [[ $preset == linux-xclang && -n ${AEGISUB_PACKAGE_PROVIDERS:-} ]]; then
    dotnet build/package-portable.cs -- --mode prepare-dependency --platform linux-x64
else
    mkdir -p include
    cp -R /source/include/{ass,ffms2,libplacebo,ragbag} include/
fi
for header in ass/ass.h ass/ass_types.h ffms2/ffms.h libplacebo/config.h ragbag/subtitle_plugin_api.h; do
    if [[ ! -f include/$header ]]; then
        echo "Missing include/$header (see docs/build-clang.md)" >&2
        exit 2
    fi
done

# Only stage Linux provider files. Other runtimes in a Windows checkout may
# include executables and helper tools for a different platform.
for provider in ass ffms2 lsmasnative placebo scenechange_wwxd scenechange_xvid; do
    so="runtimes/lib$provider.so"
    if [[ ! -f $so ]]; then so="/source/$so"; fi
    if [[ -f $so ]]; then
        install -Dm644 "$so" "build-dir-$preset/runtimes/lib$provider.so"
        if [[ -d /source/provider-info/lib$provider ]]; then
            mkdir -p "build-dir-$preset/provider-info"
            cp -R "/source/provider-info/lib$provider" "build-dir-$preset/provider-info/"
        fi
    fi
done

git rev-parse HEAD
if [[ $preset == linux-xclang && -n ${AEGISUB_BUILDER_IMAGE:-} ]]; then
    mkdir -p "build-dir-$preset"
    ln -s /work/vcpkg_installed "build-dir-$preset/vcpkg_installed"
    cmake --preset "$preset" -DVCPKG_MANIFEST_INSTALL=OFF
    cmake --build --preset "$preset"
    ctest --preset "$preset"
else
    if [[ $preset == linux-xclang ]]; then
        export AEGISUB_XCLANG_ROOT=/work/xclang
        bash build/prepare-linux-xclang.sh
    fi
    cmake --workflow --preset "$preset"
fi
if [[ $preset == linux-xclang && -n ${AEGISUB_PACKAGE_PROVIDERS:-} ]]; then
    bash tests/smoke/package_linux_portable.sh "build-dir-$preset"
    exec dotnet build/package-portable.cs -- --mode package --platform linux-x64 \
        --build-dir "build-dir-$preset" --providers "$AEGISUB_PACKAGE_PROVIDERS"
fi
