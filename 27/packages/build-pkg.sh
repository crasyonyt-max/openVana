#!/bin/bash
# Build openVana 27 packages from recipes and turn them into .vpm packages.
#   build-pkg.sh NAME [NAME...]     (run as root on the build host; LFS=/mnt/lfs)
#
# For every recipe (packages/<name>/recipe): download + verify the source (and patches),
# compile and install it inside the openVana 27 tree, find exactly which files the install
# created or changed (file list before/after), pack those as <name>-<version>.vpm into
# $REPO, and register the package with vpm. Already registered versions are skipped.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
export LFS=${LFS:-/mnt/lfs}
REPO=${REPO:-$HERE/../out/repo}
JOBS=${JOBS:-$(nproc)}
MIRROR=${MIRROR:-https://ftp.osuosl.org/pub/blfs/conglomeration}
PATCHES=${PATCHES:-https://www.linuxfromscratch.org/patches/blfs/13.1}
mkdir -p "$REPO" "$LFS/sources" "$LFS/openvana-build"
cp -r "$HERE/../vpm" "$LFS/openvana-build/"

mount_vfs() { for d in dev dev/pts proc sys run; do mountpoint -q "$LFS/$d" || mount --bind "/$d" "$LFS/$d"; done; }
umount_vfs() { for d in run sys proc dev/pts dev; do umount -l "$LFS/$d" 2>/dev/null || true; done; }
trap umount_vfs EXIT

build_one() {
    local name=$1 recipe=$HERE/$1/recipe
    [ -f "$recipe" ] || { echo "no recipe: $name"; exit 1; }
    # shellcheck disable=SC1090
    local version source md5 depends patches="" release=1
    eval "$(grep -E '^(version|source|md5|depends|patches|release)=' "$recipe")"
    local pkgver=$version-$release      # package revision: same upstream version, changed recipe
    if [ -f "$LFS/var/lib/vpm/installed/$name/info.json" ] &&
       grep -q "\"version\": \"$pkgver\"" "$LFS/var/lib/vpm/installed/$name/info.json"; then
        echo "$name $pkgver: already built"; return
    fi
    for dep in $depends; do build_one "$dep"; done
    local srchash=""                                   # openVana's own code: rebuild whenever it changed
    if [[ $source == local:* ]]; then
        srchash=$(cd "$HERE/.." && find "${source#local:}" -type f -print0 | sort -z | xargs -0 md5sum | md5sum | cut -c1-32)
        [ "$(cat "$REPO/$name.srchash" 2>/dev/null)" = "$srchash" ] || rm -f "$REPO/$name-$pkgver.vpm"
    fi
    if [ -s "$REPO/$name-$pkgver.vpm" ]; then          # built before (e.g. CI cache): just install it
        mount_vfs; cp "$REPO/$name-$pkgver.vpm" "$LFS/tmp/"
        chroot "$LFS" /usr/bin/env -i PATH=/usr/bin:/usr/sbin python3 /openvana-build/vpm/vpm install "/tmp/$name-$pkgver.vpm" >/dev/null
        echo "$name $pkgver: installed from $REPO"; return
    fi
    echo "==> $name $pkgver"
    local tarball=${source##*/}
    if [[ $source == local:* ]]; then                   # openVana's own code from this repository
        tarball=$name-$version.tar.gz
        tar -czf "$LFS/sources/$tarball" -C "$HERE/.." --transform "s|^${source#local:}|$name-$version|" "${source#local:}"
        md5=$(md5sum < "$LFS/sources/$tarball" | cut -c1-32)
    fi
    # upstream first, then the BLFS source mirror (also holds GitHub-hosted tarballs)
    [ -s "$LFS/sources/$tarball" ] || curl -fsSL --retry 3 -o "$LFS/sources/$tarball" "$source" ||
        curl -fsSL --retry 3 -o "$LFS/sources/$tarball" "$MIRROR/${tarball%%-[0-9]*}/$tarball"
    echo "$md5  $LFS/sources/$tarball" | md5sum -c --quiet
    for p in $patches; do
        [ -s "$LFS/sources/$p" ] || curl -fsSL --retry 3 -o "$LFS/sources/$p" "$PATCHES/$p"
    done
    cp "$recipe" "$LFS/openvana-build/recipe"
    cat > "$LFS/openvana-build/run-recipe.sh" <<'EOF'
#!/bin/bash
# runs inside the openVana 27 tree: build + install one recipe, report the files it installed
set -euo pipefail
snapshot() {
    find / -xdev \( -path /proc -o -path /sys -o -path /dev -o -path /run -o -path /tmp \
         -o -path /sources -o -path '/openvana-*' -o -path /var/lib/vpm -o -path /var/cache \
         -o -path /root \) -prune -o \( -type f -o -type l \) -printf '%p\t%C@\t%s\n' | sort
}
source /openvana-build/recipe
snapshot > /tmp/before
work=/sources/build-$name; rm -rf "$work"; mkdir -p "$work"; cd "$work"
case $tarball in                                      # single files (e.g. certificates) are not unpacked
    *.tar*|*.tgz|*.zip) tar -xf "/sources/$tarball" ;;
    *) mkdir -p "$name-src" && cp "/sources/$tarball" "$name-src/" ;;
esac
cd "$(ls -d */ | head -1)"
export XORG_PREFIX=/usr XORG_CONFIG="--prefix=/usr --sysconfdir=/etc --localstatedir=/var --disable-static"
build
ldconfig
snapshot > /tmp/after
# new or changed files, without caches that are regenerated system-wide (they belong to no package)
comm -13 /tmp/before /tmp/after | cut -f1 | grep -vxE '/etc/(passwd|group|shadow|gshadow)-?|/etc/ld\.so\.cache|/usr/share/info/dir|/usr/share/glib-2\.0/schemas/gschemas\.compiled|/(usr/lib|etc)/udev/hwdb\.bin|/usr/share/mime/.*\.cache|/usr/share/mime/(globs2?|magic|aliases|subclasses|types|icons|generic-icons|treemagic|XMLnamespaces|version)' > /tmp/files || true
rm -rf "$work"
EOF
    mount_vfs
    chroot "$LFS" /usr/bin/env -i HOME=/root TERM=xterm PATH=/usr/bin:/usr/sbin \
        MAKEFLAGS=-j"$JOBS" NINJAJOBS="$JOBS" name="$name" tarball="$tarball" bash -e /openvana-build/run-recipe.sh \
        > "$REPO/$name.log" 2>&1 || { echo "FAILED: $name (log: $REPO/$name.log)"; tail -40 "$REPO/$name.log"; exit 1; }
    # stage the installed files and pack them as a .vpm
    local stage; stage=$(mktemp -d)
    (cd "$LFS" && sed 's|^/||' "$LFS/tmp/files" | tar -cf - --no-recursion -T - ) | tar -xf - -C "$stage"
    # optional post_install() in the recipe: runs on every machine the package is installed on
    (source "$recipe"; if declare -F post_install >/dev/null; then declare -f post_install | sed '1,2d;$d'; fi) > "$stage/.post_install"
    [ -s "$stage/.post_install" ] || rm -f "$stage/.post_install"
    local deps_csv; deps_csv=$(echo $depends | tr ' ' ',')
    local desc; desc=$(sed -n 's/^description="\(.*\)"/\1/p' "$recipe")
    "$HERE/../vpm/vpm-pack" "$stage" "$name" "$pkgver" "$desc" "$deps_csv" "$REPO" >/dev/null
    rm -rf "$stage"
    cp "$REPO/$name-$pkgver.vpm" "$LFS/tmp/"
    chroot "$LFS" /usr/bin/env -i PATH=/usr/bin:/usr/sbin python3 /openvana-build/vpm/vpm install "/tmp/$name-$pkgver.vpm" >/dev/null
    [ -z "$srchash" ] || echo "$srchash" > "$REPO/$name.srchash"
    echo "    $(wc -l < "$LFS/tmp/files") files -> $name-$pkgver.vpm ($(du -h "$REPO/$name-$pkgver.vpm" | cut -f1))"
}

for n in "$@"; do build_one "$n"; done
"$HERE/../vpm/vpm-index" "$REPO"
