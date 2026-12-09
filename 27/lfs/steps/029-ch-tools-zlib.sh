#!/bin/bash
# Zlib-1.3.2  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=zlib-1.3.2.tar.gz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr

make

make install

rm -fv /usr/lib/libz.a

cd "$SRC"; rm -rf "$dir"
