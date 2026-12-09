#!/bin/bash
# Libffi-3.8.0  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=libffi-3.8.0.tar.gz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr    \
            --disable-static \
            --with-gcc-arch=native

make

make install

cd "$SRC"; rm -rf "$dir"
