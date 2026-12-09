#!/bin/bash
# Libtool-2.6.2  (generated from the LFS book by genscripts.py, phase: chroot)
set -e
cd "$SRC"
pkg=libtool-2.6.2.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

./configure --prefix=/usr

make

make install

rm -fv /usr/lib/libltdl.a

cd "$SRC"; rm -rf "$dir"
