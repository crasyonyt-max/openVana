#!/bin/bash
# Python-3.14.7  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=Python-3.14.7.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr       \
            --enable-shared     \
            --without-ensurepip \
            --without-static-libpython

make

make install

cd "$SRC"; rm -rf "$dir"
