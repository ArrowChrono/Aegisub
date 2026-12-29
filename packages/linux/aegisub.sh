#!/bin/sh
set -eu
root=$(dirname "$(readlink -f "$0")")
export AEGISUB_DATA_DIR="$root/share"
exec "$root/bin/aegisub" "$@"
