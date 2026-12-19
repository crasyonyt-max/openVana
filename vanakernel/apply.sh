#!/bin/sh
# Turn a Linux source tree into VanaKernel: copy the VanaKernel files (src/) into it and
# apply the VanaKernel patches (patches/*.patch, -p1, in order). Safe to run twice.
# usage: apply.sh LINUX_SOURCE_DIR
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
SRC=${1:?usage: apply.sh LINUX_SOURCE_DIR}
[ -f "$SRC/Makefile" ] && [ -d "$SRC/kernel" ] || { echo "apply.sh: $SRC is not a Linux source tree" >&2; exit 1; }
cp -R "$HERE/src/." "$SRC/"
for p in "$HERE"/patches/*.patch; do
    stamp="$SRC/.vanakernel-$(basename "$p").applied"
    [ -e "$stamp" ] && continue
    if ! patch -d "$SRC" -p1 --dry-run -s < "$p" >/dev/null; then
        echo "apply.sh: $(basename "$p") does not apply to $(basename "$SRC") — the VanaKernel patches need updating for this Linux version" >&2
        exit 1
    fi
    patch -d "$SRC" -p1 -s < "$p"
    touch "$stamp"
done
echo "VanaKernel $(cat "$HERE/VERSION") applied to $(basename "$SRC")"
