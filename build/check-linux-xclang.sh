#!/usr/bin/env bash
# Check the executable at build time and each selected provider at packaging time.
set -euo pipefail
export LC_ALL=C
file=$1
header=$(readelf -hW "$file")
for field in 'Class:.*ELF64' 'Data:.*little endian' 'Machine:.*X86-64'; do
    grep -q "$field" <<< "$header" || { echo "Expected Linux x86-64 ELF: $file" >&2; exit 1; }
done
versions=$(readelf -VW "$file")
if grep -Eq 'GLIBC_PRIVATE|GLIBCXX_|CXXABI_' <<< "$versions"; then
    echo "Unexpected private glibc or shared C++ ABI dependency in $file" >&2
    exit 1
fi
highest=$(grep -oE 'GLIBC_[0-9.]+' <<< "$versions" | sort -Vu | tail -1)
echo "$file requires $highest"
if ! printf '%s\n' "$highest" GLIBC_2.28 | sort -V -C; then
    echo 'linux-xclang exceeds the GLIBC_2.28 release ceiling' >&2
    exit 1
fi
imports=$(readelf -dW "$file")
if grep -E 'RPATH|RUNPATH|NEEDED.*(libstdc[+][+]|libc[+][+]|libgcc_s|libunwind|libAegisub[.]Runtime)[.]so' <<< "$imports"; then
    echo "Unexpected runtime dependency or search path in $file" >&2
    exit 1
fi
if [[ ${2:-} == provider ]]; then
    if grep -q 'FLAGS_1.*PIE' <<< "$imports"; then echo "Expected a provider, got an executable: $file" >&2; exit 1; fi
    grep -q 'Type:.*DYN' <<< "$header" || { echo "Expected shared object: $file" >&2; exit 1; }
    if grep NEEDED <<< "$imports" | grep -Ev '\[(lib(c|m)\.so\.6|lib(mvec|rt)\.so\.1|libpthread\.so\.0|libdl\.so\.2|ld-linux-x86-64\.so\.2)\]'; then
        echo "Unexpected provider dependency in $file" >&2
        exit 1
    fi
    exit 0
fi
symbols=$(nm --defined-only "$file")
apis=(watch zip dap)
if [[ ${2:-1} == 1 ]]; then apis+=(discord); fi
for api in "${apis[@]}"; do
    grep -q " T aegisub_${api}_get_api$" <<< "$symbols" || { echo "Missing NativeAOT entry point for $api" >&2; exit 1; }
done
