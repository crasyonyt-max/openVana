#!/bin/bash
# Binutils-2.47 - Pass 1  (generated from the LFS book by genscripts.py, phase: host)
set -e
cd "$SRC"
pkg=binutils-2.47.tar.xz
dir=$(tar -tf "$pkg" | head -1 | cut -d/ -f1)
rm -rf "$dir"; tar -xf "$pkg"; cd "$dir"

mkdir -v build
cd       build

../configure --prefix=$LFS/tools \
             --with-sysroot=$LFS \
             --target=$LFS_TGT   \
             --disable-nls       \
             --enable-gprofng=no \
             --disable-werror    \
             --enable-new-dtags  \
             --enable-default-hash-style=gnu

make

make install

cd "$SRC"; rm -rf "$dir"
