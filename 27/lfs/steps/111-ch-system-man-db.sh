#!/bin/bash
# Man-DB-2.13.1  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=man-db-2.13.1.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr                         \
            --docdir=/usr/share/doc/man-db-2.13.1 \
            --sysconfdir=/etc                     \
            --disable-setuid                      \
            --enable-cache-owner=bin              \
            --with-browser=/usr/bin/lynx          \
            --with-vgrind=/usr/bin/vgrind         \
            --with-grap=/usr/bin/grap

make

make install

cd "$SRC"; rm -rf "$dir"
