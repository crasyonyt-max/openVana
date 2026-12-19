#!/bin/bash
# Pack the openVana 27 tree, VanaKernel 2.1 and the initramfs into a hybrid BIOS/UEFI ISO.
# Usage: build-iso.sh ROOT KERNEL_DIR OUT.iso
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$1; KDIR=$2; OUT=$3
ISO=$(mktemp -d); trap 'rm -rf "$ISO"' EXIT
mkdir -p "$ISO/boot/grub" "$ISO/live"
cp "$KDIR/vmlinuz" "$ISO/boot/vmlinuz"
"$HERE/mkinitramfs.sh" "$ROOT" "$ISO/boot/initramfs.img"
cp "$HERE/grub.cfg" "$ISO/boot/grub/grub.cfg"
mksquashfs "$ROOT" "$ISO/live/rootfs.sqfs" -comp zstd -Xcompression-level ${SQFS_LEVEL:-19} -b 1M -noappend -no-progress \
    -wildcards -e 'sources' 'sources/*' 'openvana-steps' 'openvana-build' '.openvana-*' 'proc/*' 'sys/*' 'dev/*' 'run/*' 'tmp/*'
grub-mkrescue -o "$OUT" "$ISO" -volid OPENVANA27
echo "ISO: $OUT ($(du -h "$OUT" | cut -f1))"
