#!/bin/bash
# Build VanaKernel 2.1 Hydra (Server edition) as Debian packages (.deb):
# Linux + the VanaKernel patches (../../vanakernel/2.1) + Debian's amd64 config + hydra.config.
# Output: out/kernel/linux-image-*-vanakernel2.1-hydra_*.deb (+ headers)
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${OUT:-$HERE/../out}
# newest release of the Linux series VanaKernel is based on (override with KVER=x.y.z)
VK=${VANAKERNEL_DIR:-$HERE/../../vanakernel/2.1}; [ -d "$VK" ] || VK=/vanakernel   # the VanaKernel 2.1 tree (patches, files)
KVER=${KVER:-$("$VK/kver.sh")}
[ -n "$KVER" ] || { echo "could not determine kernel version"; exit 1; }
SRC=$OUT/linux-$KVER
mkdir -p "$OUT/kernel"

if [ ! -d "$SRC" ]; then
    curl -fL "https://cdn.kernel.org/pub/linux/kernel/v${KVER%%.*}.x/linux-$KVER.tar.xz" | tar -xJ -C "$OUT"
fi

# Debian's configuration, taken from Debian's current amd64 kernel package
work=$(mktemp -d)
pkg=$(apt-cache depends linux-image-amd64 | awk '/Depends: linux-image-[0-9]/ {print $2; exit}')
(cd "$work" && apt-get download "$pkg" && dpkg-deb --fsys-tarfile ./*.deb | tar -x --wildcards './boot/config-*')
cp "$work"/boot/config-* "$SRC/.config"
echo "Debian config: $(basename "$work"/boot/config-*)"
rm -rf "$work"

"$VK/apply.sh" "$SRC"
cd "$SRC"
scripts/kconfig/merge_config.sh -m .config "$VK/vanakernel.config" "$HERE/hydra.config"   # the edition fragment last: it has the last word
make olddefconfig
# make sure the important choices survived olddefconfig
for opt in 'CONFIG_LOCALVERSION="-vanakernel2.1-hydra"' 'CONFIG_VANAKERNEL=y' 'CONFIG_VANAKERNEL_EDITION="Hydra"' 'CONFIG_VANAKERNEL_PROFILE_SERVER=y' '# CONFIG_SMB_SERVER is not set' \
           '# CONFIG_STAGING is not set' 'CONFIG_DEBUG_INFO_NONE=y' 'CONFIG_DRM_BOCHS=m'; do
    grep -qx "$opt" .config || { echo "config check failed: $opt"; exit 1; }
done

rm -f ../linux-*.deb
make -j"$(nproc)" bindeb-pkg \
    KDEB_PKGVERSION="$KVER-1" DPKG_FLAGS=-d KBUILD_BUILD_USER=vanakernel KBUILD_BUILD_HOST=openvana
rm -f "$OUT"/kernel/*.deb
cp ../linux-image-*-vanakernel2.1-hydra_*.deb ../linux-headers-*-vanakernel2.1-hydra_*.deb "$OUT/kernel/"
make -s kernelrelease > "$OUT/kernel/release"
echo "VanaKernel 2.1 Hydra $(cat "$OUT/kernel/release") built:"; ls -la "$OUT/kernel"
