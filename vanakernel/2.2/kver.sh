#!/bin/sh
# Print the newest Linux release of the series VanaKernel is based on (vanakernel/LINUX, e.g. 7.3 -> 7.3.10).
# Reads the file listing on www.kernel.org (the CDN listing can lag behind), so it also works
# after the series has left the front page.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
series=$(cat "$HERE/LINUX")
curl -fsSL "https://www.kernel.org/pub/linux/kernel/v${series%%.*}.x/" \
    | grep -o "linux-${series}\(\.[0-9]*\)\?\.tar\.xz" | sed 's/^linux-//; s/\.tar\.xz$//' | sort -uV | tail -1
