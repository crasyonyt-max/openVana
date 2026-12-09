#!/bin/bash
# Pkgconf-3.0.5  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=pkgconf-3.0.5.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

tar -xf ../meson-1.12.0.tar.gz

mkdir build
cd    build

python3 ../meson-1.12.0/meson.py setup --prefix=/usr --buildtype=release ..

ninja

ninja install
mv /usr/share/doc/pkgconf{,-3.0.5}

ln -sv pkgconf   /usr/bin/pkg-config
ln -sv pkgconf.1 /usr/share/man/man1/pkg-config.1

cd "$SRC"; rm -rf "$dir"
