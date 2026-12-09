#!/bin/bash
# GDBM-1.26  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=gdbm-1.26.tar.gz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr    \
            --disable-static \
            --enable-libgdbm-compat

make

make install

cd "$SRC"; rm -rf "$dir"
