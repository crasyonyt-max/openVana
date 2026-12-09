#!/bin/bash
# Build the openVana 27 initramfs from programs of the openVana 27 tree.  Usage: mkinitramfs.sh ROOT OUT
set -euo pipefail
ROOT=$1; OUT=$2; HERE=$(cd "$(dirname "$0")" && pwd)
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
mkdir -p "$W"/{usr/bin,usr/lib,proc,sys,dev,run}
ln -s usr/bin "$W/bin"; ln -s usr/bin "$W/sbin"; ln -s usr/bin "$W/usr/sbin"; ln -s usr/lib "$W/lib"; ln -s usr/lib "$W/lib64"
for p in bash mount umount switch_root blkid mkdir sleep seq cat ls; do
    src=$(chroot "$ROOT" sh -c "command -v $p")
    cp -L "$ROOT$src" "$W/usr/bin/$p"
    chroot "$ROOT" ldd "$src" | grep -o '/[^ ]*' | while read -r lib; do
        cp -Ln "$ROOT$lib" "$W/usr/lib/" 2>/dev/null || true
    done
done
install -m755 "$HERE/init" "$W/init"
(cd "$W" && find . | cpio -o -H newc --quiet | zstd -19 -q) > "$OUT"
echo "initramfs: $(du -h "$OUT" | cut -f1)"
