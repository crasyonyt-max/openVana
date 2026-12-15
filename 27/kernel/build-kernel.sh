#!/bin/bash
# Build VanaKernel 2.0 for openVana 27 (newest stable Linux + vanakernel27.config) and install its
# modules into the openVana 27 tree.  Usage: build-kernel.sh OUTDIR [ROOT]
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=$1; ROOT=${2:-}
KVER=${KVER:-$(curl -fsSL https://www.kernel.org/releases.json | tr -d ' \n' | grep -o '"moniker":"stable","version":"[0-9.]*"' | grep -o '[0-9][0-9.]*' | sort -V | tail -1)}
[ -n "$KVER" ] || { echo "could not determine kernel version"; exit 1; }
mkdir -p "$OUT"; cd "$OUT"
[ -d "linux-$KVER" ] || curl -fsSL "https://cdn.kernel.org/pub/linux/kernel/v${KVER%%.*}.x/linux-$KVER.tar.xz" | tar -xJ
cd "linux-$KVER"
make -s x86_64_defconfig
scripts/kconfig/merge_config.sh -m .config "$HERE/vanakernel27.config" >/dev/null
make -s olddefconfig
for opt in 'CONFIG_LOCALVERSION="-VanaKernel2.0"' 'CONFIG_NTSYNC=y' 'CONFIG_SND_SOC_SOF_PCI=m' 'CONFIG_SQUASHFS=y'; do
    grep -qx "$opt" .config || { echo "config check failed: $opt"; exit 1; }
done
make -j"$(nproc)" bzImage modules
cp arch/x86/boot/bzImage "$OUT/vmlinuz"
make -s kernelrelease > "$OUT/release"
if [ -n "$ROOT" ]; then
    make -s INSTALL_MOD_PATH="$ROOT/usr" INSTALL_MOD_STRIP=1 modules_install
    depmod -b "$ROOT/usr" "$(cat "$OUT/release")"
fi
echo "VanaKernel 2.0 $(cat "$OUT/release") built"
