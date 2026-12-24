#!/bin/sh
# Build VanaKernel 2.1 (Base edition): Linux + the VanaKernel patches (../../vanakernel/2.1) + vanakernel.config.
# Output: out/kernel/bzImage and out/kernel/modules/lib/modules/<ver>/
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${OUT:-$HERE/../out}
# Default: the newest release of the Linux series VanaKernel is based on (override with KVER=x.y.z)
VK=${VANAKERNEL_DIR:-$HERE/../../vanakernel/2.1}; [ -d "$VK" ] || VK=/vanakernel   # the VanaKernel 2.1 tree (patches, files)
KVER=${KVER:-$("$VK/kver.sh")}
[ -n "$KVER" ] || { echo "could not determine kernel version"; exit 1; }
SRC=$OUT/linux-$KVER

mkdir -p "$OUT/kernel"
if [ ! -d "$SRC" ]; then
    curl -fL "https://cdn.kernel.org/pub/linux/kernel/v${KVER%%.*}.x/linux-$KVER.tar.xz" \
        | tar -xJ -C "$OUT"
fi

cd "$SRC"
"$VK/apply.sh" "$SRC"

make x86_64_defconfig
scripts/kconfig/merge_config.sh -m .config "$VK/vanakernel.config" "$HERE/vanakernel.config"   # the edition fragment last: it has the last word
make olddefconfig
for opt in 'CONFIG_VANAKERNEL=y' 'CONFIG_VANAKERNEL_EDITION="Base"' 'CONFIG_VANAKERNEL_PROFILE_DESKTOP=y' 'CONFIG_LOCALVERSION="-VanaKernel2.1"'; do
    grep -qx "$opt" .config || { echo "config check failed: $opt"; exit 1; }
done
make -j"$(nproc)" KBUILD_BUILD_USER=vanakernel KBUILD_BUILD_HOST=openvana bzImage modules

cp arch/x86/boot/bzImage "$OUT/kernel/bzImage"
rm -rf "$OUT/kernel/modules"
make INSTALL_MOD_PATH="$OUT/kernel/modules" INSTALL_MOD_STRIP=1 modules_install
make -s kernelrelease > "$OUT/kernel/release"
echo "VanaKernel 2.1 $(cat "$OUT/kernel/release") built."
