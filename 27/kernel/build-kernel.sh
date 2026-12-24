#!/bin/bash
# Build VanaKernel 2.2 (27 edition: Linux + the VanaKernel patches + vanakernel27.config) and install its
# modules into the openVana 27 tree.  Usage: build-kernel.sh OUTDIR [ROOT]
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=$1; ROOT=${2:-}
VK=${VANAKERNEL_DIR:-$HERE/../../vanakernel/2.2}; [ -d "$VK" ] || VK=/vanakernel   # the VanaKernel 2.2 tree (patches, files)
KVER=${KVER:-$("$VK/kver.sh")}
[ -n "$KVER" ] || { echo "could not determine kernel version"; exit 1; }
mkdir -p "$OUT"; cd "$OUT"
[ -d "linux-$KVER" ] || curl -fsSL "https://cdn.kernel.org/pub/linux/kernel/v${KVER%%.*}.x/linux-$KVER.tar.xz" | tar -xJ
"$VK/apply.sh" "$OUT/linux-$KVER"
cd "linux-$KVER"
make -s x86_64_defconfig
# shared VanaKernel settings first, so the edition's own fragment has the last word
scripts/kconfig/merge_config.sh -m .config "$VK/vanakernel.config" "$HERE/vanakernel27.config" >/dev/null
make -s olddefconfig
for opt in 'CONFIG_LOCALVERSION="-VanaKernel2.2"' 'CONFIG_VANAKERNEL_VERSION="2.2"' 'CONFIG_VANAKERNEL=y' 'CONFIG_VANAKERNEL_EDITION="27"' 'CONFIG_VANAKERNEL_PROFILE_GAMING=y' 'CONFIG_NTSYNC=y' 'CONFIG_SND_SOC_SOF_PCI=m' 'CONFIG_SQUASHFS=y'; do
    grep -qx "$opt" .config || { echo "config check failed: $opt"; exit 1; }
done
make -j"$(nproc)" KBUILD_BUILD_USER=vanakernel KBUILD_BUILD_HOST=openvana bzImage modules
cp arch/x86/boot/bzImage "$OUT/vmlinuz"
make -s kernelrelease > "$OUT/release"
if [ -n "$ROOT" ]; then
    make -s INSTALL_MOD_PATH="$ROOT/usr" INSTALL_MOD_STRIP=1 modules_install
    depmod -b "$ROOT/usr" "$(cat "$OUT/release")"
fi
echo "VanaKernel 2.2 $(cat "$OUT/release") built"
