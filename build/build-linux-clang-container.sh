#!/usr/bin/env bash
set -euo pipefail

artifact_dir=$(mktemp -d /artifacts/run-XXXXXXXX)
trap 'printf "%s\n" "$?" > "$artifact_dir/exit-code.txt"' EXIT
printf 'Artifacts: %s\n' "$artifact_dir"
if [[ ! -f /source/include/ragbag/subtitle_plugin_api.h ]]; then
    echo 'Prepare include/ragbag/subtitle_plugin_api.h before running the container build' >&2
    exit 2
fi
useradd --create-home --uid 1001 aegisub-build
cd /source
git_dir=/source/.git
if [[ -f $git_dir ]]; then
    # The gitfile contains a Windows path. Its worktree ID is also the directory
    # name under the read-only common Git mount, where commondir resolves normally.
    git_dir=/git-common/worktrees/$(basename "$(tr -d '\r' < .git)")
    if [[ ! -f $git_dir/commondir ]]; then
        echo 'Mount the common Git directory at /git-common (read-only) for linked checkouts' >&2
        exit 2
    fi
fi
# Populate from the current index and working files so deleted paths stay deleted.
git -c safe.directory="$git_dir" clone --no-hardlinks --no-checkout "$git_dir" /work/source
git -C /work/source read-tree HEAD
git --git-dir="$git_dir" --work-tree=/source ls-files -z |
    while IFS= read -r -d '' file; do
        if [[ -e $file || -L $file ]]; then
            printf '%s\0' "$file"
        fi
    done | tar --exclude='.git' --null -T - -cf - | tar -xf - -C /work/source
mkdir -p /work/source/include/ragbag
cp include/ragbag/subtitle_plugin_api.h /work/source/include/ragbag/
if [[ -f include/miniaudio.h ]]; then
    cp include/miniaudio.h /work/source/include/
fi
if [[ -d include/fast_float ]]; then
    cp -r include/fast_float /work/source/include/
fi
if [[ -d include/stringzilla ]]; then
    cp -r include/stringzilla /work/source/include/
fi
cd /work/source
while IFS= read -r -d '' entry; do
    if [[ "$entry" == i/lf* && "$entry" == *w/crlf* ]]; then
        sed -i 's/\r$//' "${entry#*$'\t'}"
    fi
done < <(git ls-files --eol -z)
find . -path './.git' -prune -o -type f -name '*.sh' -exec sed -i 's/\r$//' {} +
chown -R aegisub-build:aegisub-build /work/source
{
    git -c safe.directory=/work/source rev-parse HEAD
    sha256sum include/ragbag/subtitle_plugin_api.h
    if [[ -f include/stringzilla/stringzilla.h ]]; then
        grep -E '^#define STRINGZILLA_H_VERSION_(MAJOR|MINOR|PATCH)' include/stringzilla/stringzilla.h
    fi
    clang --version
    cmake --version
    dotnet --version
    locale
    dpkg-query -W
} > "$artifact_dir/environment.txt"

set +e
timeout --kill-after=5s 1800s runuser -u aegisub-build -- env CMAKE_BUILD_PARALLEL_LEVEL="${JOBS:-8}" \
    cmake --workflow --preset linux-clang \
    2>&1 | tee "$artifact_dir/build.log"
status=${PIPESTATUS[0]}
set -e
if [[ -f build-dir-linux-clang/aegisub ]]; then
    cp build-dir-linux-clang/aegisub "$artifact_dir/"
    (cd "$artifact_dir" && sha256sum aegisub > aegisub.sha256)
    ldd build-dir-linux-clang/aegisub > "$artifact_dir/aegisub-ldd.txt"
fi
if [[ -f build-dir-linux-clang/libAegisub.Runtime.so ]]; then
    cp build-dir-linux-clang/libAegisub.Runtime.so "$artifact_dir/"
fi
if [[ -f build-dir-linux-clang/clang-unit-tests.xml ]]; then
    cp build-dir-linux-clang/clang-unit-tests.xml "$artifact_dir/"
fi
if [[ -f build-dir-linux-clang/gtest-run ]]; then
    cp build-dir-linux-clang/gtest-run "$artifact_dir/"
fi
if [[ -d build-dir-linux-clang/Testing ]]; then
    cp -r build-dir-linux-clang/Testing "$artifact_dir/"
fi
exit "$status"
