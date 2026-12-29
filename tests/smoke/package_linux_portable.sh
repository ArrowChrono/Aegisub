#!/usr/bin/env bash
# Run against a linux-xclang build using the pinned LsmasNative release.
set -euo pipefail
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
package=(dotnet build/package-portable.cs -- --mode package --platform linux-x64
    --output-dir "$out" --package-name test-linux)
"${package[@]}" --build-dir "$1" --providers lsmasnative
(
    cd "$out"
    sha256sum -c test-linux.tar.xz.sha256
    mkdir 'new location'
    tar -xJf test-linux.tar.xz -C 'new location'
    cd 'new location/test-linux'
    sha256sum --quiet -c SHA256SUMS
    test -x aegisub
    test -x bin/aegisub
    test -s bin/runtimes/liblsmasnative.so
    test -s licenses/lsmasnative/build-manifest.json
    test -s licenses/lsmasnative/licenses/L-SMASH-Works.txt
    test ! -e bin/runtimes/libass.so
    test -s licenses/NativeAOT/LICENSE.TXT
    test -s licenses/NativeAOT/THIRD-PARTY-NOTICES.TXT
    test -s licenses/NativeAOT/MIR.SceneChange.txt
    test -s licenses/vcpkg/wxwidgets.txt
    test -s licenses/Aegisub.txt
    test -s share/locale/sr_RS@latin/LC_MESSAGES/aegisub.mo
    test -s share/locale/sr_RS/LC_MESSAGES/aegisub.mo
    test -d share/automation/include
    HOME="$out" timeout 15 ./aegisub --help >/dev/null
)
# Substitute mismatched metadata without writing into the actual build tree.
build=$(realpath "$1")
fixture="$out/fixture"
info="$fixture/provider-info/liblsmasnative"
mkdir -p "$info"
ln -s "$build"/{aegisub,watch,vcpkg_installed,*.gmo} "$fixture/"
ln -s "$out/new location/test-linux/bin/runtimes" "$fixture/runtimes"
# Exercise the local provider contract without the pinned download overriding it.
python3 - "$out/local.json" <<'PY'
import json, pathlib, sys
spec = json.loads(pathlib.Path('build/package-portable.linux.json').read_text())
spec['common'] = str(pathlib.Path('build', spec['common']).resolve())
del spec['dependency']
pathlib.Path(sys.argv[1]).write_text(json.dumps(spec))
PY
printf '%s\n' '{"sha256":"wrong"}' > "$info/build-manifest.json"
cp LICENCE "$info/notice"
reject() {
    if "${package[@]}" --build-dir "$fixture" --spec "$out/local.json" --providers "$1" --skip-zip >"$out/error" 2>&1; then exit 1; fi
    grep -q "$2" "$out/error" || { cat "$out/error"; exit 1; }
}
reject invalid 'Unknown provider'
reject lsmasnative 'SHA-256 mismatch'
