#!/bin/bash
# Build openVana 27 (stage 1: LFS base + VanaKernel 27 + vpm, bootable live ISO).
#   build.sh lfs | system | kernel | iso | all       (run as root; LFS=/mnt/lfs by default)
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
export LFS=${LFS:-/mnt/lfs}
OUT=${OUT:-$HERE/out}
mkdir -p "$OUT"

lfs()    { "$HERE/lfs/run.sh" sources; "$HERE/lfs/run.sh" build; }
system() {
    mkdir -p "$LFS/openvana-build"; cp -r "$HERE/vpm" "$LFS/openvana-build/"
    cp "$HERE/system/configure.sh" "$LFS/openvana-build/"
    for d in dev dev/pts proc sys run; do mountpoint -q "$LFS/$d" || mount --bind "/$d" "$LFS/$d"; done
    trap 'for d in run sys proc dev/pts dev; do umount -l "$LFS/$d" 2>/dev/null || true; done' RETURN
    chroot "$LFS" /usr/bin/env -i HOME=/root PATH=/usr/bin:/usr/sbin bash -e /openvana-build/configure.sh
}
kernel() { "$HERE/kernel/build-kernel.sh" "$OUT/kernel" "$LFS"; }
iso()    { "$HERE/iso/build-iso.sh" "$LFS" "$OUT/kernel" "$OUT/openvana-27-preview-x86_64.iso"; }

case ${1:-all} in
    lfs) lfs ;; system) system ;; kernel) kernel ;; iso) iso ;;
    all) lfs; system; kernel; iso ;;
    *) echo "usage: build.sh lfs|system|kernel|iso|all"; exit 2 ;;
esac
