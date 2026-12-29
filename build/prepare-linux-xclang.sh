#!/usr/bin/env bash
# Run in the Linux vcpkg builder. Keep the old libc isolated from build tools.
set -euo pipefail
: "${AEGISUB_XCLANG_ROOT:?Set an absolute directory for the private toolchain}"
: "${VCPKG_ROOT:?Set VCPKG_ROOT to the manifest baseline}"
root=$AEGISUB_XCLANG_ROOT
[[ $root = /* && $(uname -m) = x86_64 ]] || { echo 'Expected an absolute path on Linux x86-64' >&2; exit 1; }
cache=${XCLANG_DOWNLOADS:-$root/downloads}
mkdir -p "$cache" "$root"
fetch() {
    local url=$1 sha=$2 file="$cache/${1##*/}"
    if [[ ! -f $file ]]; then
        curl --fail --location --retry 3 --output "$file.part" "$url"
        echo "$sha  $file.part" | sha256sum -c -
        mv "$file.part" "$file"
    else
        echo "$sha  $file" | sha256sum -c -
    fi
}
version=23.1.6.1
archive=xclang-$version-x86_64-unknown-linux-gnu.tar.xz
fetch "https://github.com/clice-io/xclang/releases/download/$version/$archive" \
    6d46d5fc5b56c88f2529d7318f886b3dfa790e384a8ec42dfbc33d58af10eb7e
# NativeAOT uses getrandom and getentropy, absent from xclang's glibc 2.17.
ubuntu=https://archive.ubuntu.com/ubuntu/pool/main
fetch "$ubuntu/g/glibc/libc6_2.27-3ubuntu1_amd64.deb" 1e1eb86fd646aa68f7144ec692b837b6b352d215880c6a2d0c92c19d36938427
fetch "$ubuntu/g/glibc/libc6-dev_2.27-3ubuntu1_amd64.deb" e426c70a940a7d0c5c95823a5fd01f26bd8bcb08d109df2f8c96c439da8dc440
fetch "$ubuntu/l/linux/linux-libc-dev_4.15.0-20.21_amd64.deb" 4a73fc5ea2d0284e9c9c84cba68cbe5880505afbae0a3201c65c336daf8f8239
mkdir "$root/toolchain" "$root/sysroot" "$root/ports"
tar -xJf "$cache/$archive" --strip-components=1 -C "$root/toolchain"
for deb in libc6_2.27-3ubuntu1 libc6-dev_2.27-3ubuntu1 linux-libc-dev_4.15.0-20.21; do
    dpkg-deb -x "$cache/${deb}_amd64.deb" "$root/sysroot"
done
cd "$root/sysroot"
# Absolute symlinks in the development package would resolve to host glibc.
for file in usr/lib/x86_64-linux-gnu/*.so; do
    if [[ -L $file && $(readlink "$file") = /* ]]; then
        ln -sfn "../../..$(readlink "$file")" "$file"
    fi
done
ln -s "$root"/toolchain/x86_64-unknown-linux-gnu/usr/lib/{libc++*.a,libunwind.a,libatomic.a} usr/lib/
for header in X11 EGL GL GLES GLES2 GLES3 KHR xcb selinux; do
    ln -s /usr/include/"$header" usr/include/
done
ln -s /usr/lib/x86_64-linux-gnu/lib{GL*,EGL,X*,SM,ICE,xcb,selinux}.so usr/lib/
# Meson and Autotools also invoke the drivers directly, outside CMake.
sed -i 's|^--sysroot=.*|--sysroot=<CFGDIR>/../../sysroot|' "$root/toolchain/bin/x86_64-unknown-linux-gnu.cfg"
# Only the host D-Bus client is loaded. The daemon's systemd feature requires
# newer kernel headers and threads.h, which the target SDK does not have.
cp -R "$VCPKG_ROOT/ports/dbus" "$root/ports/dbus"
python3 - "$root/ports/dbus/vcpkg.json" <<'PY'
import json, pathlib, sys
path = pathlib.Path(sys.argv[1])
port = json.loads(path.read_text())
if [feature['name'] for feature in port.pop('default-features')] != ['systemd']:
    sys.exit('Review the D-Bus defaults at this vcpkg baseline')
path.write_text(json.dumps(port, indent=2) + chr(10))
PY
"$root/toolchain/bin/clang++" --version
